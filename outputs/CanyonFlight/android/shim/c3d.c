/* 3DMicroFlight Android port: citro3d on OpenGL ES 3.2.

   - The two PICA200 programs (aircraft_shader.v.pica, light_shader.*.pica)
     are re-expressed in GLSL below; uniforms keep PICA semantics (a register
     file per shader stage that persists across program binds).
   - Mtx_PerspTilt keeps citro3d's 90-degree framebuffer tilt and reversed
     depth (near -> z/w = -1, far -> 0); toGl() in the shaders undoes the
     tilt and maps depth to GL's range, still reversed, so GPU_GREATER tests
     and depth clears to 0 work unchanged.
   - Texture data stays in PICA memory layout; it is detiled when uploaded.
     PICA memory row 0 is the top of the image at v = 1, so the fragment
     shader samples (u, 1 - v).
   - The fragment shader is generated from the six TexEnv stages.
   - Vertex data lives in CPU memory as on the 3DS and is streamed to a GL
     buffer at each draw. */
#include <citro3d.h>
#include <GLES3/gl32.h>
#include <stdarg.h>
#include "platform.h"
#include "cf_quality.h"

void cfC2DFlush(void);
void cfC2DTargetChanged(void);

enum {KIND_NONE=0,KIND_AIRCRAFT=1,KIND_LIGHT=2};
enum {DVLE_AIRCRAFT_VS=1,DVLE_LIGHT_VS=2,DVLE_LIGHT_GS=3};
extern const u8 aircraft_shader_shbin[];extern const u8 light_shader_shbin[];

static C3D_TexEnv texEnv[6];
static float vsRegs[96][4],gsRegs[96][4];
static int boundKind;
static C3D_AttrInfo attrInfo;static C3D_BufInfo bufInfo;
static int depthEnable,depthFunc=GPU_GREATER,depthMask=GPU_WRITE_ALL;
static C3D_Tex *units[3];
static C3D_Tex *liveTextures;
static C3D_RenderTarget *current;
static GLuint vao,streamVbo,streamIbo,whiteTex;static GLsizeiptr vboOffset,iboOffset;
/* Linear-memory mirrors. Copying each draw's vertices into a stream buffer cost
   ~78 ms a frame in flight (terrain draws index into large shared buffers), so
   each linearAlloc block gets a GL buffer on first draw and only the ranges the
   game flushes (GSPGPU_FlushDataCache, required on 3DS after CPU writes) are
   uploaded again. Blocks may be registered/freed/flushed off the GL thread:
   GL work happens only in linearBuffer() and the deferred deletes. */
typedef struct{const u8 *base;size_t size;GLuint buf;size_t lo,hi;}LinearBlock;
#define MAX_LINEAR_BLOCKS 4096
static LinearBlock linearBlocks[MAX_LINEAR_BLOCKS];static int linearCount;
static GLuint linearGarbage[MAX_LINEAR_BLOCKS];static int garbageCount;
static pthread_mutex_t linearLock=PTHREAD_MUTEX_INITIALIZER;
void cfLinearRegister(const void *base,size_t size){
 pthread_mutex_lock(&linearLock);
 if(linearCount<MAX_LINEAR_BLOCKS)linearBlocks[linearCount++]=(LinearBlock){base,size,0,0,0};
 pthread_mutex_unlock(&linearLock);
}
void cfLinearUnregister(const void *base){
 pthread_mutex_lock(&linearLock);
 for(int i=0;i<linearCount;i++)if(linearBlocks[i].base==base){
  if(linearBlocks[i].buf&&garbageCount<MAX_LINEAR_BLOCKS)linearGarbage[garbageCount++]=linearBlocks[i].buf;
  linearBlocks[i]=linearBlocks[--linearCount];break;
 }
 pthread_mutex_unlock(&linearLock);
}
void cfLinearFlush(const void *addr,uint32_t size){
 const u8 *a=addr,*b=a+size;
 pthread_mutex_lock(&linearLock);
 for(int i=0;i<linearCount;i++){LinearBlock *k=&linearBlocks[i];const u8 *e=k->base+k->size;
  if(!k->buf||a>=e||b<=k->base)continue;
  size_t lo=a>k->base?(size_t)(a-k->base):0,hi=b<e?(size_t)(b-k->base):k->size;
  if(k->hi<=k->lo){k->lo=lo;k->hi=hi;}else{if(lo<k->lo)k->lo=lo;if(hi>k->hi)k->hi=hi;}
 }
 pthread_mutex_unlock(&linearLock);
}
/* GL buffer holding ptr (bound to target) and ptr's offset in it; 0 if ptr is
   not in linear memory (then the caller streams the data). */
static GLuint linearBuffer(GLenum target,const void *ptr,GLsizeiptr *offset){
 const u8 *p=ptr;GLuint result=0;
 pthread_mutex_lock(&linearLock);
 if(garbageCount){glDeleteBuffers(garbageCount,linearGarbage);garbageCount=0;}
 for(int i=0;i<linearCount;i++){LinearBlock *k=&linearBlocks[i];
  if(p<k->base||p>=k->base+k->size)continue;
  if(!k->buf){GLuint n;glGenBuffers(1,&n);k->buf=n;glBindBuffer(target,n);glBufferData(target,(GLsizeiptr)k->size,k->base,GL_DYNAMIC_DRAW);k->lo=k->hi=0;}
  else{glBindBuffer(target,k->buf);if(k->hi>k->lo){glBufferSubData(target,(GLintptr)k->lo,(GLsizeiptr)(k->hi-k->lo),k->base+k->lo);k->lo=k->hi=0;}}
  *offset=p-k->base;result=k->buf;break;
 }
 pthread_mutex_unlock(&linearLock);
 return result;
}
#define STREAM_VBO_BYTES (32*1024*1024)
#define STREAM_IBO_BYTES (2*1024*1024)
static u64 frameStartTick;static float lastCpuMs;static float maxAnisotropy;
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#define MSAA_SAMPLES 4
/* Thor: the top screen is 16:9; vertical field of view stays the 3DS one. */
#define TOP_ASPECT (16.f/9.f)

/* ------------------------------------------------------------------ shaders */
static const char *aircraftVs=
"#version 320 es\n"
"precision highp float;\n"
"uniform vec4 vr[11];\n"
"layout(location=0) in vec3 inpos;layout(location=1) in vec2 intex;layout(location=2) in vec4 inclr;\n"
"out vec2 tc0;out vec2 tc1;out vec4 clr;out vec3 vpos;\n"
"vec4 toGl(vec4 p){return vec4(-p.y,p.x,-2.0*p.z-p.w,p.w);}\n"
"void main(){\n"
" vec4 r0=vec4(inpos-vr[9].xyz,1.0);\n"
" vec4 r1=vec4(dot(vr[4],r0),dot(vr[5],r0),dot(vr[6],r0),dot(vr[7],r0));\n"
" vec4 r3=vec4(dot(vr[0],r1),dot(vr[1],r1),dot(vr[2],r1),dot(vr[3],r1));\n"
" gl_Position=toGl(r3);tc0=intex;tc1=vr[8].xy*intex+vr[8].zw;clr=inclr;vpos=r1.xyz;\n"
"}\n";
/* Thor landing/taxi light: one view-space spot added to every world surface
   (terrain, runways, buildings) after the TexEnv stages; off when w = 0. */
static CfSpotLight spot;
void cfSetSpotLight(const CfSpotLight *s){if(s)spot=*s;else spot.color[3]=0;}
static const char *lightVs=
"#version 320 es\n"
"precision highp float;\n"
"uniform vec4 vr[6];\n"
"layout(location=0) in vec3 inpos;layout(location=1) in vec4 inclr;\n"
"out vec4 vclr;\n"
"void main(){\n"
" vec4 r0=vec4(inpos-vr[4].xyz,1.0);\n"
" gl_Position=vec4(dot(vr[0],r0),dot(vr[1],r0),dot(vr[2],r0),1.0);vclr=vr[5]*inclr;\n"
"}\n";
static const char *lightGs=
"#version 320 es\n"
"precision highp float;\n"
"layout(points) in;layout(triangle_strip,max_vertices=4) out;\n"
"uniform vec4 gr[5];\n"
"in vec4 vclr[];out vec2 tc0;out vec2 tc1;out vec4 clr;\n"
"vec4 proj(vec4 p){return vec4(dot(gr[0],p),dot(gr[1],p),dot(gr[2],p),dot(gr[3],p));}\n"
"vec4 toGl(vec4 p){return vec4(-p.y,p.x,-2.0*p.z-p.w,p.w);}\n"
"void corner(vec4 p,vec2 uv){gl_Position=toGl(proj(p));clr=vec4(vclr[0].rgb,1.0);tc0=uv;tc1=vec2(0.0);EmitVertex();}\n"
"void main(){\n"
" vec4 r0=gl_in[0].gl_Position;float depth=-r0.z;\n"
" if(!(gr[4].w<depth))return;\n"
" float h=max(gr[4].x,0.025*vclr[0].w*gr[4].y*depth);\n"
" vec4 c=proj(r0);\n"
" if(abs(c.x)>gr[4].z*c.w||abs(c.y)>gr[4].z*c.w)return;\n"
" h*=2.5; /* Thor: the quad holds the lamp (inner 40%) and its glow */\n"
" corner(r0+vec4(-h,-h,0.0,0.0),vec2(-1.0,-1.0));corner(r0+vec4(h,-h,0.0,0.0),vec2(1.0,-1.0));corner(r0+vec4(-h,h,0.0,0.0),vec2(-1.0,1.0));corner(r0+vec4(h,h,0.0,0.0),vec2(1.0,1.0));\n"
" EndPrimitive();\n"
"}\n";

