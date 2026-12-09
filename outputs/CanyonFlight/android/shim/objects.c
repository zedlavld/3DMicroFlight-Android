/* Thor: instanced trees and buildings (GLES 3.2). One unit mesh per kind,
   drawn with glDrawArraysInstanced from per-tile instance buffers. Positions go
   through the same view rows and tilted projection as the world pass. */
#include <3ds.h>
#include <citro3d.h>
#include <GLES3/gl32.h>
#include <math.h>
#include <string.h>
#include "platform.h"

#define SLOTS CF_OBJECT_SLOTS
static GLuint program,meshVbo[4],vao[4];static int meshCount[4]; /* 0 tree, 1 box, 2 cylinder, 3 sphere */
static GLuint lmInst[CF_LANDMARK_SLOTS][3];static int lmCount[CF_LANDMARK_SLOTS][3];
static GLuint inst[SLOTS][2];static int instCount[SLOTS][2];
static GLuint prismVbo[SLOTS],prismIbo[SLOTS];static int prismCount[SLOTS]; /* real-outline buildings per tile */
static GLint uP,uV,uOrigin,uSun,uSunColor,uSky,uGround,uTint,uKind,uStretch,uLandmark,uNight;static int ready,failed;

static const char *vs=
"#version 320 es\nprecision highp float;\n"
"uniform vec4 P[4];uniform vec4 V[4];uniform vec3 origin;uniform highp int kind;uniform float stretch;uniform highp int landmark;uniform float night;\n"
"layout(location=0) in vec3 mpos;layout(location=1) in vec3 mnrm;layout(location=2) in float mpart;\n"
"layout(location=3) in vec4 i0;layout(location=4) in vec4 i1;layout(location=5) in vec4 c0;layout(location=6) in vec4 c1;\n"
"out vec3 wn;out vec3 col;out float dist;out vec3 win;flat out float seed;out vec4 roof;flat out vec2 info;\n"
"vec4 toGl(vec4 p){return vec4(-p.y,p.x,-2.0*p.z-p.w,p.w);}\n"
"void main(){\n"
" /* kind 4: real-outline buildings, already in tile metres; i0 carries the wall data (see platform.h) */\n"
" if(kind==4){win=vec3(i0.x,i0.y,mpart<0.5?1.0:0.0);seed=i0.w;roof=vec4(mpos.xy,1.0e4,1.0e4);info=vec2(c0.a<0.999?1.0:0.0,i0.z);\n"
"  vec3 rel=origin+mpos;vec4 r1=vec4(dot(V[0],vec4(rel,1.0)),dot(V[1],vec4(rel,1.0)),dot(V[2],vec4(rel,1.0)),dot(V[3],vec4(rel,1.0)));\n"
"  gl_Position=toGl(vec4(dot(P[0],r1),dot(P[1],r1),dot(P[2],r1),dot(P[3],r1)));wn=mnrm;col=mix(c1.rgb,c0.rgb,mpart);dist=length(rel.xy);return;}\n"
" vec3 p=mpos;vec3 n=mnrm;\n"
" /* tree kinds (i1.w): 0 broadleaf, 1 conifer cone, 2 palm (tall trunk, flat drooping crown), 3 shrub (dome, no trunk) */\n"
" int tk=int(i1.w+0.5);\n"
" if(kind==0&&tk==1&&mpart>0.5){float t=clamp((p.z-0.25)/0.75,0.0,1.0);float k=mix(1.15,0.05,t);p.xy*=k;}\n"
" if(kind==0&&tk==2){if(mpart<0.5){p.xy*=0.45;p.z*=2.7;}else{float t=clamp((p.z-0.22)/0.78,0.0,1.0);p.z=0.84+0.16*t-0.10*(1.0-t)*(1.0-t);p.xy*=1.15-0.25*t;}}\n"
" if(kind==0&&tk==3){if(mpart<0.5)p*=vec3(0.3,0.3,0.05);else p.z=(p.z-0.22)/0.78;}\n"
" /* boxes and cylinders: top taper (c1.a, 1 = none, else a/100) */\n"
" if(kind>0&&mpos.z>0.99&&c1.a<0.999)p.xy*=c1.a*2.55;\n"
" p*=i1.xyz;n=normalize(n/max(i1.xyz,vec3(0.01)));\n"
" /* landmark struts: tilt the z axis towards +x */\n"
" if(kind>0&&i1.w!=0.0){float ct=cos(i1.w),st=sin(i1.w);p.xz=vec2(p.x*ct+p.z*st,-p.x*st+p.z*ct);n.xz=vec2(n.x*ct+n.z*st,-n.x*st+n.z*ct);}\n"
" /* night windows: wall position in metres (along the wall, height); win.z 1 on walls */\n"
" win=vec3(kind==2?atan(mpos.y,mpos.x)*0.5*i1.x:(abs(mnrm.x)>abs(mnrm.y)?p.y:p.x),p.z,kind>0&&abs(mnrm.z)<0.5?1.0:0.0);\n"
" seed=fract(sin(dot(i0.xy,vec2(12.9898,78.233)))*43758.5453);\n"
" /* roof: position on the roof and footprint (m); info.x (c0.a) 1 = Strip hotel, 2 = night-only beam, 3 = neon */\n"
" roof=vec4(p.xy,i1.xy);info=vec2(landmark==1?(c0.a<0.2?2.0:c0.a<0.6?3.0:c0.a<0.999?1.0:0.0):(c0.a<0.999?1.0:0.0),i1.z);\n"
" float c=cos(i0.w),s=sin(i0.w);p.xy=vec2(p.x*c-p.y*s,p.x*s+p.y*c);n.xy=vec2(n.x*c-n.y*s,n.x*s+n.y*c);\n"
" vec3 lp=i0.xyz+p;lp.x*=stretch;n.x/=stretch;vec3 rel=origin+lp;\n"
" vec4 r1=vec4(dot(V[0],vec4(rel,1.0)),dot(V[1],vec4(rel,1.0)),dot(V[2],vec4(rel,1.0)),dot(V[3],vec4(rel,1.0)));\n"
" gl_Position=toGl(vec4(dot(P[0],r1),dot(P[1],r1),dot(P[2],r1),dot(P[3],r1)));\n"
" wn=n;col=mix(c1.rgb,c0.rgb,mpart);dist=length(rel.xy);\n"
" if(info.x>1.5&&info.x<2.5&&night<0.05)gl_Position=vec4(0.0,0.0,2.0,1.0); /* beam by day: clipped (no discard: keeps early depth) */\n"
"}\n";
static const char *fs=
"#version 320 es\nprecision highp float;\n"
"uniform vec3 sun,sunColor,sky,ground,tint;uniform highp int kind;uniform highp int landmark;uniform float night;\n"
"in vec3 wn;in vec3 col;in float dist;in vec3 win;flat in float seed;in vec4 roof;flat in vec2 info;out vec4 fragColor;\n"
"float hash(vec3 q){return fract(sin(dot(q,vec3(12.9898,78.233,37.719)))*43758.5453);}\n"
"vec3 pal(float s){s=fract(s*7.0);return s<0.18?vec3(1.0,0.60,0.15):s<0.36?vec3(1.0,0.20,0.70):s<0.52?vec3(0.20,0.70,1.0):s<0.68?vec3(0.60,0.30,1.0):s<0.84?vec3(1.0,0.22,0.15):vec3(0.20,1.0,0.70);}\n"
"float box2(vec2 f,vec2 w,vec4 r){return smoothstep(r.x-w.x,r.x+w.x,f.x)*smoothstep(r.z+w.x,r.z-w.x,f.x)*smoothstep(r.y-w.y,r.y+w.y,f.y)*smoothstep(r.w+w.y,r.w-w.y,f.y);}\n"
"void main(){\n"
" /* Luxor sky beam: night only, fading with height */\n"
" if(landmark==1&&info.x>1.5&&info.x<2.5){fragColor=vec4(vec3(0.86,0.90,1.0)*night*(0.35+0.9*exp(-win.y/1800.0)),1.0);return;}\n"
" vec3 N=normalize(wn);float ndl=kind==0?0.35+0.65*max(dot(N,sun),0.0):max(dot(N,sun),0.0);\n"
" vec3 base=kind==0?col*1.45:col;\n"
" /* buildings: photo roof colours already include sunlight, so less light */\n"
" vec3 c=base*(mix(ground,sky,0.5+0.5*N.z)*(kind==0?0.75:0.55)+sunColor*ndl*(kind==0?0.8:0.6));\n"
" if(landmark==1)c=col*(mix(ground,sky,0.5+0.5*N.z)*0.62+sunColor*ndl*0.78); /* true surface colours */\n"
" bool bld=kind>0&&(landmark==0||(info.x>0.5&&info.x<1.5)),strip=bld&&info.x>0.5,neon=landmark==1&&info.x>2.5;float H=max(info.y,1.0);\n"
" /* Strip lights: modelled resorts in their own wall colour (white ones: the palette), other hotels from the palette */\n"
" float cmax=max(max(col.r,col.g),max(col.b,0.05)),csat=1.0-min(min(col.r,col.g),col.b)/cmax;\n"
" vec3 hue=landmark==1&&(info.x<1.5||csat>0.15)?col/cmax:pal(seed);\n"
" vec2 wg=vec2(win.x/4.0,(win.y-1.0)/3.5);vec2 wcell=floor(wg),wf=fract(wg),ww=fwidth(wg);float wfar=clamp(max(ww.x,ww.y)*2.0-0.5,0.0,1.0);\n"
" /* glass ribbons (one per 3.5 m floor) on the walls of buildings 15 m and taller */\n"
" if(bld&&win.z>0.5&&H>=15.0&&win.y>3.0&&win.y<H-1.5){\n"
"  float band=mix(smoothstep(0.28-ww.y,0.28+ww.y,wf.y)*smoothstep(0.86+ww.y,0.86-ww.y,wf.y),0.58,wfar);\n"
"  c=mix(c,c*0.45+vec3(0.10,0.13,0.18)*(sunColor*0.6+0.4),band*0.75); /* darker glass with a little sky in it */\n"
" }\n"
" /* roofs: light parapet coping, its shadow inside, rooftop plant on 6 m cells */\n"
" float rim=0.0;\n"
" if(bld&&(kind==1||kind==4)&&N.z>0.5){\n"
"  float edge=min(roof.z*0.5-abs(roof.x),roof.w*0.5-abs(roof.y)),fe=fwidth(edge);\n"
"  rim=1.0-smoothstep(0.9-fe,0.9+fe,edge);float inner=smoothstep(0.9-fe,0.9+fe,edge)*(1.0-smoothstep(2.0-fe,2.0+fe,edge));\n"
"  c*=1.0+0.35*rim-0.22*inner;\n"
"  if(min(roof.z,roof.w)>12.0&&edge>3.0){vec2 rg=roof.xy/8.0;vec2 rc=floor(rg),rf=fract(rg),rw=fwidth(rg);\n"
"   if(hash(vec3(rc,seed*53.0))<0.40){float far=clamp(max(rw.x,rw.y)*3.0-0.5,0.0,1.0);\n"
"    float unit=box2(rf,rw,vec4(0.15,0.20,0.70,0.72)),shade=box2(rf,rw,vec4(0.70,0.28,0.86,0.64));\n"
"    vec3 metal=vec3(0.66,0.66,0.64)*(sky*0.55+sunColor*max(dot(N,sun),0.0)*0.6);\n"
"    c=mix(c,metal,unit*(1.0-far));c*=1.0-0.35*shade*(1.0-far);}}\n"
" }\n"
" float d=max(dist-12000.0,0.0);float fog=min(d/(d+90000.0),0.95);\n"
" c=mix(c,vec3(125.0,177.0,207.0)/255.0,fog)*tint;\n"
" /* Thor night: lit windows (4 m bays, 3.5 m floors, 25-60% lit per building), averaged\n"
"    to a glow where a window is under about two pixels; landmarks floodlit instead. */\n"
" float glow=night*(1.0-fog);\n"
" if(glow>0.0&&landmark==1&&info.x<0.5&&win.z>0.5)c+=col*0.45*glow;\n"
" if(neon){\n"
"  if(kind==3&&H>100.0){ /* the Sphere: its LED skin shows a picture, by day too */\n"
"   float lo=atan(N.y,N.x)/6.2832,t=lo*3.0+N.z*2.2+0.5,f=fract(t);\n"
"   vec3 disp=mix(pal(floor(t)*0.13+0.05),pal(floor(t+1.0)*0.13+0.05),smoothstep(0.82,1.0,f));\n"
"   disp=mix(disp,vec3(1.0),0.5*exp(-49.0*(N.z-0.35)*(N.z-0.35))); /* a bright band, like a horizon */\n"
"   c=mix(c,disp*(0.70+0.55*night),(0.65+0.35*night)*(1.0-fog));}\n"
"  else c+=hue*glow*0.9;\n"
" }\n"
" if(glow>0.0&&bld&&win.z>0.5){\n"
"  float pane=box2(wf,ww,vec4(0.10,0.18,0.90,0.85));\n"
"  float share=strip?0.45+0.25*seed:0.25+0.35*seed,lit=(hash(vec3(wcell,seed*91.0))<share&&win.y>1.0)?pane:0.0;\n"
"  lit=mix(lit,share*(strip?0.40:0.55),wfar);\n"
"  vec3 lamp=hash(vec3(wcell,seed*17.0))<0.8?vec3(1.0,0.78,0.46):vec3(0.72,0.84,1.0);\n"
"  c+=lamp*lit*glow*1.6;\n"
"  /* Strip hotels: coloured floodlight washing up from the base, an LED crown, a sign band */\n"
"  if(strip){vec3 sign=pal(seed*3.1+0.37);\n"
"   c+=hue*glow*(0.12+0.8*exp(-win.y/(0.2*H)));\n"
"   c+=hue*glow*1.5*smoothstep(H-7.0,H-6.0,win.y);\n"
"   c+=sign*glow*1.3*step(4.0,win.y)*step(win.y,9.5)*(0.65+0.35*sin(win.x*0.9+seed*40.0));}\n"
" }\n"
" if(glow>0.0&&bld&&(kind==1||kind==4)&&N.z>0.5){\n"
"  c+=vec3(0.040,0.035,0.030)*glow; /* city glow on the roofs */\n"
"  if(strip)c+=hue*glow*rim*1.2;\n"
"  if(H>=60.0){vec2 q=roof.zw*0.5-abs(roof.xy);c+=vec3(1.0,0.08,0.04)*glow*2.0*(1.0-smoothstep(1.2,2.0,max(q.x,q.y)));} /* obstruction lights */\n"
" }\n"
" fragColor=vec4(c,1.0);\n"
"}\n";