/* Thor aircraft lighting (L1). The 3DS bakes one brightness per vertex
   (ModelVertex.light) and tints the scene; here the aircraft gets per-pixel
   light from the real sun direction: sky/ground hemisphere ambient (the baked
   value kept as soft occlusion), sun diffuse, glossy paint highlights with a
   Fresnel rise and a sky/ground reflection. Vertices carry a body-space normal
   at byte 36 (GPUVertex.n on Android); lighting vectors are in view space. */
static const char *litVs=
"#version 320 es\n"
"precision highp float;\n"
"uniform vec4 vr[11];\n"
"layout(location=0) in vec3 inpos;layout(location=1) in vec2 intex;layout(location=2) in vec4 inclr;layout(location=3) in vec3 innrm;\n"
"out vec2 tc0;out vec4 clr;out vec3 vpos;out vec3 vnrm;\n"
"vec4 toGl(vec4 p){return vec4(-p.y,p.x,-2.0*p.z-p.w,p.w);}\n"
"void main(){\n"
" vec4 r0=vec4(inpos-vr[9].xyz,1.0);\n"
" vec4 r1=vec4(dot(vr[4],r0),dot(vr[5],r0),dot(vr[6],r0),dot(vr[7],r0));\n"
" vec4 r3=vec4(dot(vr[0],r1),dot(vr[1],r1),dot(vr[2],r1),dot(vr[3],r1));\n"
" gl_Position=toGl(r3);tc0=intex;clr=inclr;vpos=r1.xyz;\n"
" vnrm=vec3(dot(vr[4].xyz,innrm),dot(vr[5].xyz,innrm),dot(vr[6].xyz,innrm));\n"
"}\n";
static const char *litFs=
"#version 320 es\n"
"precision highp float;\n"
"in vec2 tc0;in vec4 clr;in vec3 vpos;in vec3 vnrm;\n"
"uniform sampler2D tex0;\n"
"uniform vec3 sunDir,sunColor,skyColor,groundColor,upDir;uniform vec4 litParams;\n"
"out vec4 fragColor;\n"
"void main(){\n"
" vec4 albedo=texture(tex0,vec2(tc0.x,1.0-tc0.y));\n"
" vec3 V=normalize(-vpos);vec3 N=normalize(vnrm);\n"
" if(dot(N,V)<0.0)N=-N; /* imported meshes mix windings: light the side we see */\n"
" float ao=clamp((clr.r-0.45)/0.55,0.0,1.0)*0.5+0.5;\n"
" float up=dot(N,upDir);\n"
" vec3 ambient=mix(groundColor,skyColor,0.5+0.5*up)*ao;\n"
" float ndl=max(dot(N,sunDir),0.0);\n"
" vec3 H=normalize(sunDir+V);float ndv=max(dot(N,V),0.0);\n"
" float fres=0.04+0.96*pow(1.0-ndv,5.0);\n"
" float spec=pow(max(dot(N,H),0.0),litParams.y)*(litParams.y+8.0)/25.0;\n"
" vec3 R=reflect(-V,N);vec3 env=mix(groundColor,skyColor,smoothstep(-0.2,0.3,dot(R,upDir)));\n"
" vec3 color=albedo.rgb*(ambient*litParams.z+sunColor*ndl)\n"
"  +sunColor*spec*litParams.x*fres*step(0.0,ndl)*min(1.0,ndl*4.0)\n"
"  +env*fres*litParams.w*ao;\n"
" /* soft shoulder above 0.8 so sunlit white paint keeps its shape */\n"
" color=mix(color,0.8+0.2*(1.0-exp(-(color-0.8)*5.0)),step(vec3(0.8),color));\n"
" fragColor=vec4(color,albedo.a);\n"
"}\n";
static GLuint litProgram;static GLint litVr,litTex,litSun,litSunColor,litSky,litGround,litUp,litParamsLoc;
static int litOn,litDraw;static CfAircraftLight litState;
void cfSetAircraftLighting(const CfAircraftLight *light){litOn=light!=NULL;if(light)litState=*light;}
static GLuint compile(GLenum type,const char *src);
int cfGlesMinor=2;
/* GLES 3.0 devices: the shaders only use GLSL ES 3.00 features, so the version line is all that changes. */
void cfShaderSource(unsigned s,const char *src){
 static const char v320[]="#version 320 es\n";
 if(cfGlesMinor<2&&!strncmp(src,v320,sizeof(v320)-1)){const char *parts[2]={"#version 300 es\n",src+sizeof(v320)-1};glShaderSource(s,2,parts,NULL);}
 else glShaderSource(s,1,&src,NULL);
}
static GLuint compile(GLenum type,const char *src){
 GLuint s=glCreateShader(type);cfShaderSource(s,src);glCompileShader(s);
 GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
 if(!ok){char log[2048];glGetShaderInfoLog(s,sizeof(log),NULL,log);cfLog("shader compile failed: %s\n%s",log,src);glDeleteShader(s);return 0;}
 return s;
}
static GLuint linkProgram(GLuint vs,GLuint gs,GLuint fs){
 GLuint p=glCreateProgram();glAttachShader(p,vs);if(gs)glAttachShader(p,gs);glAttachShader(p,fs);glLinkProgram(p);
 GLint ok=0;glGetProgramiv(p,GL_LINK_STATUS,&ok);
 if(!ok){char log[2048];glGetProgramInfoLog(p,sizeof(log),NULL,log);cfLog("program link failed: %s",log);glDeleteProgram(p);return 0;}
 return p;
}

/* Fragment shader from the TexEnv stages. */
typedef struct {u16 srcRgb[3],srcAlpha[3],opRgb[3],opAlpha[3],funcRgb,funcAlpha;} StageKey;
typedef struct {int kind;StageKey stage[6];GLuint program;GLint vr,gr,env,tex0,tex1,spotPos,spotDir,spotColor;} ProgramEntry;
#define PROGRAM_CACHE 96
static ProgramEntry programs[PROGRAM_CACHE];static int programCount;
static GLuint vsAircraft,vsLight,gsLight;
/* Thor lamps: round core with a white-hot centre and a soft halo, blended
   (the 3DS draws a solid square of the lamp colour). */
static const char *glowFs=
"#version 320 es\nprecision highp float;\nin vec2 tc0;in vec2 tc1;in vec4 clr;out vec4 fragColor;\n"
"void main(){\n"
" float r=length(tc0);float core=1.0-smoothstep(0.28,0.4,r);float halo=exp(-r*r*7.0)*0.55*(1.0-smoothstep(0.85,1.0,r));\n"
" float a=clamp(core+halo,0.0,1.0);if(a<0.004)discard;\n"
" vec3 c=clr.rgb*(core+halo)/max(a,0.001)+vec3(0.45)*core*(1.0-smoothstep(0.0,0.25,r));\n"
" fragColor=vec4(min(c,vec3(1.0)),a);\n}\n";

static const char *srcName(int s){
 switch(s){case GPU_PRIMARY_COLOR:return "clr";case GPU_TEXTURE0:return "t0";case GPU_TEXTURE1:return "t1";
  case GPU_CONSTANT:return "k";case GPU_PREVIOUS:return "prev";default:return "clr";}
}
static void rgbOperand(char *out,size_t n,int src,int op){
 const char *s=srcName(src);
 switch(op){
  case GPU_TEVOP_RGB_ONE_MINUS_SRC_COLOR:snprintf(out,n,"(vec3(1.0)-%s.rgb)",s);break;
  case GPU_TEVOP_RGB_SRC_ALPHA:snprintf(out,n,"vec3(%s.a)",s);break;
  case GPU_TEVOP_RGB_ONE_MINUS_SRC_ALPHA:snprintf(out,n,"vec3(1.0-%s.a)",s);break;
  case GPU_TEVOP_RGB_SRC_R:snprintf(out,n,"vec3(%s.r)",s);break;
  case GPU_TEVOP_RGB_ONE_MINUS_SRC_R:snprintf(out,n,"vec3(1.0-%s.r)",s);break;
  case GPU_TEVOP_RGB_SRC_G:snprintf(out,n,"vec3(%s.g)",s);break;
  case GPU_TEVOP_RGB_ONE_MINUS_SRC_G:snprintf(out,n,"vec3(1.0-%s.g)",s);break;
  case GPU_TEVOP_RGB_SRC_B:snprintf(out,n,"vec3(%s.b)",s);break;
  case GPU_TEVOP_RGB_ONE_MINUS_SRC_B:snprintf(out,n,"vec3(1.0-%s.b)",s);break;
  default:snprintf(out,n,"%s.rgb",s);break;
 }
}
static void alphaOperand(char *out,size_t n,int src,int op){
 const char *s=srcName(src);static const char *const f[8]={"%s.a","(1.0-%s.a)","%s.r","(1.0-%s.r)","%s.g","(1.0-%s.g)","%s.b","(1.0-%s.b)"};
 snprintf(out,n,f[op&7],s);
}
static void combine(char *out,size_t n,int func,const char *a,const char *b,const char *c,int alpha){
 switch(func){
  case GPU_MODULATE:snprintf(out,n,"%s*%s",a,b);break;
  case GPU_ADD:snprintf(out,n,"%s+%s",a,b);break;
  case GPU_ADD_SIGNED:snprintf(out,n,"%s+%s-%s",a,b,alpha?"0.5":"vec3(0.5)");break;
  case GPU_INTERPOLATE:snprintf(out,n,"mix(%s,%s,%s)",b,a,c);break;
  case GPU_SUBTRACT:snprintf(out,n,"%s-%s",a,b);break;
  case GPU_DOT3_RGB:case GPU_DOT3_RGBA:snprintf(out,n,alpha?"4.0*dot(%s.rgb-vec3(0.5),%s.rgb-vec3(0.5))":"vec3(4.0*dot(%s-vec3(0.5),%s-vec3(0.5)))",a,b);break;
  case GPU_MULTIPLY_ADD:snprintf(out,n,"%s*%s+%s",a,b,c);break;
  case GPU_ADD_MULTIPLY:snprintf(out,n,"min(%s+%s,%s)*%s",a,b,alpha?"1.0":"vec3(1.0)",c);break;
  default:snprintf(out,n,"%s",a);break;
 }
}
static int passThrough(const StageKey *k){
 return k->funcRgb==GPU_REPLACE&&k->funcAlpha==GPU_REPLACE&&k->srcRgb[0]==GPU_PREVIOUS&&k->srcAlpha[0]==GPU_PREVIOUS&&k->opRgb[0]==0&&k->opAlpha[0]==0;
}
static GLuint buildFragment(const StageKey stage[6]){
 static char src[16384];size_t len=0;
#define APPEND(...) len+=snprintf(src+len,sizeof(src)-len,__VA_ARGS__)
 int textured=0;for(int i=0;i<6;i++)for(int j=0;j<3;j++)if(!passThrough(&stage[i])&&stage[i].srcRgb[j]==GPU_TEXTURE0)textured=1;
 APPEND("#version 320 es\nprecision highp float;\nin vec2 tc0;in vec2 tc1;in vec4 clr;in vec3 vpos;\n"
  "uniform sampler2D tex0;uniform sampler2D tex1;uniform vec4 envColor[6];out vec4 fragColor;\n"
  "uniform vec4 spotPos,spotDir,spotColor;\n"
  "void main(){\n vec4 t0=texture(tex0,vec2(tc0.x,1.0-tc0.y));vec4 t1=texture(tex1,vec2(tc1.x,1.0-tc1.y));vec4 prev=clr;vec4 k;\n");
 for(int i=0;i<6;i++){const StageKey *s=&stage[i];if(passThrough(s))continue;
  char a[3][64],b[3][64],rgb[256],al[256];
  for(int j=0;j<3;j++){rgbOperand(a[j],64,s->srcRgb[j],s->opRgb[j]);alphaOperand(b[j],64,s->srcAlpha[j],s->opAlpha[j]);}
  combine(rgb,sizeof(rgb),s->funcRgb,a[0],a[1],a[2],0);
  if(s->funcAlpha==GPU_DOT3_RGBA){char x[64],y[64];snprintf(x,64,"%s",srcName(s->srcRgb[0]));snprintf(y,64,"%s",srcName(s->srcRgb[1]));combine(al,sizeof(al),GPU_DOT3_RGBA,x,y,"",1);}
  else combine(al,sizeof(al),s->funcAlpha,b[0],b[1],b[2],1);
  APPEND(" k=envColor[%d];{vec3 r=clamp(%s,0.0,1.0);float q=clamp(%s,0.0,1.0);prev=vec4(r,q);}\n",i,rgb,al);
 }
 /* Spot: narrow landing beam (cos in spotDir.w) inside a wide taxi cone,
    falling off with distance (spotPos.w = range in metres). */
 APPEND(" if(spotColor.w>0.0){vec3 d=vpos-spotPos.xyz;float r=length(d);float c=dot(d/max(r,0.01),spotDir.xyz);\n"
        "  float beam=smoothstep(spotDir.w-0.012,spotDir.w+0.012,c)*0.8+0.2*smoothstep(0.78,0.95,c);\n"
        "  float fall=spotColor.w/(1.0+r*r/(spotPos.w*spotPos.w))*smoothstep(4.0,30.0,r);\n"
        "  prev.rgb+=%s*spotColor.rgb*beam*fall;}\n",textured?"t0.rgb":"clr.rgb");
 APPEND(" fragColor=prev;\n}\n");
#undef APPEND
 return compile(GL_FRAGMENT_SHADER,src);
}
static ProgramEntry *programFor(int kind){
 StageKey key[6];memset(key,0,sizeof(key));
 for(int i=0;i<6;i++){const C3D_TexEnv *e=&texEnv[i];
  memcpy(key[i].srcRgb,e->srcRgb,sizeof(key[i].srcRgb));memcpy(key[i].srcAlpha,e->srcAlpha,sizeof(key[i].srcAlpha));
  memcpy(key[i].opRgb,e->opRgb,sizeof(key[i].opRgb));memcpy(key[i].opAlpha,e->opAlpha,sizeof(key[i].opAlpha));
  key[i].funcRgb=e->funcRgb;key[i].funcAlpha=e->funcAlpha;}
 for(int i=0;i<programCount;i++)if(programs[i].kind==kind&&!memcmp(programs[i].stage,key,sizeof(key)))return &programs[i];
 if(programCount==PROGRAM_CACHE){cfLog("program cache full");return programCount?&programs[0]:NULL;}
 GLuint fs=kind==KIND_LIGHT?compile(GL_FRAGMENT_SHADER,glowFs):buildFragment(key);if(!fs)return NULL;
 GLuint p=kind==KIND_LIGHT?linkProgram(vsLight,gsLight,fs):linkProgram(vsAircraft,0,fs);glDeleteShader(fs);if(!p)return NULL;
 ProgramEntry *e=&programs[programCount++];e->kind=kind;memcpy(e->stage,key,sizeof(key));e->program=p;
 e->vr=glGetUniformLocation(p,"vr");e->gr=glGetUniformLocation(p,"gr");e->env=glGetUniformLocation(p,"envColor");
 e->tex0=glGetUniformLocation(p,"tex0");e->tex1=glGetUniformLocation(p,"tex1");
 e->spotPos=glGetUniformLocation(p,"spotPos");e->spotDir=glGetUniformLocation(p,"spotDir");e->spotColor=glGetUniformLocation(p,"spotColor");
 glUseProgram(p);if(e->tex0>=0)glUniform1i(e->tex0,0);if(e->tex1>=0)glUniform1i(e->tex1,1);
 return e;
}

/* ------------------------------------------------------------------ init */
bool C3D_Init(size_t cmdBufSize){
 (void)cmdBufSize;
 vsAircraft=compile(GL_VERTEX_SHADER,aircraftVs);vsLight=compile(GL_VERTEX_SHADER,lightVs);gsLight=cfGlesMinor>=2?compile(GL_GEOMETRY_SHADER,lightGs):0; /* geometry shaders: GLES 3.2 only */
 if(!vsAircraft||!vsLight)return false;
 if(!gsLight)cfLog("geometry shader unavailable: no night lights");
 glGenVertexArrays(1,&vao);glGenBuffers(1,&streamVbo);glGenBuffers(1,&streamIbo);
 glBindVertexArray(vao);
 glBindBuffer(GL_ARRAY_BUFFER,streamVbo);glBufferData(GL_ARRAY_BUFFER,STREAM_VBO_BYTES,NULL,GL_STREAM_DRAW);
 glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,streamIbo);glBufferData(GL_ELEMENT_ARRAY_BUFFER,STREAM_IBO_BYTES,NULL,GL_STREAM_DRAW);
 glBindVertexArray(0);
 glGenTextures(1,&whiteTex);glBindTexture(GL_TEXTURE_2D,whiteTex);u32 white=0xFFFFFFFF;
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,&white);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 for(int i=0;i<6;i++)C3D_TexEnvInit(&texEnv[i]);
 glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDisable(GL_CULL_FACE);
 const char *ext=(const char*)glGetString(GL_EXTENSIONS);
 if(ext&&strstr(ext,"GL_EXT_texture_filter_anisotropic")){glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT,&maxAnisotropy);if(maxAnisotropy>16)maxAnisotropy=16;}
 cfLog("anisotropic filtering: %.0fx",maxAnisotropy);
 cfQualityInit((const char*)glGetString(GL_RENDERER));
 return true;
}
void C3D_Fini(void){}