typedef struct {float p[3],n[3],part;} MeshVertex;
static int add(MeshVertex *m,int k,float x,float y,float z,float nx,float ny,float nz,float part){m[k]=(MeshVertex){{x,y,z},{nx,ny,nz},part};return k+1;}
static int quadMesh(MeshVertex *m,int k,const float a[3],const float b[3],const float c[3],const float d[3],const float n[3],float part){
 const float *v[6]={a,b,c,a,c,d};for(int i=0;i<6;i++)k=add(m,k,v[i][0],v[i][1],v[i][2],n[0],n[1],n[2],part);return k;
}
/* Tree (40 triangles): crossed-plane trunk to z 0.3, crown of 6 sides x 3
   rings from z 0.22 to 1 (open underside: seen from above or the side). */
static int buildTree(MeshVertex *m){
 int k=0;const float r=.08f;
 for(int i=0;i<2;i++){float a=i*PI_F/2,n[3]={-sinf(a),cosf(a),0};
  float p0[3]={-r*cosf(a),-r*sinf(a),0},p1[3]={r*cosf(a),r*sinf(a),0},p2[3]={r*cosf(a),r*sinf(a),.32f},p3[3]={-r*cosf(a),-r*sinf(a),.32f};
  k=quadMesh(m,k,p0,p1,p2,p3,n,0);}
 static const float ringZ[4]={.22f,.48f,.78f,1},ringR[4]={.7f,1,.72f,0};
 for(int j=0;j<3;j++)for(int i=0;i<6;i++){
  float a=i*PI_F/3,b=a+PI_F/3;
  float p[4][3]={{ringR[j]*cosf(a),ringR[j]*sinf(a),ringZ[j]},{ringR[j]*cosf(b),ringR[j]*sinf(b),ringZ[j]},
                 {ringR[j+1]*cosf(b),ringR[j+1]*sinf(b),ringZ[j+1]},{ringR[j+1]*cosf(a),ringR[j+1]*sinf(a),ringZ[j+1]}};
  float mid=a+PI_F/6,slope=(ringR[j]-ringR[j+1])/(ringZ[j+1]-ringZ[j]),n[3]={cosf(mid),sinf(mid),slope*.6f};
  k=quadMesh(m,k,p[0],p[1],p[2],p[3],n,1);}
 return k;
}
/* Building: unit box, x along the length, centred, z 0..1; roof part 1. */
static int buildBox(MeshVertex *m){
 int k=0;
 float c[8][3]={{-.5f,-.5f,0},{.5f,-.5f,0},{.5f,.5f,0},{-.5f,.5f,0},{-.5f,-.5f,1},{.5f,-.5f,1},{.5f,.5f,1},{-.5f,.5f,1}};
 float n0[3]={0,-1,0},n1[3]={1,0,0},n2[3]={0,1,0},n3[3]={-1,0,0},nt[3]={0,0,1};
 k=quadMesh(m,k,c[0],c[1],c[5],c[4],n0,0);k=quadMesh(m,k,c[1],c[2],c[6],c[5],n1,0);
 k=quadMesh(m,k,c[2],c[3],c[7],c[6],n2,0);k=quadMesh(m,k,c[3],c[0],c[4],c[7],n3,0);
 k=quadMesh(m,k,c[4],c[5],c[6],c[7],nt,1);
 return k;
}
/* Cylinder: 16 sides, radius .5, z 0..1, caps part 1. */
static int buildCylinder(MeshVertex *m){
 int k=0;const int S=16;
 for(int i=0;i<S;i++){float a=i*2*PI_F/S,b=(i+1)*2*PI_F/S,mid=(a+b)/2;
  float p0[3]={.5f*cosf(a),.5f*sinf(a),0},p1[3]={.5f*cosf(b),.5f*sinf(b),0},p2[3]={.5f*cosf(b),.5f*sinf(b),1},p3[3]={.5f*cosf(a),.5f*sinf(a),1};
  float n[3]={cosf(mid),sinf(mid),0};k=quadMesh(m,k,p0,p1,p2,p3,n,0);
  k=add(m,k,0,0,1,0,0,1,1);k=add(m,k,p3[0],p3[1],1,0,0,1,1);k=add(m,k,p2[0],p2[1],1,0,0,1,1);
  k=add(m,k,0,0,0,0,0,-1,1);k=add(m,k,p1[0],p1[1],0,0,0,-1,1);k=add(m,k,p0[0],p0[1],0,0,0,-1,1);}
 return k;
}
/* Sphere: 16 x 10, diameter 1, z 0..1, all part 1. */
static int buildSphere(MeshVertex *m){
 int k=0;const int S=16,R=10;
 for(int j=0;j<R;j++)for(int i=0;i<S;i++){
  float t0=PI_F*j/R-PI_F/2,t1=PI_F*(j+1)/R-PI_F/2,a=i*2*PI_F/S,b=(i+1)*2*PI_F/S;float q[4][3];const float tt[4]={t0,t0,t1,t1},aa[4]={a,b,b,a};
  for(int c=0;c<4;c++){q[c][0]=.5f*cosf(tt[c])*cosf(aa[c]);q[c][1]=.5f*cosf(tt[c])*sinf(aa[c]);q[c][2]=.5f+.5f*sinf(tt[c]);}
  const int ord[6]={0,1,2,0,2,3};for(int v=0;v<6;v++){const float *p=q[ord[v]];k=add(m,k,p[0],p[1],p[2],p[0]*2,p[1]*2,(p[2]-.5f)*2,1);}}
 return k;
}
static GLuint compileShader(GLenum type,const char *src){
 GLuint s=glCreateShader(type);glShaderSource(s,1,&src,NULL);glCompileShader(s);GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
 if(!ok){char log[1024];glGetShaderInfoLog(s,sizeof(log),NULL,log);cfLog("objects shader: %s",log);glDeleteShader(s);return 0;}
 return s;
}
static int init(void){
 if(ready||failed)return ready;
 GLuint v=compileShader(GL_VERTEX_SHADER,vs),f=compileShader(GL_FRAGMENT_SHADER,fs);
 if(v&&f){program=glCreateProgram();glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);GLint ok=0;glGetProgramiv(program,GL_LINK_STATUS,&ok);if(!ok){char log[1024];glGetProgramInfoLog(program,sizeof(log),NULL,log);cfLog("objects link: %s",log);glDeleteProgram(program);program=0;}}
 if(v)glDeleteShader(v);if(f)glDeleteShader(f);
 if(!program){failed=1;cfLog("objects: program failed");return 0;}
 uP=glGetUniformLocation(program,"P");uV=glGetUniformLocation(program,"V");uOrigin=glGetUniformLocation(program,"origin");uKind=glGetUniformLocation(program,"kind");
 uSun=glGetUniformLocation(program,"sun");uSunColor=glGetUniformLocation(program,"sunColor");uSky=glGetUniformLocation(program,"sky");
 uGround=glGetUniformLocation(program,"ground");uTint=glGetUniformLocation(program,"tint");
 uStretch=glGetUniformLocation(program,"stretch");uLandmark=glGetUniformLocation(program,"landmark");uNight=glGetUniformLocation(program,"night");
 static MeshVertex tree[400],box[64],cyl[16*12],sph[16*10*6];meshCount[0]=buildTree(tree);meshCount[1]=buildBox(box);
 meshCount[2]=buildCylinder(cyl);meshCount[3]=buildSphere(sph);const MeshVertex *mesh[4]={tree,box,cyl,sph};
 glGenBuffers(4,meshVbo);glGenVertexArrays(4,vao);
 for(int i=0;i<4;i++){glBindBuffer(GL_ARRAY_BUFFER,meshVbo[i]);glBufferData(GL_ARRAY_BUFFER,meshCount[i]*sizeof(MeshVertex),mesh[i],GL_STATIC_DRAW);}
 glBindBuffer(GL_ARRAY_BUFFER,0);ready=1;return 1;
}
void cfObjectsUpload(int slot,const CfObjectInstance *trees,int treeCount,const CfObjectInstance *buildings,int buildingCount){
 if(slot<0||slot>=SLOTS||!init())return;
 const CfObjectInstance *src[2]={trees,buildings};int n[2]={treeCount,buildingCount};
 for(int k=0;k<2;k++){
  if(!inst[slot][k])glGenBuffers(1,&inst[slot][k]);
  glBindBuffer(GL_ARRAY_BUFFER,inst[slot][k]);glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(n[k]?n[k]:1)*sizeof(CfObjectInstance),n[k]?src[k]:NULL,GL_STATIC_DRAW);
  instCount[slot][k]=n[k];
 }
 glBindBuffer(GL_ARRAY_BUFFER,0);
}
void cfObjectsUploadPrisms(int slot,const CfPrismVertex *vertices,int vertexCount,const unsigned *indices,int indexCount){
 if(slot<0||slot>=SLOTS||!init())return;
 if(!prismVbo[slot]){glGenBuffers(1,&prismVbo[slot]);glGenBuffers(1,&prismIbo[slot]);}
 glBindVertexArray(0);
 glBindBuffer(GL_ARRAY_BUFFER,prismVbo[slot]);glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(vertexCount?vertexCount:1)*sizeof(CfPrismVertex),vertexCount?vertices:NULL,GL_STATIC_DRAW);
 glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,prismIbo[slot]);glBufferData(GL_ELEMENT_ARRAY_BUFFER,(GLsizeiptr)(indexCount?indexCount:1)*sizeof(unsigned),indexCount?indices:NULL,GL_STATIC_DRAW);
 glBindBuffer(GL_ARRAY_BUFFER,0);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);prismCount[slot]=indexCount;
}
void cfObjectsRelease(int slot){
 if(slot<0||slot>=SLOTS)return;
 for(int k=0;k<2;k++){if(inst[slot][k])glDeleteBuffers(1,&inst[slot][k]);inst[slot][k]=0;instCount[slot][k]=0;}
 if(prismVbo[slot]){glDeleteBuffers(1,&prismVbo[slot]);glDeleteBuffers(1,&prismIbo[slot]);prismVbo[slot]=prismIbo[slot]=0;}prismCount[slot]=0;
}
void cfObjectsDraw(const CfObjectView *view,const CfObjectDraw *draws,int count){
 if(!init()||!count)return;
 cfC2DFlush();
 glUseProgram(program);
 glUniform4fv(uP,4,view->projection);glUniform4fv(uV,4,view->view);
 glUniform3fv(uSun,1,view->sun);glUniform3fv(uSunColor,1,view->sunColor);glUniform3fv(uSky,1,view->sky);
 glUniform3fv(uGround,1,view->ground);glUniform3fv(uTint,1,view->tint);glUniform1f(uNight,view->night);glUniform1f(uStretch,1);glUniform1i(uLandmark,0);
 glEnable(GL_DEPTH_TEST);glDepthFunc(GL_GREATER);glDepthMask(GL_TRUE);glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glColorMask(1,1,1,1);
 for(int kind=0;kind<2;kind++){
  glUniform1i(uKind,kind);glBindVertexArray(vao[kind]);
  glBindBuffer(GL_ARRAY_BUFFER,meshVbo[kind]);
  glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(MeshVertex),(void*)0);
  glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(MeshVertex),(void*)12);
  glEnableVertexAttribArray(2);glVertexAttribPointer(2,1,GL_FLOAT,GL_FALSE,sizeof(MeshVertex),(void*)24);
  for(int i=0;i<count;i++){
   const CfObjectDraw *d=&draws[i];int n=kind?d->buildings:d->trees;
   if(d->slot<0||d->slot>=SLOTS||n<=0||!inst[d->slot][kind])continue;if(n>instCount[d->slot][kind])n=instCount[d->slot][kind];
   glUniform3fv(uOrigin,1,d->origin);
   glBindBuffer(GL_ARRAY_BUFFER,inst[d->slot][kind]);
   glEnableVertexAttribArray(3);glVertexAttribPointer(3,4,GL_FLOAT,GL_FALSE,sizeof(CfObjectInstance),(void*)0);glVertexAttribDivisor(3,1);
   glEnableVertexAttribArray(4);glVertexAttribPointer(4,4,GL_FLOAT,GL_FALSE,sizeof(CfObjectInstance),(void*)16);glVertexAttribDivisor(4,1);
   glEnableVertexAttribArray(5);glVertexAttribPointer(5,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(CfObjectInstance),(void*)32);glVertexAttribDivisor(5,1);
   glEnableVertexAttribArray(6);glVertexAttribPointer(6,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(CfObjectInstance),(void*)36);glVertexAttribDivisor(6,1);
   glDrawArraysInstanced(GL_TRIANGLES,0,meshCount[kind],n);
  }
 }
 for(int a=3;a<7;a++){glVertexAttribDivisor(a,0);glDisableVertexAttribArray(a);}
 /* real-outline buildings: per-vertex data, indexed (i1 unused: a constant) */
 glUniform1i(uKind,4);glBindVertexArray(vao[1]);glVertexAttrib4f(4,1,1,1,0);
 for(int i=0;i<count;i++){
  const CfObjectDraw *d=&draws[i];if(d->slot<0||d->slot>=SLOTS||d->prisms<=0||!prismVbo[d->slot])continue;
  int n=d->prisms<prismCount[d->slot]?d->prisms:prismCount[d->slot];if(n<=0)continue;
  glUniform3fv(uOrigin,1,d->origin);
  glBindBuffer(GL_ARRAY_BUFFER,prismVbo[d->slot]);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,prismIbo[d->slot]);
  glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(CfPrismVertex),(void*)0);
  glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(CfPrismVertex),(void*)12);
  glEnableVertexAttribArray(2);glVertexAttribPointer(2,1,GL_FLOAT,GL_FALSE,sizeof(CfPrismVertex),(void*)24);
  glEnableVertexAttribArray(3);glVertexAttribPointer(3,4,GL_FLOAT,GL_FALSE,sizeof(CfPrismVertex),(void*)28);
  glEnableVertexAttribArray(5);glVertexAttribPointer(5,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(CfPrismVertex),(void*)44);
  glEnableVertexAttribArray(6);glVertexAttribPointer(6,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(CfPrismVertex),(void*)48);
  glDrawElements(GL_TRIANGLES,n,GL_UNSIGNED_INT,(void*)0);
 }
 glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
 for(int a=3;a<7;a++)glDisableVertexAttribArray(a);
 glBindVertexArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);