void Mtx_PerspTilt(C3D_Mtx *mtx,float fovx,float invaspect,float near,float far,bool isLeftHanded){
 /* citro3d: fovx is the vertical field of view of the tilted screen. */
 float t=tanf(fovx/2);memset(mtx,0,sizeof(*mtx));
 if(fabsf(invaspect-C3D_AspectRatioTop)<1e-4f)invaspect=TOP_ASPECT;
 mtx->r[0].y=1.0f/t;mtx->r[1].x=-1.0f/(t*invaspect);
 mtx->r[3].z=isLeftHanded?1.0f:-1.0f;
 mtx->r[2].z=-mtx->r[3].z*near/(near-far);mtx->r[2].w=near*far/(near-far);
}

DVLB_s *DVLB_ParseFile(u32 *data,u32 size){
 (void)size;DVLB_s *d=calloc(1,sizeof(*d));if(!d)return NULL;
 if((const u8*)data==aircraft_shader_shbin){d->kind=KIND_AIRCRAFT;d->numDVLE=1;d->DVLE[0].kind=DVLE_AIRCRAFT_VS;}
 else if((const u8*)data==light_shader_shbin){if(!gsLight){free(d);return NULL;}d->kind=KIND_LIGHT;d->numDVLE=2;d->DVLE[0].kind=DVLE_LIGHT_VS;d->DVLE[1].kind=DVLE_LIGHT_GS;}
 else {free(d);return NULL;}
 return d;
}
void DVLB_Free(DVLB_s *dvlb){free(dvlb);}
Result shaderProgramInit(shaderProgram_s *sp){memset(sp,0,sizeof(*sp));return 0;}
Result shaderProgramFree(shaderProgram_s *sp){memset(sp,0,sizeof(*sp));return 0;}
Result shaderProgramSetVsh(shaderProgram_s *sp,DVLE_s *dvle){sp->vsh.dvle=dvle;sp->vertexShader=&sp->vsh;sp->kind=dvle->kind==DVLE_LIGHT_VS?KIND_LIGHT:KIND_AIRCRAFT;return 0;}
Result shaderProgramSetGsh(shaderProgram_s *sp,DVLE_s *dvle,u8 stride){(void)stride;sp->gsh.dvle=dvle;sp->geometryShader=&sp->gsh;return 0;}
s8 shaderInstanceGetUniformLocation(shaderInstance_s *si,const char *name){
 static const struct {int dvle;const char *name;int reg;} table[]={
  {DVLE_AIRCRAFT_VS,"projection",0},{DVLE_AIRCRAFT_VS,"modelView",4},{DVLE_AIRCRAFT_VS,"coarseUv",8},{DVLE_AIRCRAFT_VS,"eyeOffset",9},{DVLE_AIRCRAFT_VS,"guard",10},
  {DVLE_LIGHT_VS,"modelView",0},{DVLE_LIGHT_VS,"eyeOffset",4},{DVLE_LIGHT_VS,"colorScale",5},
  {DVLE_LIGHT_GS,"projection",0},{DVLE_LIGHT_GS,"sizeParam",4}};
 if(!si||!si->dvle)return -1;
 for(unsigned i=0;i<sizeof(table)/sizeof(table[0]);i++)if(table[i].dvle==si->dvle->kind&&!strcmp(table[i].name,name))return (s8)table[i].reg;
 return -1;
}
void C3D_BindProgram(shaderProgram_s *program){cfC2DFlush();boundKind=program?program->kind:KIND_NONE;}
void AttrInfo_Init(C3D_AttrInfo *info){memset(info,0,sizeof(*info));}
int AttrInfo_AddLoader(C3D_AttrInfo *info,int regId,GPU_FORMATS format,int count){
 if(info->count>=8)return -1;info->loader[info->count].reg=regId;info->loader[info->count].format=format;info->loader[info->count].n=count;return info->count++;
}
void BufInfo_Init(C3D_BufInfo *info){memset(info,0,sizeof(*info));}
int BufInfo_Add(C3D_BufInfo *info,const void *data,ptrdiff_t stride,int attribCount,u64 permutation){
 if(info->count>=4)return -1;info->buf[info->count].data=data;info->buf[info->count].stride=(int)stride;info->buf[info->count].attribCount=attribCount;info->buf[info->count].permutation=permutation;return info->count++;
}
void C3D_SetAttrInfo(C3D_AttrInfo *info){attrInfo=*info;}
void C3D_SetBufInfo(C3D_BufInfo *info){bufInfo=*info;}
void C3D_FVUnifSet(GPU_SHADER_TYPE type,int id,float x,float y,float z,float w){
 if(id<0||id>=96)return;float *r=(type==GPU_GEOMETRY_SHADER?gsRegs:vsRegs)[id];r[0]=x;r[1]=y;r[2]=z;r[3]=w;
}
void C3D_FVUnifMtx4x4(GPU_SHADER_TYPE type,int id,const C3D_Mtx *mtx){for(int i=0;i<4;i++)C3D_FVUnifSet(type,id+i,mtx->r[i].x,mtx->r[i].y,mtx->r[i].z,mtx->r[i].w);}
void C3D_DepthTest(bool enable,GPU_TESTFUNC function,GPU_WRITEMASK writemask){cfC2DFlush();depthEnable=enable;depthFunc=function;depthMask=writemask;}
void C3D_CullFace(GPU_CULLMODE mode){(void)mode;}
void C3D_AlphaTest(bool enable,GPU_TESTFUNC function,int ref){(void)enable;(void)function;(void)ref;}
static int stencilEnable,stencilFunc,stencilRef,stencilIn=0xFF,stencilWrite=0xFF,stencilOps[3];
void C3D_StencilTest(bool enable,GPU_TESTFUNC function,int ref,int inputMask,int writeMask){cfC2DFlush();stencilEnable=enable;stencilFunc=function;stencilRef=ref;stencilIn=inputMask;stencilWrite=writeMask;}
void C3D_StencilOp(GPU_STENCILOP sfail,GPU_STENCILOP dfail,GPU_STENCILOP pass){cfC2DFlush();stencilOps[0]=sfail;stencilOps[1]=dfail;stencilOps[2]=pass;}
static const GLenum glStencilOps[8]={GL_KEEP,GL_ZERO,GL_REPLACE,GL_INCR,GL_DECR,GL_INVERT,GL_INCR_WRAP,GL_DECR_WRAP};

static const GLenum glFuncs[8]={GL_NEVER,GL_ALWAYS,GL_EQUAL,GL_NOTEQUAL,GL_LESS,GL_LEQUAL,GL_GREATER,GL_GEQUAL};
/* Used by c2d.c too: the current citro3d depth state. */
void cfApplyDepthState(void){
 if(depthEnable){glEnable(GL_DEPTH_TEST);glDepthFunc(glFuncs[depthFunc&7]);glDepthMask((depthMask&GPU_WRITE_DEPTH)?GL_TRUE:GL_FALSE);}
 else glDisable(GL_DEPTH_TEST);
 GLboolean r=(depthMask&GPU_WRITE_RED)!=0,g=(depthMask&GPU_WRITE_GREEN)!=0,b=(depthMask&GPU_WRITE_BLUE)!=0,a=(depthMask&GPU_WRITE_ALPHA)!=0;
 glColorMask(r,g,b,a);
 if(stencilEnable){glEnable(GL_STENCIL_TEST);glStencilFunc(glFuncs[stencilFunc&7],stencilRef,(GLuint)stencilIn);glStencilMask((GLuint)stencilWrite);
  glStencilOp(glStencilOps[stencilOps[0]&7],glStencilOps[stencilOps[1]&7],glStencilOps[stencilOps[2]&7]);}
 else glDisable(GL_STENCIL_TEST);
}

/* ------------------------------------------------------------------ texture env */
C3D_TexEnv *C3D_GetTexEnv(int id){cfC2DFlush();return &texEnv[id<0?0:id>5?5:id];}
void C3D_TexEnvInit(C3D_TexEnv *env){
 memset(env,0,sizeof(*env));for(int i=0;i<3;i++){env->srcRgb[i]=GPU_PREVIOUS;env->srcAlpha[i]=GPU_PREVIOUS;}
 env->srcRgb[1]=env->srcRgb[2]=env->srcAlpha[1]=env->srcAlpha[2]=GPU_PRIMARY_COLOR;
 env->srcRgb[0]=env->srcAlpha[0]=GPU_PREVIOUS;env->funcRgb=env->funcAlpha=GPU_REPLACE;env->color=0xFFFFFFFF;
}
void C3D_TexEnvSrc(C3D_TexEnv *env,C3D_TexEnvMode mode,int s1,int s2,int s3){
 if(mode&C3D_RGB){env->srcRgb[0]=s1;env->srcRgb[1]=s2;env->srcRgb[2]=s3;}
 if(mode&C3D_Alpha){env->srcAlpha[0]=s1;env->srcAlpha[1]=s2;env->srcAlpha[2]=s3;}
}
void C3D_TexEnvOpRgb(C3D_TexEnv *env,int o1,int o2,int o3){env->opRgb[0]=o1;env->opRgb[1]=o2;env->opRgb[2]=o3;}
void C3D_TexEnvOpAlpha(C3D_TexEnv *env,int o1,int o2,int o3){env->opAlpha[0]=o1;env->opAlpha[1]=o2;env->opAlpha[2]=o3;}
void C3D_TexEnvFunc(C3D_TexEnv *env,C3D_TexEnvMode mode,int func){if(mode&C3D_RGB)env->funcRgb=func;if(mode&C3D_Alpha)env->funcAlpha=func;}

/* ------------------------------------------------------------------ textures */
static u32 levelBytes(GPU_TEXCOLOR fmt,int w,int h){
 switch(fmt){case GPU_RGBA8:return w*h*4;case GPU_RGB8:return w*h*3;case GPU_ETC1:case GPU_L4:case GPU_A4:return w*h/2;
  case GPU_ETC1A4:case GPU_L8:case GPU_A8:case GPU_LA4:return w*h;default:return w*h*2;}
}
static bool texInit(C3D_Tex *tex,u16 w,u16 h,GPU_TEXCOLOR fmt,int mip){
 memset(tex,0,sizeof(*tex));tex->width=w;tex->height=h;tex->fmt=fmt;tex->size=levelBytes(fmt,w,h);
 if(mip){int m=w<h?w:h,levels=0;while((m>>levels)>8)levels++;tex->maxLevel=levels;tex->hasMip=1;}
 u32 total=C3D_TexCalcTotalSize(tex->size,tex->maxLevel);tex->data=linearAlloc(total);if(!tex->data)return false;
 memset(tex->data,0,total);
 tex->minFilter=tex->magFilter=GPU_NEAREST;tex->mipFilter=GPU_NEAREST;tex->wrapS=tex->wrapT=GPU_CLAMP_TO_EDGE;tex->dirty=1;
 tex->nextLive=liveTextures;liveTextures=tex;return true;
}
bool C3D_TexInit(C3D_Tex *tex,u16 w,u16 h,GPU_TEXCOLOR fmt){return texInit(tex,w,h,fmt,0);}
bool C3D_TexInitMipmap(C3D_Tex *tex,u16 w,u16 h,GPU_TEXCOLOR fmt){return texInit(tex,w,h,fmt,1);}
void C3D_TexDelete(C3D_Tex *tex){
 for(C3D_Tex **p=&liveTextures;*p;p=&(*p)->nextLive)if(*p==tex){*p=tex->nextLive;break;}
 for(int i=0;i<3;i++)if(units[i]==tex)units[i]=NULL;
 if(tex->glName){GLuint n=tex->glName;glDeleteTextures(1,&n);}
 linearFree(tex->data);tex->data=NULL;tex->glName=0;
}
void C3D_TexFlush(C3D_Tex *tex){tex->dirty=1;}
void C3D_TexSetFilter(C3D_Tex *tex,GPU_TEXTURE_FILTER_PARAM mag,GPU_TEXTURE_FILTER_PARAM min){tex->magFilter=mag;tex->minFilter=min;tex->dirty|=2;}
void C3D_TexSetFilterMipmap(C3D_Tex *tex,GPU_TEXTURE_FILTER_PARAM f){tex->mipFilter=f;tex->dirty|=2;}
void C3D_TexSetWrap(C3D_Tex *tex,GPU_TEXTURE_WRAP_PARAM s,GPU_TEXTURE_WRAP_PARAM t){tex->wrapS=s;tex->wrapT=t;tex->dirty|=2;}
void cfTexCacheFlush(const void *addr,uint32_t size){
 const u8 *a=addr,*b=a+size;
 for(C3D_Tex *t=liveTextures;t;t=t->nextLive){const u8 *d=t->data,*e=d+C3D_TexCalcTotalSize(t->size,t->maxLevel);if(a<e&&b>d)t->dirty|=1;}
}
static inline unsigned morton(int x,int y){return (x&1)|((y&1)<<1)|((x&2)<<1)|((y&2)<<2)|((x&4)<<2)|((y&4)<<3);}
static void uploadLevel(C3D_Tex *t,int level,const u8 *src,int w,int h){
 static u8 *tmp;static size_t tmpSize;size_t need=(size_t)w*h*4;
 if(need>tmpSize){free(tmp);tmp=malloc(need);tmpSize=tmp?need:0;if(!tmp)return;}
 int tilesX=w>>3;
 switch(t->fmt){
  case GPU_ETC1:{
   /* 8x8 tiles of four 4x4 blocks (TL, TR, BL, BR), each block a
      little-endian u64; GL wants big-endian blocks in row-major order. */
   int bw=w>>2;const u8 *p=src;
   for(int ty=0;ty<(h>>3);ty++)for(int tx=0;tx<tilesX;tx++)for(int k=0;k<4;k++){
    int bx=tx*2+(k&1),by=ty*2+(k>>1);u8 *o=tmp+((size_t)by*bw+bx)*8;
    for(int i=0;i<8;i++)o[i]=p[7-i];p+=8;
   }
   glCompressedTexImage2D(GL_TEXTURE_2D,level,GL_COMPRESSED_RGB8_ETC2,w,h,0,w*h/2,tmp);break;
  }
  case GPU_RGB565:{
   const u16 *s=(const u16*)src;u16 *o=(u16*)tmp;
   for(int y=0;y<h;y++)for(int x=0;x<w;x++)o[y*w+x]=s[((y>>3)*tilesX+(x>>3))*64+morton(x,y)];
   glTexImage2D(GL_TEXTURE_2D,level,GL_RGB565,w,h,0,GL_RGB,GL_UNSIGNED_SHORT_5_6_5,tmp);break;
  }
  case GPU_RGBA8:{
   for(int y=0;y<h;y++)for(int x=0;x<w;x++){const u8 *s=src+(((y>>3)*tilesX+(x>>3))*64+morton(x,y))*4;u8 *o=tmp+(y*w+x)*4;o[0]=s[3];o[1]=s[2];o[2]=s[1];o[3]=s[0];}
   glTexImage2D(GL_TEXTURE_2D,level,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,tmp);break;
  }
  case GPU_RGB8:{
   for(int y=0;y<h;y++)for(int x=0;x<w;x++){const u8 *s=src+(((y>>3)*tilesX+(x>>3))*64+morton(x,y))*3;u8 *o=tmp+(y*w+x)*4;o[0]=s[2];o[1]=s[1];o[2]=s[0];o[3]=255;}
   glTexImage2D(GL_TEXTURE_2D,level,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,tmp);break;
  }
  case GPU_A8:{
   for(int y=0;y<h;y++)for(int x=0;x<w;x++){u8 a=src[((y>>3)*tilesX+(x>>3))*64+morton(x,y)];u8 *o=tmp+(y*w+x)*4;o[0]=o[1]=o[2]=255;o[3]=a;}
   glTexImage2D(GL_TEXTURE_2D,level,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,tmp);break;
  }
  default:cfLog("texture format %d not supported",t->fmt);break;
 }
}
static GLenum glWrap(int w){return w==GPU_REPEAT?GL_REPEAT:w==GPU_MIRRORED_REPEAT?GL_MIRRORED_REPEAT:GL_CLAMP_TO_EDGE;}
/* Perf counters (ms, draws, uploaded MB) reported with the perf line. */
static double perfCopyMs,perfUploadMs,perfDrawMs,perfUploadMB;static int perfDraws;
static void textureUpdateInner(C3D_Tex *t);static GLsizeiptr streamCopyInner(GLenum,GLuint,GLsizeiptr*,GLsizeiptr,const void*,GLsizeiptr);
static void textureUpdate(C3D_Tex *t){
 if(t->dirty&1){u64 u0=svcGetSystemTick();textureUpdateInner(t);perfUploadMs+=(svcGetSystemTick()-u0)/1e6;perfUploadMB+=C3D_TexCalcTotalSize(t->size,t->maxLevel)/1048576.;}else textureUpdateInner(t);
}
static void textureUpdateInner(C3D_Tex *t){
 if(!t->glName){GLuint n;glGenTextures(1,&n);t->glName=n;t->dirty|=3;}
 glBindTexture(GL_TEXTURE_2D,t->glName);
 if(t->dirty&1){
  /* Quality: 4096 px photo tiles may skip their top mip levels (a new GL name frees the old ones). */
  int base=t->fmt==GPU_ETC1&&t->width>=4096?cfQuality()->photoBaseLevel:0;if(base>t->maxLevel)base=t->maxLevel;if(base<0)base=0;
  if(base!=t->glBase){GLuint n=t->glName;glDeleteTextures(1,&n);glGenTextures(1,&n);t->glName=n;glBindTexture(GL_TEXTURE_2D,n);t->glBase=base;t->dirty|=3;}
  glPixelStorei(GL_UNPACK_ALIGNMENT,1);
  const u8 *p=t->data;
  for(int l=0;l<=t->maxLevel;l++){int w=t->width>>l,h=t->height>>l;if(l>=base)uploadLevel(t,l,p,w,h);p+=levelBytes(t->fmt,w,h);}
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,base);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,t->maxLevel);
 }
 if(t->dirty&3){
  GLenum min=t->minFilter==GPU_LINEAR?GL_LINEAR:GL_NEAREST;
  if(t->maxLevel>0)min=t->minFilter==GPU_LINEAR?(t->mipFilter==GPU_LINEAR?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR_MIPMAP_NEAREST):(t->mipFilter==GPU_LINEAR?GL_NEAREST_MIPMAP_LINEAR:GL_NEAREST_MIPMAP_NEAREST);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,min);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,t->magFilter==GPU_LINEAR?GL_LINEAR:GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,glWrap(t->wrapS));glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,glWrap(t->wrapT));
  {float an=maxAnisotropy<cfQuality()->anisotropy?maxAnisotropy:cfQuality()->anisotropy;
   if(maxAnisotropy>1)glTexParameterf(GL_TEXTURE_2D,GL_TEXTURE_MAX_ANISOTROPY_EXT,t->maxLevel>0&&t->minFilter==GPU_LINEAR&&an>1?an:1.f);}
 }
 t->dirty=0;
}
void C3D_TexBind(int unit,C3D_Tex *tex){cfC2DFlush();if(unit>=0&&unit<3)units[unit]=tex;}
/* c2d.c binds its own textures through this. */
void cfBindTexture(int unit,C3D_Tex *tex){
 glActiveTexture(GL_TEXTURE0+unit);
 if(tex&&tex->data)textureUpdate(tex);else if(tex&&tex->glName)glBindTexture(GL_TEXTURE_2D,tex->glName);else glBindTexture(GL_TEXTURE_2D,whiteTex);
}