glEnable(GL_BLEND); /* the 2D layer relies on blending staying on */
 cfApplyDepthState();
}
void cfLandmarkUpload(int slot,const CfObjectInstance *const prims[3],const int counts[3]){
 if(slot<0||slot>=CF_LANDMARK_SLOTS||!init())return;
 for(int k=0;k<3;k++){
  if(!lmInst[slot][k])glGenBuffers(1,&lmInst[slot][k]);
  glBindBuffer(GL_ARRAY_BUFFER,lmInst[slot][k]);glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(counts[k]?counts[k]:1)*sizeof(CfObjectInstance),counts[k]?prims[k]:NULL,GL_STATIC_DRAW);
  lmCount[slot][k]=counts[k];
 }
 glBindBuffer(GL_ARRAY_BUFFER,0);
}
void cfLandmarksDraw(const CfObjectView *view,const CfLandmarkDraw *draws,int count){
 if(!init()||!count)return;
 cfC2DFlush();
 glUseProgram(program);
 glUniform4fv(uP,4,view->projection);glUniform4fv(uV,4,view->view);
 glUniform3fv(uSun,1,view->sun);glUniform3fv(uSunColor,1,view->sunColor);glUniform3fv(uSky,1,view->sky);
 glUniform3fv(uGround,1,view->ground);glUniform3fv(uTint,1,view->tint);glUniform1f(uNight,view->night);glUniform1i(uLandmark,1);
 glEnable(GL_DEPTH_TEST);glDepthFunc(GL_GREATER);glDepthMask(GL_TRUE);glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glColorMask(1,1,1,1);
 for(int kind=1;kind<4;kind++){
  glUniform1i(uKind,kind);glBindVertexArray(vao[kind]);
  glBindBuffer(GL_ARRAY_BUFFER,meshVbo[kind]);
  glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(MeshVertex),(void*)0);
  glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(MeshVertex),(void*)12);
  glEnableVertexAttribArray(2);glVertexAttribPointer(2,1,GL_FLOAT,GL_FALSE,sizeof(MeshVertex),(void*)24);
  for(int i=0;i<count;i++){
   const CfLandmarkDraw *d=&draws[i];if(d->slot<0||d->slot>=CF_LANDMARK_SLOTS)continue;
   int n=lmCount[d->slot][kind-1];if(n<=0||!lmInst[d->slot][kind-1])continue;
   glUniform3fv(uOrigin,1,d->origin);glUniform1f(uStretch,d->stretch);
   glBindBuffer(GL_ARRAY_BUFFER,lmInst[d->slot][kind-1]);
   glEnableVertexAttribArray(3);glVertexAttribPointer(3,4,GL_FLOAT,GL_FALSE,sizeof(CfObjectInstance),(void*)0);glVertexAttribDivisor(3,1);
   glEnableVertexAttribArray(4);glVertexAttribPointer(4,4,GL_FLOAT,GL_FALSE,sizeof(CfObjectInstance),(void*)16);glVertexAttribDivisor(4,1);
   glEnableVertexAttribArray(5);glVertexAttribPointer(5,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(CfObjectInstance),(void*)32);glVertexAttribDivisor(5,1);
   glEnableVertexAttribArray(6);glVertexAttribPointer(6,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(CfObjectInstance),(void*)36);glVertexAttribDivisor(6,1);
   glDrawArraysInstanced(GL_TRIANGLES,0,meshCount[kind],n);
  }
 }
 for(int a=3;a<7;a++){glVertexAttribDivisor(a,0);glDisableVertexAttribArray(a);}
 glBindVertexArray(0);glBindBuffer(GL_ARRAY_BUFFER,0);
 glUniform1i(uLandmark,0);glUniform1f(uStretch,1);
 glEnable(GL_BLEND);
 cfApplyDepthState();
}