/* ------------------------------------------------------------------ draws */
static int formatBytes(int f){return f==GPU_FLOAT?4:f==GPU_SHORT?2:1;}
static GLenum formatGl(int f){return f==GPU_FLOAT?GL_FLOAT:f==GPU_SHORT?GL_SHORT:f==GPU_BYTE?GL_BYTE:GL_UNSIGNED_BYTE;}
static GLsizeiptr streamCopy(GLenum target,GLuint buffer,GLsizeiptr *offset,GLsizeiptr capacity,const void *data,GLsizeiptr bytes){
 u64 c0=svcGetSystemTick();GLsizeiptr r=streamCopyInner(target,buffer,offset,capacity,data,bytes);perfCopyMs+=(svcGetSystemTick()-c0)/1e6;return r;
}
static GLsizeiptr streamCopyInner(GLenum target,GLuint buffer,GLsizeiptr *offset,GLsizeiptr capacity,const void *data,GLsizeiptr bytes){
 glBindBuffer(target,buffer);
 GLsizeiptr at=(*offset+15)&~(GLsizeiptr)15;
 if(at+bytes>capacity){glBufferData(target,capacity,NULL,GL_STREAM_DRAW);at=0;}
 void *p=glMapBufferRange(target,at,bytes,GL_MAP_WRITE_BIT|GL_MAP_INVALIDATE_RANGE_BIT|GL_MAP_UNSYNCHRONIZED_BIT);
 if(!p){glBufferSubData(target,at,bytes,data);}else{memcpy(p,data,bytes);glUnmapBuffer(target);}
 *offset=at+bytes;return at;
}
static ProgramEntry *prepareDraw(void){
 if(!current||!current->fbo||boundKind==KIND_NONE||!bufInfo.count)return NULL;
 litDraw=0;
 if(litOn&&boundKind==KIND_AIRCRAFT&&bufInfo.buf[0].stride>=48){
  if(!litProgram){GLuint vs=compile(GL_VERTEX_SHADER,litVs),fs=compile(GL_FRAGMENT_SHADER,litFs);
   if(vs&&fs)litProgram=linkProgram(vs,0,fs);if(vs)glDeleteShader(vs);if(fs)glDeleteShader(fs);
   if(!litProgram){litOn=0;cfLog("lit aircraft shader failed; baked lighting");}
   else{GLuint p=litProgram;litVr=glGetUniformLocation(p,"vr");litTex=glGetUniformLocation(p,"tex0");litSun=glGetUniformLocation(p,"sunDir");
    litSunColor=glGetUniformLocation(p,"sunColor");litSky=glGetUniformLocation(p,"skyColor");litGround=glGetUniformLocation(p,"groundColor");
    litUp=glGetUniformLocation(p,"upDir");litParamsLoc=glGetUniformLocation(p,"litParams");}}
  if(litProgram){
   static ProgramEntry litEntry;cfC2DFlush();glUseProgram(litProgram);
   glUniform4fv(litVr,11,&vsRegs[0][0]);glUniform1i(litTex,0);
   glUniform3fv(litSun,1,litState.sun);glUniform3fv(litSunColor,1,litState.sunColor);glUniform3fv(litSky,1,litState.sky);
   glUniform3fv(litGround,1,litState.ground);glUniform3fv(litUp,1,litState.up);glUniform4fv(litParamsLoc,1,litState.params);
   cfBindTexture(0,units[0]);glActiveTexture(GL_TEXTURE0);cfApplyDepthState();litDraw=1;litEntry.program=litProgram;return &litEntry;
  }
 }
 cfC2DFlush();
 ProgramEntry *e=programFor(boundKind);if(!e)return NULL;
 glUseProgram(e->program);
 if(e->vr>=0)glUniform4fv(e->vr,boundKind==KIND_LIGHT?6:11,&vsRegs[0][0]);
 if(e->spotColor>=0){glUniform4fv(e->spotPos,1,spot.pos);glUniform4fv(e->spotDir,1,spot.dir);glUniform4fv(e->spotColor,1,spot.color);}
 if(e->gr>=0)glUniform4fv(e->gr,5,&gsRegs[0][0]);
 if(e->env>=0){float env[6][4];for(int i=0;i<6;i++){u32 c=texEnv[i].color;env[i][0]=(c&255)/255.f;env[i][1]=((c>>8)&255)/255.f;env[i][2]=((c>>16)&255)/255.f;env[i][3]=((c>>24)&255)/255.f;}glUniform4fv(e->env,6,&env[0][0]);}
 cfBindTexture(0,units[0]);cfBindTexture(1,units[1]);glActiveTexture(GL_TEXTURE0);
 cfApplyDepthState();
 return e;
}
static void setupAttributes(GLsizeiptr base){
 const int stride=bufInfo.buf[0].stride;GLsizeiptr offset=base;
 for(int i=0;i<8;i++)glDisableVertexAttribArray(i);
 for(int k=0;k<bufInfo.buf[0].attribCount;k++){
  int a=(int)((bufInfo.buf[0].permutation>>(4*k))&0xF);if(a>=attrInfo.count)continue;
  int reg=attrInfo.loader[a].reg,n=attrInfo.loader[a].n,f=attrInfo.loader[a].format;
  glEnableVertexAttribArray(reg);glVertexAttribPointer(reg,n,formatGl(f),GL_FALSE,stride,(const void*)offset);
  offset+=n*formatBytes(f);
 }
 if(litDraw){glEnableVertexAttribArray(3);glVertexAttribPointer(3,3,GL_FLOAT,GL_FALSE,stride,(const void*)(base+36));}
}
static GLenum glPrimitive(GPU_Primitive_t p){return p==GPU_TRIANGLE_STRIP?GL_TRIANGLE_STRIP:p==GPU_TRIANGLE_FAN?GL_TRIANGLE_FAN:p==GPU_GEOMETRY_PRIM?GL_POINTS:GL_TRIANGLES;}
void C3D_DrawArrays(GPU_Primitive_t primitive,int first,int size){
 if(size<=0||!prepareDraw())return;
 const int stride=bufInfo.buf[0].stride;
 glBindVertexArray(vao);
 u64 c0=svcGetSystemTick();GLsizeiptr at;
 if(linearBuffer(GL_ARRAY_BUFFER,bufInfo.buf[0].data,&at))at+=(GLsizeiptr)first*stride;
 else at=streamCopy(GL_ARRAY_BUFFER,streamVbo,&vboOffset,STREAM_VBO_BYTES,(const u8*)bufInfo.buf[0].data+(size_t)first*stride,(GLsizeiptr)size*stride);
 perfCopyMs+=(svcGetSystemTick()-c0)/1e6;
 setupAttributes(at);u64 d0=svcGetSystemTick();glDrawArrays(glPrimitive(primitive),0,size);perfDrawMs+=(svcGetSystemTick()-d0)/1e6;perfDraws++;
 glBindVertexArray(0);
}
void C3D_DrawElements(GPU_Primitive_t primitive,int count,int type,const void *indices){
 if(count<=0||!prepareDraw())return;
 const int stride=bufInfo.buf[0].stride;
 glBindVertexArray(vao);
 u64 c0=svcGetSystemTick();GLsizeiptr at,ib;
 if(linearBuffer(GL_ARRAY_BUFFER,bufInfo.buf[0].data,&at)){
  setupAttributes(at);
  if(!linearBuffer(GL_ELEMENT_ARRAY_BUFFER,indices,&ib))ib=streamCopy(GL_ELEMENT_ARRAY_BUFFER,streamIbo,&iboOffset,STREAM_IBO_BYTES,indices,(GLsizeiptr)count*(type==C3D_UNSIGNED_SHORT?2:1));
  perfCopyMs+=(svcGetSystemTick()-c0)/1e6;
  u64 d0=svcGetSystemTick();glDrawElements(glPrimitive(primitive),count,type==C3D_UNSIGNED_SHORT?GL_UNSIGNED_SHORT:GL_UNSIGNED_BYTE,(const void*)ib);perfDrawMs+=(svcGetSystemTick()-d0)/1e6;perfDraws++;
  glBindVertexArray(0);return;
 }
 int maxIndex=0;
 if(type==C3D_UNSIGNED_SHORT){const u16 *ix=indices;for(int i=0;i<count;i++)if(ix[i]>maxIndex)maxIndex=ix[i];}
 else{const u8 *ix=indices;for(int i=0;i<count;i++)if(ix[i]>maxIndex)maxIndex=ix[i];}
 at=streamCopy(GL_ARRAY_BUFFER,streamVbo,&vboOffset,STREAM_VBO_BYTES,bufInfo.buf[0].data,(GLsizeiptr)(maxIndex+1)*stride);
 setupAttributes(at);
 ib=streamCopy(GL_ELEMENT_ARRAY_BUFFER,streamIbo,&iboOffset,STREAM_IBO_BYTES,indices,(GLsizeiptr)count*(type==C3D_UNSIGNED_SHORT?2:1));
 u64 d0=svcGetSystemTick();glDrawElements(glPrimitive(primitive),count,type==C3D_UNSIGNED_SHORT?GL_UNSIGNED_SHORT:GL_UNSIGNED_BYTE,(const void*)ib);perfDrawMs+=(svcGetSystemTick()-d0)/1e6;perfDraws++;
 glBindVertexArray(0);
}

/* ------------------------------------------------------------------ targets and frames */
static C3D_RenderTarget *targets[4];static int targetCount;
C3D_RenderTarget *C3D_RenderTargetCreate(int width,int height,GPU_COLORBUF colorFmt,int depthFmt){
 (void)colorFmt;(void)depthFmt;C3D_RenderTarget *t=calloc(1,sizeof(*t));if(!t)return NULL;
 /* The 3DS passes the tilted framebuffer size (240 x 400). */
 t->width=width<height?height:width;t->height=width<height?width:height;t->frameBuf.colorBuf=t;t->screen=-1;
 if(targetCount<4)targets[targetCount++]=t;
 return t;
}
static void allocateTargetSized(C3D_RenderTarget *t,int w,int h);
/* Top image: quality render scale and MSAA (re-made at the next frame when they change). */
static void targetWanted(C3D_RenderTarget *t,int *w,int *h,int *samples){
 cfScreenPixels(t->screen,w,h);*samples=MSAA_SAMPLES;
 if(t->screen==GFX_TOP){const CfQualitySettings *q=cfQuality();*w=((int)(*w*q->renderScale+.5f))&~1;*h=((int)(*h*q->renderScale+.5f))&~1;*samples=q->msaa;}
}
static void allocateTarget(C3D_RenderTarget *t){int w,h,n;targetWanted(t,&w,&h,&n);t->samples=n;allocateTargetSized(t,w,h);}
static void freeTarget(C3D_RenderTarget *t){
 GLuint f[2]={t->fbo,t->resolveFbo},r[3]={t->color,t->depth,t->resolveColor};
 glDeleteFramebuffers(2,f);glDeleteRenderbuffers(3,r);t->fbo=t->resolveFbo=t->color=t->depth=t->resolveColor=0;
}
static void allocateTargetSized(C3D_RenderTarget *t,int w,int h){
 t->pixelW=w;t->pixelH=h;int samples=t->samples>0?t->samples:MSAA_SAMPLES;GLint maxSamples=4;glGetIntegerv(GL_MAX_SAMPLES,&maxSamples);if(samples>maxSamples)samples=maxSamples;
 GLuint fbo,color,depth;glGenFramebuffers(1,&fbo);glGenRenderbuffers(1,&color);glGenRenderbuffers(1,&depth);
 glBindRenderbuffer(GL_RENDERBUFFER,color);glRenderbufferStorageMultisample(GL_RENDERBUFFER,samples,GL_RGBA8,w,h);
 glBindRenderbuffer(GL_RENDERBUFFER,depth);glRenderbufferStorageMultisample(GL_RENDERBUFFER,samples,GL_DEPTH24_STENCIL8,w,h);
 glBindFramebuffer(GL_FRAMEBUFFER,fbo);
 glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,color);
 glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_STENCIL_ATTACHMENT,GL_RENDERBUFFER,depth);
 if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)cfLog("framebuffer incomplete for screen %d",t->screen);
 t->fbo=fbo;t->color=color;t->depth=depth;
 GLuint rfbo,rcolor=0;glGenFramebuffers(1,&rfbo);glBindFramebuffer(GL_FRAMEBUFFER,rfbo);
 if(t->screen==CF_SCREEN_DISPLAY){
  /* Display target: resolve into a mipmapped texture the cockpit samples. */
  int levels=1;while((w>>levels)>0&&(h>>levels)>0&&levels<6)levels++;
  GLuint tex;glGenTextures(1,&tex);glBindTexture(GL_TEXTURE_2D,tex);glTexStorage2D(GL_TEXTURE_2D,levels,GL_RGBA8,w,h);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
  if(maxAnisotropy>1)glTexParameterf(GL_TEXTURE_2D,GL_TEXTURE_MAX_ANISOTROPY_EXT,maxAnisotropy);
  glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);t->resolveTex=tex;
 }else{
  glGenRenderbuffers(1,&rcolor);glBindRenderbuffer(GL_RENDERBUFFER,rcolor);glRenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,w,h);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rcolor);
 }
 t->resolveFbo=rfbo;t->resolveColor=rcolor;glBindFramebuffer(GL_FRAMEBUFFER,fbo);
}
/* Multisampled image -> single-sample copy (once per frame, before showing or capturing it). */
static void resolveTarget(C3D_RenderTarget *t){
 if(!t||!t->fbo||t->resolved)return;cfC2DFlush();
 glBindFramebuffer(GL_READ_FRAMEBUFFER,t->fbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,t->resolveFbo);
 glBlitFramebuffer(0,0,t->pixelW,t->pixelH,0,0,t->pixelW,t->pixelH,GL_COLOR_BUFFER_BIT,GL_NEAREST);
 static const GLenum discard[]={GL_DEPTH_STENCIL_ATTACHMENT};glBindFramebuffer(GL_FRAMEBUFFER,t->fbo);glInvalidateFramebuffer(GL_FRAMEBUFFER,1,discard);
 t->resolved=1;if(current&&current->fbo)glBindFramebuffer(GL_FRAMEBUFFER,current->fbo);
}
void C3D_RenderTargetSetOutput(C3D_RenderTarget *target,gfxScreen_t screen,gfx3dSide_t side,u32 transferFlags){
 (void)transferFlags;if(!target)return;target->screen=screen;target->side=side;
 /* The Thor has no stereo screen: the right-eye target is never shown. */
 target->shown=side==GFX_LEFT;if(target->shown&&!target->fbo)allocateTarget(target);
}
/* Thor cockpit displays: offscreen 2D canvases (logical units for citro2d,
   pixel size for the GL image) whose finished image is a texture. */
C3D_RenderTarget *cfDisplayTargetCreate(int logicalW,int logicalH,int pixelW,int pixelH){
 C3D_RenderTarget *t=calloc(1,sizeof(*t));if(!t)return NULL;
 t->width=logicalW;t->height=logicalH;t->frameBuf.colorBuf=t;t->screen=CF_SCREEN_DISPLAY;
 t->samples=cfQuality()->glassSamples;allocateTargetSized(t,pixelW,pixelH);
 t->displayTex=calloc(1,sizeof(C3D_Tex));if(t->displayTex){t->displayTex->glName=t->resolveTex;t->displayTex->width=pixelW;t->displayTex->height=pixelH;}
 glBindFramebuffer(GL_FRAMEBUFFER,current&&current->fbo?current->fbo:0);
 return t;
}
C3D_Tex *cfDisplayTexture(C3D_RenderTarget *t){return t?t->displayTex:NULL;}
void cfDisplayFinish(C3D_RenderTarget *t){
 if(!t||!t->resolveTex)return;cfC2DFlush();t->resolved=0;resolveTarget(t);
 glBindTexture(GL_TEXTURE_2D,t->resolveTex);glGenerateMipmap(GL_TEXTURE_2D);
}
void cfBindTarget(C3D_RenderTarget *t){
 if(current!=t){cfC2DFlush();current=t;cfC2DTargetChanged();}
 if(t&&t->fbo){t->resolved=0;glBindFramebuffer(GL_FRAMEBUFFER,t->fbo);glViewport(0,0,t->pixelW,t->pixelH);}
}
C3D_RenderTarget *cfCurrentTarget(void){return current;}
static void clearTarget(C3D_RenderTarget *t,int bits,u32 color,u32 depth){
 if(!t||!t->fbo)return;
 C3D_RenderTarget *was=current;cfBindTarget(t);
 GLbitfield mask=0;
 if(bits&C3D_CLEAR_COLOR){glColorMask(1,1,1,1);glClearColor((color>>24)/255.f,((color>>16)&255)/255.f,((color>>8)&255)/255.f,(color&255)/255.f);mask|=GL_COLOR_BUFFER_BIT;}
 if(bits&C3D_CLEAR_DEPTH){glDepthMask(GL_TRUE);glStencilMask(0xFF);glClearDepthf((depth&0xFFFFFF)/16777215.f);mask|=GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT;}
 glClear(mask);
 if(was&&was!=t)cfBindTarget(was);
}
void C3D_RenderTargetClear(C3D_RenderTarget *target,int clearBits,u32 clearColor,u32 clearDepth){cfC2DFlush();clearTarget(target,clearBits,clearColor,clearDepth);}
C3D_FrameBuf *C3D_GetFrameBuf(void){static C3D_FrameBuf none;return current?&current->frameBuf:&none;}
void C3D_FrameBufClear(C3D_FrameBuf *fb,int clearBits,u32 clearColor,u32 clearDepth){cfC2DFlush();clearTarget(fb?(C3D_RenderTarget*)fb->colorBuf:NULL,clearBits,clearColor,clearDepth);}
static u64 lastFrameEndTick;static double gapMax,frameMax,presentMax,recordMax;
/* GPU time per frame (GL_EXT_disjoint_timer_query), read back a few frames later. */
#define GPU_QUERIES 4
#define GL_TIME_ELAPSED_Q 0x88BF
#define GL_GPU_DISJOINT_Q 0x8FBB
static GLuint gpuQueries[GPU_QUERIES];static int gpuQueryState[GPU_QUERIES],gpuQueryNext,gpuTimer=-1,gpuQueryOpen;static float gpuLastMs;
float cfGpuFrameMs(void){return gpuLastMs;}
float C3D_GetDrawingTime(void){return gpuLastMs;}
static void gpuTimerBegin(void){
 /* Mali drivers (Galaxy A16, Mali-G68 r38p1) crash in glGetQueryObjectuiv while polling a timer
    query (null read in gles_fb_flush_compute_nx), so Mali GPUs go without GPU timings: the quality
    benchmark then uses the whole frame time. */
 if(gpuTimer<0){const char *e=(const char*)glGetString(GL_EXTENSIONS),*r=(const char*)glGetString(GL_RENDERER);
  int mali=r&&strstr(r,"Mali")!=NULL;gpuTimer=!mali&&e&&strstr(e,"GL_EXT_disjoint_timer_query")?1:0;
  if(gpuTimer)glGenQueries(GPU_QUERIES,gpuQueries);cfLog("GPU timer queries: %s",gpuTimer?"yes":mali?"no (off on Mali)":"no");}
 if(!gpuTimer)return;
 for(int i=0;i<GPU_QUERIES;i++)if(gpuQueryState[i]){GLuint ready=0;glGetQueryObjectuiv(gpuQueries[i],GL_QUERY_RESULT_AVAILABLE,&ready);
  if(ready){GLuint ns=0;glGetQueryObjectuiv(gpuQueries[i],GL_QUERY_RESULT,&ns);GLint disjoint=0;glGetIntegerv(GL_GPU_DISJOINT_Q,&disjoint);
   if(!disjoint)gpuLastMs=ns/1e6f;gpuQueryState[i]=0;}}
 int q=gpuQueryNext;if(gpuQueryState[q])return; /* all busy: skip this frame */
 glBeginQuery(GL_TIME_ELAPSED_Q,gpuQueries[q]);gpuQueryOpen=1;
}
static void gpuTimerEnd(void){if(!gpuQueryOpen)return;glEndQuery(GL_TIME_ELAPSED_Q);gpuQueryOpen=0;gpuQueryState[gpuQueryNext]=1;gpuQueryNext=(gpuQueryNext+1)%GPU_QUERIES;}
bool C3D_FrameBegin(u8 flags){(void)flags;frameStartTick=svcGetSystemTick();
 for(int i=0;i<targetCount;i++){C3D_RenderTarget *t=targets[i];if((t->screen!=GFX_TOP&&t->screen!=GFX_BOTTOM)||!t->fbo)continue;int w,h,n;targetWanted(t,&w,&h,&n);
  if(w!=t->pixelW||h!=t->pixelH||n!=t->samples){if(current==t){cfC2DFlush();current=NULL;cfC2DTargetChanged();}freeTarget(t);t->samples=n;allocateTargetSized(t,w,h);glBindFramebuffer(GL_FRAMEBUFFER,0);cfLog("%s image %dx%d, %dx MSAA",t->screen==GFX_TOP?"top":"panel",w,h,n);}}
 gpuTimerBegin();if(lastFrameEndTick){double g=(frameStartTick-lastFrameEndTick)/1e6;if(g>gapMax)gapMax=g;}vboOffset=STREAM_VBO_BYTES;iboOffset=STREAM_IBO_BYTES;return true;}
void C3D_FrameSplit(u8 flags){(void)flags;cfC2DFlush();}
void C3D_DepthMap(bool bIsZBuffer,float zScale,float zOffset){(void)bIsZBuffer;(void)zScale;(void)zOffset;}
void C3D_FrameEnd(u8 flags){
 (void)flags;cfC2DFlush();
 lastCpuMs=(svcGetSystemTick()-frameStartTick)/1e6f;
 C3D_RenderTarget *top=NULL,*bottom=NULL;
 for(int i=0;i<targetCount;i++)if(targets[i]->shown){if(targets[i]->screen==GFX_TOP)top=targets[i];else if(targets[i]->screen==GFX_BOTTOM)bottom=targets[i];}
 u64 t1=svcGetSystemTick();
 resolveTarget(top);resolveTarget(bottom);current=NULL;cfC2DTargetChanged();gpuTimerEnd();
 u64 t2=svcGetSystemTick();
 cfPresent(top?top->resolveFbo:0,top?top->pixelW:0,top?top->pixelH:0,bottom?bottom->resolveFbo:0,bottom?bottom->pixelW:0,bottom?bottom->pixelH:0);
 /* Perf log every ~120 frames: frame interval, draw recording, resolve, present+swap (ms). */
 static u64 lastEnd;static double sum[4];static int n;u64 t3=svcGetSystemTick();
 if(lastEnd){sum[0]+=(t3-lastEnd)/1e6;sum[1]+=lastCpuMs;sum[2]+=(t2-t1)/1e6;sum[3]+=(t3-t2)/1e6;n++;}
 if(lastEnd){double f=(t3-lastEnd)/1e6,pr=(t3-t2)/1e6;if(f>frameMax)frameMax=f;if(pr>presentMax)presentMax=pr;if(lastCpuMs>recordMax)recordMax=lastCpuMs;}
 lastEnd=t3;lastFrameEndTick=t3;
 if(n>=120){cfLog("perf: frame %.1f ms | record %.1f | resolve %.1f | present %.1f | copy %.1f | upload %.1f (%.1f MB) | draw %.1f (%d)",sum[0]/n,sum[1]/n,sum[2]/n,sum[3]/n,perfCopyMs/n,perfUploadMs/n,perfUploadMB/n,perfDrawMs/n,perfDraws/n);
  cfLog("perf max: frame %.1f | between frames %.1f | record %.1f | present %.1f",frameMax,gapMax,recordMax,presentMax);
  memset(sum,0,sizeof(sum));n=0;perfCopyMs=perfUploadMs=perfDrawMs=perfUploadMB=0;perfDraws=0;gapMax=frameMax=presentMax=recordMax=0;}
}
float C3D_GetProcessingTime(void){return lastCpuMs;}

void C3D_SyncDisplayTransfer(u32 *inadr,u32 indim,u32 *outadr,u32 outdim,u32 flags){
 (void)indim;(void)flags;C3D_RenderTarget *t=(C3D_RenderTarget*)inadr;if(!t||!t->fbo)return;
 int w=(int)(outdim>>16),h=(int)(outdim&0xFFFF); /* GX_BUFFER_DIM(240,w) */
 cfC2DFlush();
 u8 *rgba=malloc((size_t)t->pixelW*t->pixelH*4);if(!rgba)return;
 resolveTarget(t);glBindFramebuffer(GL_FRAMEBUFFER,t->resolveFbo);glReadPixels(0,0,t->pixelW,t->pixelH,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
 if(current&&current->fbo)glBindFramebuffer(GL_FRAMEBUFFER,current->fbo);
 /* 3DS layout: column x holds h pixels from the bottom of the screen; bytes
    as the capture code writes them to the BMP (B, G, R). */
 u8 *out=(u8*)outadr;
 for(int x=0;x<w;x++)for(int r=0;r<h;r++){
  int px=(int)((x+.5f)*t->pixelW/w),py=(int)((r+.5f)*t->pixelH/h);const u8 *s=rgba+((size_t)py*t->pixelW+px)*4;u8 *o=out+((size_t)x*h+r)*3;
  o[0]=s[2];o[1]=s[1];o[2]=s[0];
 }
 free(rgba);
}
