/* See include/thor_landmarks.h. Each landmark is built in its own frame: x east and
   y north in real metres from the anchor, z absolute height (m above sea level).
   The shader stretches x to the scenery frame (Sedona-centred, see autotest.c). */
#ifdef CF_ANDROID
#include "thor_landmarks.h"
#include "terrain.h"
#include "cf_quality.h"
#include <math.h>
#include <string.h>

#define MAXP 16000 /* the Davis-Monthan boneyard is a few thousand boxes */
#define DRAW_RADIUS 70000.0   /* m: build and draw within this distance */
#define REBUILD_RADIUS 5000.0 /* m: rebuild once the 8 m ground has streamed in */
#define FRAME_LAT 34.848598480225
#define FRAME_LON (-111.78800201416)
#define DEG (3.14159265358979/180)

typedef struct {unsigned char r,g,b;} RGB;
static CfObjectInstance prims[3][MAXP];static int primCount[3];
static double anchorE,anchorN;static float anchorStretch; /* the landmark being built */

static void prim(int kind,float x,float y,float z,float yaw,float tilt,float sx,float sy,float sz,RGB top,RGB side,float taper){
 int k=kind-1;if(k<0||k>2||primCount[k]>=MAXP)return;
 CfObjectInstance *o=&prims[k][primCount[k]++];
 o->i0[0]=x;o->i0[1]=y;o->i0[2]=z;o->i0[3]=yaw;o->i1[0]=sx;o->i1[1]=sy;o->i1[2]=sz;o->i1[3]=tilt;
 o->c0[0]=top.r;o->c0[1]=top.g;o->c0[2]=top.b;o->c0[3]=255;
 o->c1[0]=side.r;o->c1[1]=side.g;o->c1[2]=side.b;
 o->c1[3]=taper>.995f&&taper<1.005f?255:(unsigned char)fminf(fmaxf(taper*100+.5f,0),254);
}
/* Box: centred on x,y, base at z, length along yaw (radians from east). */
static void box(float x,float y,float z,float yaw,float l,float w,float h,RGB top,RGB side,float taper){prim(1,x,y,z,yaw,0,l,w,h,top,side,taper);}
static void cyl(float x,float y,float z,float d,float h,RGB c,float taper){prim(2,x,y,z,0,0,d,d,h,c,c,taper);}
static void sph(float x,float y,float z,float d,float h,RGB c){prim(3,x,y,z,0,0,d,d,h,c,c,1);}
/* Strut from a to b: w across in the tilt plane, d sideways; extend adds length at b. */
static void strut(float ax,float ay,float az,float bx,float by,float bz,float w,float d,RGB c,float extend){
 float dx=bx-ax,dy=by-ay,dz=bz-az,hl=hypotf(dx,dy),l=sqrtf(dx*dx+dy*dy+dz*dz);if(l<.01f)return;
 prim(1,ax,ay,az,hl>.001f?atan2f(dy,dx):0,atan2f(hl,dz),w,d,l+extend,c,c,1);
}
/* Ground height under a point of the landmark frame. */
static float groundAt(float x,float y){return rawElevation((float)(anchorE+x*anchorStretch),(float)(anchorN+y));}
/* Axis frame: u along heading th (radians from east), v to its left. */
static void axis(float th,float u,float v,float *x,float *y){*x=u*cosf(th)-v*sinf(th);*y=u*sinf(th)+v*cosf(th);}

static const RGB WHITE={234,232,224},MARBLE={226,222,208},CONCRETE={212,205,190},STEEL={196,200,204},ROAD={104,104,104},
 GRANITE={190,180,164};

/* Golden Gate Bridge: 1280 m main span, towers 227 m, deck 67 m over the water. */
static void goldenGate(float g){
 (void)g;const RGB ORANGE={186,62,42};const float th=-84.59f*DEG,deck=75,top=224,cableV=17.5f;float x,y;
 axis(th,0,0,&x,&y);box(x,y,deck-8,th,1960,27,8,ROAD,ORANGE,1);
 for(int s=-1;s<=1;s+=2){float ut=640.f*s;
  axis(th,ut,0,&x,&y);box(x,y,-12,th,48,62,22,CONCRETE,CONCRETE,1); /* pier */
  for(int side=-1;side<=1;side+=2){axis(th,ut,side*cableV,&x,&y);box(x,y,-2,th,16,9,229,ORANGE,ORANGE,.62f);}
  static const float portal[5]={55,105,148,188,219};
  for(int i=0;i<5;i++){axis(th,ut,0,&x,&y);box(x,y,portal[i],th,6,2*cableV,i==4?9:7,ORANGE,ORANGE,1);}
  /* anchorage and approach viaduct */
  float ua=1000.f*s;axis(th,ua,0,&x,&y);float ga=groundAt(x,y);box(x,y,ga-4,th,46,56,fmaxf(70-ga,8)+4,CONCRETE,CONCRETE,1);
  float uEnd=s>0?1330.f:-1370.f;axis(th,uEnd,0,&x,&y);float gEnd=groundAt(x,y)+4;
  for(int k=0;k<10;k++){float t0=k/10.f,t1=(k+1)/10.f,u0=1000.f*s+(uEnd-1000.f*s)*t0,u1=1000.f*s+(uEnd-1000.f*s)*t1,um=(u0+u1)/2;
   float h=deck+(gEnd-deck)*(t0+t1)/2;axis(th,um,0,&x,&y);float gm=groundAt(x,y);if(h<gm+3)h=gm+3;
   box(x,y,h-5,th,fabsf(u1-u0)+1,27,5,ROAD,ORANGE,1);
   if(h-5-gm>3)for(int sv=-1;sv<=1;sv+=2){axis(th,um,sv*9.f,&x,&y);box(x,y,gm-2,th,3,3,h-5-gm+2,ORANGE,ORANGE,1);}}
 }
 for(int side=-1;side<=1;side+=2){float v=side*cableV;
  /* main span parabola, then the side spans to the anchorages */
  for(int i=0;i<32;i++){float u0=-640+40.f*i,u1=u0+40,z0=78+(top-78)*(u0/640)*(u0/640),z1=78+(top-78)*(u1/640)*(u1/640),ax,ay,bx,by;
   axis(th,u0,v,&ax,&ay);axis(th,u1,v,&bx,&by);strut(ax,ay,z0,bx,by,z1,1.5f,1.5f,ORANGE,.6f);}
  for(int s=-1;s<=1;s+=2)for(int i=0;i<8;i++){float t0=i/8.f,t1=(i+1)/8.f,u0=s*(640+340*t0),u1=s*(640+340*t1);
   float z0=top+(68-top)*t0-18*sinf(3.14159f*t0),z1=top+(68-top)*t1-18*sinf(3.14159f*t1),ax,ay,bx,by;
   axis(th,u0,v,&ax,&ay);axis(th,u1,v,&bx,&by);strut(ax,ay,z0,bx,by,z1,1.5f,1.5f,ORANGE,.6f);}
  for(float u=-975;u<=975;u+=15.24f){float a=fabsf(u),z;
   if(a<=640)z=78+(top-78)*(u/640)*(u/640);else{float t=(a-640)/340;z=top+(68-top)*t-18*sinf(3.14159f*t);}
   if(z-deck<2)continue;axis(th,u,v,&x,&y);box(x,y,deck,th,.5f,.5f,z-deck,ORANGE,ORANGE,1);}
 }
}
/* Hoover Dam: concrete arch-gravity dam, crest 375.5 m, 221 m high, crest radius about 152 m,
   bulging upstream (north-east); four intake towers in the lake. */
static void hooverDam(float g){
 (void)g;const float th=-41.73f*DEG,cu=5,cv=-89,R=152,crest=375.5f,base=154.5f;float x,y;
 for(int b=0;b<10;b++){float z0=base+(crest-4-base)*b/10.f,z1=base+(crest-4-base)*(b+1)/10.f,zm=(z0+z1)/2;
  float t=200+(14-200)*(zm-base)/(crest-base),rc=R-t/2,phiMax=72*DEG*(.35f+.65f*(z1-base)/(crest-base));
  const int N=24;for(int i=0;i<N;i++){float p0=-phiMax+2*phiMax*i/N,p1=p0+2*phiMax/N,pm=(p0+p1)/2;
   float u=cu+rc*sinf(pm),v=cv+rc*cosf(pm),tu=cosf(pm),tv=-sinf(pm);axis(th,u,v,&x,&y);float tx,ty;axis(th,tu,tv,&tx,&ty);
   box(x,y,z0,atan2f(ty,tx),2*rc*sinf((p1-p0)/2)*1.06f,t,z1-z0+.5f,CONCRETE,CONCRETE,1);}}
 {const int N=30;float phiMax=72*DEG,rc=R-7;for(int i=0;i<N;i++){float p0=-phiMax+2*phiMax*i/N,p1=p0+2*phiMax/N,pm=(p0+p1)/2;
   float u=cu+rc*sinf(pm),v=cv+rc*cosf(pm),tx,ty;axis(th,u,v,&x,&y);axis(th,cosf(pm),-sinf(pm),&tx,&ty);
   box(x,y,crest-4.5f,atan2f(ty,tx),2*rc*sinf((p1-p0)/2)*1.06f,14,4.5f,ROAD,CONCRETE,1);}}
 static const float tower[4][2]={{-50,48},{-63,95},{50,48},{63,95}};
 for(int i=0;i<4;i++){float pm=tower[i][0]*DEG,r=R+tower[i][1];axis(th,cu+r*sinf(pm),cv+r*cosf(pm),&x,&y);
  cyl(x,y,225,24,160,CONCRETE,.85f);cyl(x,y,385,15,9,CONCRETE,.5f);}
}
/* Mike O'Callaghan-Pat Tillman Memorial Bridge: twin-rib concrete arch, 323 m span,
   deck about 270 m over the river and 579 m long. */
static void tillmanBridge(float g){
 (void)g;const float th=-30.72f*DEG,deck=468,crown=deck-12,rise=110,half=161.5f;float x,y;
 axis(th,0,0,&x,&y);box(x,y,deck-4,th,580,26,4,ROAD,CONCRETE,1);
 for(int side=-1;side<=1;side+=2){float v=side*9.f;
  for(int i=0;i<24;i++){float u0=-half+2*half*i/24,u1=u0+2*half/24,z0=crown-rise*(u0/half)*(u0/half),z1=crown-rise*(u1/half)*(u1/half),ax,ay,bx,by;
   axis(th,u0,v,&ax,&ay);axis(th,u1,v,&bx,&by);strut(ax,ay,z0,bx,by,z1,4.5f,6,CONCRETE,2);}}
 for(float u=-half+13;u<half;u+=27){float z=crown-rise*(u/half)*(u/half);axis(th,u,0,&x,&y);box(x,y,z,th,2,18,2.5f,CONCRETE,CONCRETE,1);}
 for(int k=0;k<16;k++){float u=-274+36.5f*k;
  for(int side=-1;side<=1;side+=2){float v=side*9.f;axis(th,u,v,&x,&y);
   float bottom=fabsf(u)<half?crown-rise*(u/half)*(u/half):groundAt(x,y)-2;
   if(deck-4-bottom>3)box(x,y,bottom,th,3.5f,3.5f,deck-4-bottom,CONCRETE,CONCRETE,1);}
  axis(th,u,0,&x,&y);box(x,y,deck-6,th,2.5f,22,2,CONCRETE,CONCRETE,1);}
}
/* Gateway Arch: weighted catenary, 192 m high and wide; section 16.5 m at the base, 5.2 m at the top. */
static void gatewayArch(float g){
 const float th=72.55f*DEG,f=.3048f;const int N=48;float px=0,py=0,pz=0;
 for(int i=0;i<=N;i++){double xf=-299.2239+598.4478*i/N,yf=693.8597-68.7672*cosh(.0100333*xf);
  float x,y,z=g+(float)yf*f;axis(th,(float)xf*f,0,&x,&y);
  if(i){float s=16.46f-(16.46f-5.18f)*fminf(fmaxf((pz+z)/2-g,0)/190.f,1);strut(px,py,pz,x,y,z,s*.85f,s*.85f,STEEL,s*.35f);}
  px=x;py=y;pz=z;}
}
/* Washington Monument: 152 m shaft, 16.8 m to 10.5 m square, 16.9 m pyramidion. */
static void washingtonMonument(float g){
 box(0,0,g-3,0,16.8f,16.8f,155.4f,MARBLE,MARBLE,.625f);box(0,0,g+152.4f,0,10.5f,10.5f,16.9f,MARBLE,MARBLE,0);
}
/* United States Capitol: 229 m north-south, dome to 88 m. */
static void capitol(float g){
 const float th=90*DEG;const RGB ROOF={204,204,198},BRONZE={88,78,66};float x,y;
 box(0,0,g-3,th,108,70,31,ROOF,WHITE,1);
 for(int s=-1;s<=1;s+=2){axis(th,s*82.f,0,&x,&y);box(x,y,g-3,th,66,100,28,ROOF,WHITE,1);}
 axis(th,0,-40,&x,&y);box(x,y,g-3,th,42,14,25,ROOF,WHITE,1); /* east portico */
 cyl(0,0,g+25,40,22,WHITE,1);cyl(0,0,g+47,33,10,WHITE,1);sph(0,0,g+35,33,44,WHITE);
 cyl(0,0,g+76,6,7,WHITE,.8f);cyl(0,0,g+83,2,5,BRONZE,.5f);
}
/* Lincoln Memorial: 57.8 x 36.1 m, 36 columns, 24 m high. */
static void lincolnMemorial(float g){
 const float th=90*DEG;float x,y;
 box(0,0,g-3,th,62,44,8,MARBLE,MARBLE,1);box(0,0,g+5,th,48,26,19,MARBLE,MARBLE,1);box(0,0,g+18,th,58,36,6.4f,MARBLE,MARBLE,1);
 for(int i=0;i<12;i++)for(int s=-1;s<=1;s+=2){axis(th,-27.5f+5*i,s*16.5f,&x,&y);cyl(x,y,g+5,2.3f,13,MARBLE,1);}
 for(int i=1;i<=6;i++)for(int s=-1;s<=1;s+=2){axis(th,s*27.5f,-16.5f+33*i/7.f,&x,&y);cyl(x,y,g+5,2.3f,13,MARBLE,1);}
}
/* Empire State Building: setbacks to 320 m, mast to 381 m, antenna to 443 m. */
static void empireState(float g){
 const float th=150.9f*DEG;const RGB STONE={196,190,178},MAST={212,208,198};
 static const float stack[6][4]={{-3,25,128,57},{25,85,78,52},{85,112,68,47},{112,300,61,43},{300,322,52,36},{322,345,40,28}};
 for(int i=0;i<6;i++)box(0,0,g+stack[i][0],th,stack[i][2],stack[i][3],stack[i][1]-stack[i][0],STONE,STONE,1);
 box(0,0,g+345,th,20,20,28,MAST,MAST,.6f);cyl(0,0,g+373,9,8,MAST,.6f);cyl(0,0,g+381,2.5f,62,MAST,.3f);
}
/* Willis Tower: nine 22.9 m tubes ending at 206, 272, 368 and 442 m; antennas to 527 m. */
static void willisTower(float g){
 const float th=.9f*DEG,s=22.86f;const RGB DARK={40,40,46},ANT={226,226,226};float x,y;
 static const float h[3][3]={{272,442,206},{368,442,368},{206,368,272}}; /* [west..east][south..north] */
 for(int i=0;i<3;i++)for(int j=0;j<3;j++){axis(th,(i-1)*s,(j-1)*s,&x,&y);box(x,y,g-3,th,s+.1f,s+.1f,h[i][j]+3,DARK,DARK,1);}
 for(int k=0;k<2;k++){axis(th,k?.1f*s:-1.1f*s,0,&x,&y);cyl(x,y,g+442,3,85,ANT,.35f);}
}
/* Luxor: glass pyramid, 182 m base, 109 m high. */
static void luxor(float g){const RGB GLASS={34,34,42};box(0,0,g-2,.3f*DEG,182,182,111,GLASS,GLASS,0);
 /* the Sky Beam from the apex: drawn at night only (c0.a 0) */
 const RGB BEAM={220,230,255};cyl(0,0,g+108,7,3500,BEAM,1);if(primCount[1])prims[1][primCount[1]-1].c0[3]=0;}
/* The STRAT: 350 m tower on three legs, pod at 246-291 m. */
static void stratTower(float g){
 const RGB T={228,226,222},POD={196,202,210};
 cyl(0,0,g-3,20,253,T,.6f);
 for(int i=0;i<3;i++){float a=(90+120*i)*DEG;strut(26*cosf(a),26*sinf(a),g-3,8*cosf(a),8*sinf(a),g+235,9,6,T,0);}
 cyl(0,0,g+246,36,9,T,1);cyl(0,0,g+255,50,28,POD,.92f);cyl(0,0,g+283,46,8,T,.75f);cyl(0,0,g+291,9,59,T,.3f);
}
/* Space Needle: three leg pairs pinched at 112 m, saucer at 145-167 m, spire to 184 m. */
static void spaceNeedle(float g){
 const RGB W={238,238,236},ROOF={222,222,220};
 cyl(0,0,g,7,150,W,1);
 for(int i=0;i<3;i++)for(int s=-1;s<=1;s+=2){float a=(90+120*i+12*s)*DEG,aw=(90+120*i+20*s)*DEG,at=(90+120*i+8*s)*DEG;
  strut(19*cosf(a),19*sinf(a),g,5.5f*cosf(aw),5.5f*sinf(aw),g+112,1.6f,1.6f,W,.5f);
  strut(5.5f*cosf(aw),5.5f*sinf(aw),g+112,10*cosf(at),10*sinf(at),g+147,1.6f,1.6f,W,.5f);}
 cyl(0,0,g+145,20,10,W,2.1f);cyl(0,0,g+155,42,6,W,.97f);cyl(0,0,g+161,40,6,ROOF,.35f);cyl(0,0,g+167,2,17,W,.3f);
}
/* Statue of Liberty: Fort Wood, granite pedestal to 47 m, copper figure and torch to 93 m. */
static void statueOfLiberty(float g){
 const RGB COPPER={112,166,146},GOLD={204,166,72};
 cyl(0,0,g-2,90,8,GRANITE,1);box(0,0,g+6,0,28,28,14,GRANITE,GRANITE,.75f);box(0,0,g+20,0,21,21,27,GRANITE,GRANITE,.85f);
 float face=-55*DEG,rx=cosf(face-90*DEG),ry=sinf(face-90*DEG),fx=cosf(face),fy=sinf(face);
 cyl(0,0,g+47,11,34,COPPER,.5f);sph(fx*.6f,fy*.6f,g+79.5f,5,6.5f,COPPER);
 float hx=rx*4.5f+fx*.8f,hy=ry*4.5f+fy*.8f;strut(rx*2.6f,ry*2.6f,g+76,hx,hy,g+89,1.7f,1.7f,COPPER,.4f);
 cyl(hx,hy,g+89,2.2f,2.5f,GOLD,1.3f);sph(hx,hy,g+91.2f,2,2.8f,GOLD);
}

/* ------------------------------------------------------------ Duluth and Tucson */
/* Real metres east/north of the landmark anchor for a lat/lon (same latitude scale as the frame stretch). */
static double anchorLat,anchorLon;
static void at(double lat,double lon,float *x,float *y){const double m=6371000*3.14159265358979/180;*x=(float)((lon-anchorLon)*m*cos(anchorLat*DEG));*y=(float)((lat-anchorLat)*m);}
/* Elevated road along a polyline (lat/lon pairs), deck top from a height profile,
   column bents every ~45 m where the ground is more than 4 m below the deck. */
typedef float (*DeckProfile)(float s,float total);
static void deckAlong(const double (*ll)[2],int n,float width,DeckProfile profile,RGB top,RGB side){
 float px[64],py[64],acc[64];float total=0;
 for(int i=0;i<n&&i<64;i++){at(ll[i][0],ll[i][1],&px[i],&py[i]);acc[i]=i?acc[i-1]+hypotf(px[i]-px[i-1],py[i]-py[i-1]):0;}
 total=acc[n-1];
 for(int i=1;i<n;i++){float seg=acc[i]-acc[i-1];int k=(int)ceilf(seg/30);if(k<1)k=1;
  for(int j=0;j<k;j++){float t0=(float)j/k,t1=(float)(j+1)/k,s=acc[i-1]+seg*(t0+t1)/2;
   float x0=px[i-1]+(px[i]-px[i-1])*t0,y0=py[i-1]+(py[i]-py[i-1])*t0,x1=px[i-1]+(px[i]-px[i-1])*t1,y1=py[i-1]+(py[i]-py[i-1])*t1;
   float xm=(x0+x1)/2,ym=(y0+y1)/2,yaw=atan2f(y1-y0,x1-x0),z=profile(s,total),g=groundAt(xm,ym);if(z<g+1.5f)z=g+1.5f;
   box(xm,ym,z-3,yaw,seg/k+.6f,width,3,top,side,1);
   if(fmodf(s,45)<seg/k&&z-3-g>4)for(int sv=-1;sv<=1;sv+=2){float cx=xm-sinf(yaw)*sv*width*.3f,cy=ym+cosf(yaw)*sv*width*.3f;
    box(cx,cy,g-2,yaw,3,3.5f,z-3-g+2,side,side,1);}}}
}
/* Point along a polyline at distance s. */
static void alongPoint(const double (*ll)[2],int n,float s,float *x,float *y,float *yaw){
 float ax,ay,bx,by;at(ll[0][0],ll[0][1],&ax,&ay);
 for(int i=1;i<n;i++){at(ll[i][0],ll[i][1],&bx,&by);float seg=hypotf(bx-ax,by-ay);
  if(s<=seg||i==n-1){float t=seg>0?fminf(s/seg,1):0;*x=ax+(bx-ax)*t;*y=ay+(by-ay)*t;*yaw=atan2f(by-ay,bx-ax);return;}
  s-=seg;ax=bx;ay=by;}
}
/* Through truss over a span: top chord a parabola rising `rise` above the deck, verticals and diagonals. */
static void trussSpan(float cx,float cy,float yaw,float deckTop,float span,float rise,float halfWidth,RGB c){
 const int N=12;float ux=cosf(yaw),uy=sinf(yaw),vx=-uy,vy=ux;
 for(int side=-1;side<=1;side+=2){float ox=vx*side*halfWidth,oy=vy*side*halfWidth;
  for(int i=0;i<N;i++){float s0=-span/2+span*i/N,s1=s0+span/N;
   float h0=deckTop+4+rise*(1-(2*s0/span)*(2*s0/span)),h1=deckTop+4+rise*(1-(2*s1/span)*(2*s1/span));
   strut(cx+ux*s0+ox,cy+uy*s0+oy,h0,cx+ux*s1+ox,cy+uy*s1+oy,h1,1.6f,1.6f,c,.8f);                 /* top chord */
   box(cx+ux*s1+ox,cy+uy*s1+oy,deckTop,yaw,1,1,h1-deckTop,c,c,1);                                  /* vertical */
   strut(cx+ux*s0+ox,cy+uy*s0+oy,deckTop,cx+ux*s1+ox,cy+uy*s1+oy,h1,.8f,.8f,c,0);}                 /* diagonal */
  box(cx+ox,cy+oy,deckTop-2,yaw,span,1.4f,2.5f,c,c,1);}                                             /* bottom chord */
 for(int i=1;i<N;i+=2){float s=-span/2+span*i/N,h=deckTop+4+rise*(1-(2*s/span)*(2*s/span));
  box(cx+ux*s,cy+uy*s,h-1,yaw,1,2*halfWidth,1,c,c,1);}                                             /* top bracing */
}
static const RGB BRIDGE_GREEN={70,98,86},BRIDGE_GREY={150,156,160},STONE={96,98,108};
#define LAKE 183.f
/* Duluth Aerial Lift Bridge: two 68.6 m lattice towers 118 m apart, top truss, lift span at the road. */
static void aerialLiftBridge(float g){
 (void)g;float ax,ay,bx,by;at(46.77957,-92.09329,&ax,&ay);at(46.77834,-92.09245,&bx,&by);
 float yaw=atan2f(by-ay,bx-ax),ux=cosf(yaw),uy=sinf(yaw),vx=-uy,vy=ux,cx=(ax+bx)/2,cy=(ay+by)/2,top=LAKE+68.6f;
 const RGB S={206,210,214};
 for(int t=-1;t<=1;t+=2){float tx=cx+ux*t*62,ty=cy+uy*t*62;
  for(int a=-1;a<=1;a+=2)for(int b=-1;b<=1;b+=2){float px=tx+ux*a*3.5f+vx*b*9.5f,py=ty+uy*a*3.5f+vy*b*9.5f;box(px,py,LAKE-2,yaw,1.6f,1.6f,top-LAKE+2,S,S,1);}
  for(float z=LAKE+8;z<top;z+=10)for(int b=-1;b<=1;b+=2){float px=tx+vx*b*9.5f,py=ty+vy*b*9.5f;   /* X bracing on the faces */
   strut(px-ux*3.5f,py-uy*3.5f,z,px+ux*3.5f,py+uy*3.5f,z+10,.6f,.6f,S,0);strut(px+ux*3.5f,py+uy*3.5f,z,px-ux*3.5f,py-uy*3.5f,z+10,.6f,.6f,S,0);}
  box(tx,ty,LAKE-3,yaw,12,24,6,CONCRETE,CONCRETE,1);}
 for(int b=-1;b<=1;b+=2){float ox=vx*b*9.5f,oy=vy*b*9.5f;box(cx+ox,cy+oy,top-13,yaw,131,1.5f,13,S,S,1);
  for(int i=0;i<12;i++){float s0=-62+124.f*i/12,s1=s0+124.f/12;strut(cx+ux*s0+ox,cy+uy*s0+oy,top-13,cx+ux*s1+ox,cy+uy*s1+oy,top,.7f,.7f,S,0);}}
 box(cx,cy,LAKE+5,yaw,118,14,1.5f,ROAD,S,1);
 for(int b=-1;b<=1;b+=2)box(cx+vx*b*7,cy+vy*b*7,LAKE+5,yaw,118,1,7,S,S,1);
}
static const double BLATNIK[][2]={{46.73488,-92.09772},{46.73780,-92.09840},{46.74100,-92.09905},{46.74500,-92.09960},{46.74922,-92.10098},{46.75200,-92.10290},{46.75530,-92.10528}};
static float blatnikProfile(float s,float total){(void)total;float peak=LAKE+40,d=fabsf(s-1640);return peak-(d<120?0:.045f*(d-120));}
static void blatnikBridge(float g){
 (void)g;anchorLat=46.74922;anchorLon=-92.10098;
 deckAlong(BLATNIK,7,23,blatnikProfile,ROAD,BRIDGE_GREEN);
 float x,y,yaw;alongPoint(BLATNIK,7,1640,&x,&y,&yaw);trussSpan(x,y,yaw,LAKE+40,183,26,11,BRIDGE_GREEN);
}
static const double BONG[][2]={{46.72778,-92.13416},{46.72960,-92.13860},{46.73158,-92.14334},{46.73300,-92.14600},{46.73474,-92.14919}};
static float bongProfile(float s,float total){(void)total;float peak=LAKE+40,d=fabsf(s-1035);return peak-(d<90?0:.05f*(d-90));}
static void bongBridge(float g){
 (void)g;anchorLat=46.73158;anchorLon=-92.14334;
 deckAlong(BONG,5,24,bongProfile,ROAD,BRIDGE_GREY);
 float x,y,yaw;alongPoint(BONG,5,1035,&x,&y,&yaw);
 float ux=cosf(yaw),uy=sinf(yaw),vx=-uy,vy=ux;const float span=165,rise=34,deck=LAKE+40;
 for(int side=-1;side<=1;side+=2){float ox=vx*side*13,oy=vy*side*13;   /* tied arch with hangers */
  for(int i=0;i<16;i++){float s0=-span/2+span*i/16,s1=s0+span/16,h0=deck+rise*(1-(2*s0/span)*(2*s0/span)),h1=deck+rise*(1-(2*s1/span)*(2*s1/span));
   strut(x+ux*s0+ox,y+uy*s0+oy,h0,x+ux*s1+ox,y+uy*s1+oy,h1,2.2f,2.2f,BRIDGE_GREY,1);
   if(i)box(x+ux*s0+ox,y+uy*s0+oy,deck,yaw,.5f,.5f,h0-deck,BRIDGE_GREY,BRIDGE_GREY,1);}}
 for(int i=2;i<15;i+=3){float s=-span/2+span*i/16,h=deck+rise*(1-(2*s/span)*(2*s/span));box(x+ux*s,y+uy*s,h-1,yaw,1.2f,26,1.2f,BRIDGE_GREY,BRIDGE_GREY,1);}
}
/* Canal Park lights: North Pier Light, South Breakwater Inner and Outer Lights. */
static void canalLights(float g){
 (void)g;anchorLat=46.7795;anchorLon=-92.0905;float x,y;const RGB LANTERN={40,42,46},RED={170,46,40},BUFF={214,200,170};
 at(46.780935,-92.088255,&x,&y);cyl(x,y,LAKE+2,4.2f,10,WHITE,.62f);cyl(x,y,LAKE+12,2.4f,2.4f,LANTERN,1);cyl(x,y,LAKE+14.4f,2.6f,1.2f,RED,.3f);
 at(46.78007,-92.087705,&x,&y);box(x,y,LAKE+2,0,12,7,5,RED,BUFF,1);box(x+3,y,LAKE+2,0,4.5f,4.5f,13,RED,BUFF,1);cyl(x+3,y,LAKE+15,2.6f,2.5f,LANTERN,1);
 at(46.77871,-92.09202,&x,&y);box(x,y,LAKE+2,0,5,5,19,WHITE,WHITE,.45f);cyl(x,y,LAKE+21,2.2f,2.2f,LANTERN,1);
}
/* Grain elevators (OpenStreetMap silo outlines) and the CN ore docks in the harbour. */
static const float DULUTH_SILOS[][3]={{46.775930f,-92.103383f,33.8f},{46.769153f,-92.113377f,28.1f},{46.769193f,-92.112998f,28.0f},{46.769228f,-92.112643f,23.8f},
 {46.769024f,-92.112636f,19.2f},{46.769132f,-92.112380f,18.8f},{46.765962f,-92.106286f,11.2f},{46.766008f,-92.106149f,10.4f},{46.766058f,-92.105994f,10.8f},
 {46.766119f,-92.105848f,10.7f},{46.766172f,-92.105705f,10.6f},{46.766219f,-92.105555f,10.7f},{46.766276f,-92.105408f,10.8f},{46.766328f,-92.105263f,10.2f},
 {46.766230f,-92.105183f,10.8f},{46.766172f,-92.105338f,9.6f},{46.766124f,-92.105481f,10.5f},{46.766071f,-92.105631f,9.9f},{46.766020f,-92.105772f,10.7f},
 {46.765965f,-92.105922f,10.5f},{46.765912f,-92.106068f,10.1f},{46.765856f,-92.106218f,10.6f}};
static void duluthHarbour(float g){
 (void)g;anchorLat=46.7600;anchorLon=-92.1150;float x,y;const RGB BIN={206,200,186},DOCK={118,100,88},RUST={132,84,60};
 for(int i=0;i<(int)(sizeof(DULUTH_SILOS)/sizeof(DULUTH_SILOS[0]));i++){at(DULUTH_SILOS[i][0],DULUTH_SILOS[i][1],&x,&y);
  float gg=groundAt(x,y);cyl(x,y,gg-2,DULUTH_SILOS[i][2],DULUTH_SILOS[i][2]>20?32:38,BIN,1);}
 /* elevator bin blocks with headhouses */
 at(46.769412,-92.111727,&x,&y);{float gg=groundAt(x,y),yaw=23.7f*DEG;box(x,y,gg-2,yaw,97,28,40,BIN,BIN,1);box(x+cosf(yaw)*40,y+sinf(yaw)*40,gg-2,yaw,16,20,62,BIN,BIN,1);}
 at(46.767618,-92.107931,&x,&y);{float gg=groundAt(x,y),yaw=27.1f*DEG;box(x,y,gg-2,yaw,327,25,38,BIN,BIN,1);
  for(int k=-1;k<=1;k+=2)box(x+cosf(yaw)*k*120,y+sinf(yaw)*k*120,gg-2,yaw,18,24,58,BIN,BIN,1);}
 /* CN ore docks 5 and 6: 755 m concrete docks with the steel pocket superstructure */
 static const float ore[2][5]={{46.748561f,-92.134529f,-46.7f,755,30},{46.750056f,-92.132283f,-46.0f,758,32.7f}};
 for(int i=0;i<2;i++){at(ore[i][0],ore[i][1],&x,&y);float yaw=ore[i][2]*DEG;
  box(x,y,LAKE-3,yaw,ore[i][3],ore[i][4],17,DOCK,DOCK,1);box(x,y,LAKE+14,yaw,ore[i][3]-6,ore[i][4]*.7f,9,RUST,RUST,1);
  for(int k=0;k<24;k++){float s=-ore[i][3]/2+ore[i][3]*(k+.5f)/24;box(x+cosf(yaw)*s,y+sinf(yaw)*s,LAKE+23,yaw,3,ore[i][4]*.9f,4,RUST,RUST,1);}}
}
/* Enger Tower: five-storey octagonal bluestone tower, 24 m. */
static void engerTower(float g){cyl(0,0,g-1,9,24,STONE,.88f);cyl(0,0,g+23,9.4f,1.6f,STONE,1);cyl(0,0,g+24.6f,4,3,(RGB){60,64,70},.2f);}

/* Mission San Xavier del Bac: white church facing south, two bell towers (the east one without
   its dome), crossing dome, convento to the east. */
static void sanXavier(float g){
 const RGB W={238,234,224},TRIM={200,170,120};float cx=-18;
 box(cx,0,g-1,90*DEG,38,12,14,W,W,1);                                         /* nave, north-south */
 box(cx,-19,g-1,0,27,4,16,W,TRIM,1);                                          /* facade */
 for(int s=-1;s<=1;s+=2){box(cx+s*11,-17,g-1,0,7,7,20,W,W,1);box(cx+s*11,-17,g+19,0,5,5,5,W,W,1);}
 cyl(cx-11,-17,g+24,4,1.5f,W,1);sph(cx-11,-17,g+23,4.4f,5.5f,W);cyl(cx-11,-17,g+28,1.2f,2,W,.4f);  /* west tower dome and lantern */
 cyl(cx,6,g+13,10,3,W,1);sph(cx,6,g+10,10,13,W);cyl(cx,6,g+22.5f,1.6f,2.5f,W,.4f);                 /* crossing dome */
 box(18,4,g-1,0,40,48,5.5f,(RGB){214,198,170},(RGB){226,214,190},1);                                 /* convento */
}
/* Sentinel Peak "A": whitewashed rock letter about 49 m tall on the east slope, readable from the city. */
static void sentinelA(float g){
 (void)g;const RGB A={240,240,236};const float bx=170,tx=128,half=14;   /* x east of the peak: letter bottom (east) and apex (west) */
 for(int side=-1;side<=1;side+=2)for(int k=0;k<4;k++){
  float t0=k/4.f,t1=(k+1)/4.f,x0=bx+(tx-bx)*t0,x1=bx+(tx-bx)*t1,y0=side*half*(1-t0),y1=side*half*(1-t1);
  strut(x0,y0,groundAt(x0,y0)+.6f,x1,y1,groundAt(x1,y1)+.6f,1.2f,7,A,1);}
 float xm=bx+(tx-bx)*.4f,ym=half*.6f;strut(xm,-ym,groundAt(xm,-ym)+.6f,xm,ym,groundAt(xm,ym)+.6f,1.2f,6,A,0);
}
/* Arizona Stadium: oval bowl of raked stands around the north-south field, west-side press box. */
static void arizonaStadium(float g){
 const RGB SEAT={150,40,52},CONC={196,190,180};const int N=28;const float ia=78,ib=46,oa=104,ob=110;   /* a: north-south, b: east-west */
 for(int i=0;i<N;i++){float a0=2*3.14159265f*i/N,a1=2*3.14159265f*(i+1)/N,am=(a0+a1)/2;
  float ix=ib*cosf(am),iy=ia*sinf(am),ox=ob*cosf(am),oy=oa*sinf(am);
  float w=hypotf(ob*(cosf(a1)-cosf(a0)),oa*(sinf(a1)-sinf(a0)))*1.08f;
  strut(ix,iy,g+2,ox,oy,g+27,1.5f,w*.85f,SEAT,0);
  box(ox,oy,g-1,atan2f(oy,ox)+1.5707963f,w,2,28,CONC,CONC,1);}
 box(-ob-6,0,g-1,90*DEG,150,16,46,CONC,(RGB){170,176,186},1);                   /* west press box and suites */
}
/* Davis-Monthan AMARG storage: rows of parked aircraft inside the storage areas (OpenStreetMap outlines, ODbL). */
static const double AMARG_A[][2]={{32.15597,-110.84116},{32.14979,-110.84120},{32.14952,-110.84128},{32.14852,-110.84172},{32.14811,-110.84174},{32.14811,-110.84215},{32.14930,-110.84519},{32.14934,-110.84530},{32.15048,-110.84814},{32.15073,-110.84867},{32.15431,-110.85479},{32.15635,-110.85331},{32.15629,-110.84610},{32.15793,-110.84604},{32.15803,-110.84485},{32.15792,-110.84485},{32.15788,-110.84389},{32.15788,-110.84319},{32.15598,-110.84321},{32.15597,-110.84116}};
static const double AMARG_B[][2]={{32.14706,-110.84036},{32.14683,-110.83994},{32.14658,-110.83949},{32.14611,-110.83872},{32.14606,-110.83835},{32.14577,-110.83819},{32.14415,-110.83554},{32.14349,-110.83452},{32.14634,-110.83120},{32.14654,-110.83143},{32.14928,-110.82813},{32.14813,-110.82680},{32.14807,-110.81813},{32.14806,-110.81612},{32.14655,-110.81614},{32.14651,-110.81210},{32.14803,-110.81208},{32.14801,-110.80978},{32.15569,-110.80974},{32.16224,-110.80976},{32.16225,-110.81819},{32.16226,-110.82339},{32.16227,-110.82832},{32.16227,-110.83259},{32.16228,-110.83621},{32.16228,-110.84027},{32.16154,-110.84026},{32.16068,-110.84019},{32.15982,-110.84013},{32.15612,-110.84015},{32.15612,-110.84029},{32.15531,-110.84030},{32.15505,-110.84030},{32.15037,-110.84036},{32.14737,-110.84036},{32.14706,-110.84036}};
static int insideLL(const double (*p)[2],int n,double lat,double lon){int in=0;
 for(int i=0,j=n-1;i<n;j=i++)if((p[i][0]>lat)!=(p[j][0]>lat)&&lon<(p[j][1]-p[i][1])*(lat-p[i][0])/(p[j][0]-p[i][0])+p[i][1])in=!in;return in;}
static void boneyard(float g){
 (void)g;anchorLat=32.1600;anchorLon=-110.8400;
 static const float type[5][4]={{16,11,4.5f,0},{16,17.5f,4.5f,0},{30,40,11.6f,1},{41,40,12.7f,1},{48,56,12.4f,1}}; /* length, span, tail, big */
 const RGB PAINT[3]={{230,230,226},{214,214,210},{142,146,152}};
 const double *polys[2]={&AMARG_A[0][0],&AMARG_B[0][0]};const int counts[2]={20,36};
 const double m=6371000*3.14159265358979/180;
 for(int p=0;p<2;p++){const double (*poly)[2]=(const double (*)[2])polys[p];
  double la0=90,la1=-90,lo0=180,lo1=-180;for(int i=0;i<counts[p];i++){la0=fmin(la0,poly[i][0]);la1=fmax(la1,poly[i][0]);lo0=fmin(lo0,poly[i][1]);lo1=fmax(lo1,poly[i][1]);}
  int row=0;for(double lat=la0+30/m;lat<la1-20/m;lat+=58/m,row++){int col=0;
   for(double lon=lo0+25/(m*cos(lat*DEG));lon<lo1-25/(m*cos(lat*DEG));lon+=44/(m*cos(lat*DEG)),col++){
    if(!insideLL(poly,counts[p],lat,lon))continue;unsigned h=(unsigned)(row*7919+col*104729+p*31337);h^=h>>13;h*=2654435761u;h^=h>>16;
    if(h%10<3)continue;                                                          /* gaps */
    int t=(int)((row/3+p)%5);if(type[t][3]>0&&col%2)continue;                     /* big aircraft need two slots */
    const float *T=type[t];float x,y;at(lat,lon,&x,&y);float gg=groundAt(x,y),yaw=(h&16?90:-90)*DEG,cx=cosf(yaw),cy=sinf(yaw);
    RGB c=PAINT[h%3];
    box(x,y,gg+.8f,yaw,T[0],T[0]*.11f,T[0]*.1f,c,c,.8f);                                         /* fuselage */
    box(x+cx*T[0]*.04f,y+cy*T[0]*.04f,gg+.8f+T[0]*.05f,yaw,T[0]*.17f,T[1],.6f,c,c,1);           /* wing */
    box(x-cx*T[0]*.42f,y-cy*T[0]*.42f,gg+.8f+T[0]*.08f,yaw,T[0]*.13f,.5f,T[2]-T[0]*.08f-.8f,c,c,.6f);}}} /* fin */
}
/* Kitt Peak National Observatory: Mayall 4 m and the other domes, the McMath-Pierce solar telescope, a VLBA dish. */
static void kittPeak(float g){
 (void)g;anchorLat=31.9600;anchorLon=-111.6000;float x,y;const RGB D={240,240,238};
 static const float domes[][4]={{31.964030f,-111.600035f,32,36},{31.963075f,-111.600195f,13,13},{31.958065f,-111.600720f,15,12},
  {31.958110f,-111.598350f,14,14},{31.959535f,-111.598490f,9,8},{31.958140f,-111.602215f,8,7},{31.951570f,-111.615890f,10,9},
  {31.951725f,-111.616680f,8,7},{31.961700f,-111.599980f,7,6},{31.962220f,-111.600485f,6,5}};
 for(int i=0;i<(int)(sizeof(domes)/sizeof(domes[0]));i++){at(domes[i][0],domes[i][1],&x,&y);float gg=groundAt(x,y),dd=domes[i][2],hh=domes[i][3];
  cyl(x,y,gg-2,dd,hh+2,D,1);sph(x,y,gg+hh-dd/2,dd,dd,D);}
 at(31.95825,-111.59540,&x,&y);{float gg=groundAt(x,y);box(x,y+28,gg-2,0,9,9,35.5f,D,D,1);strut(x,y+26,gg+30,x,y-36,gg-3,8,8,D,0);}
 at(31.956315,-111.612425,&x,&y);{float gg=groundAt(x,y);box(x,y,gg-1,0,5,5,12,D,D,.8f);prim(3,x,y,gg+9,0,50*DEG,25,25,5,D,D,1);}
}

/* ------------------------------------------------------------ Las Vegas Strip resorts */
/* Outlines and heights from OpenStreetMap (ODbL; the OSM boxes under them are dropped in
   thor_objects.c), shapes modelled by hand. c0.a flags for the object shader: */
#define HOTEL 204 /* night windows, floodlight wash in the wall colour, LED crown */
#define NEON 102  /* lights itself at night; the Sphere shows a picture day and night */
static int markK[3];
static void markStart(void){memcpy(markK,primCount,sizeof(markK));}
static void markAs(unsigned char a){for(int k=0;k<3;k++)for(int i=markK[k];i<primCount[k];i++)prims[k][i].c0[3]=a;}
typedef struct {float end,h;} Step;
/* A tower wing from the hub (x,y) along th, stepping down: {end m from the hub, height}; cap: hip roof height. */
static void wing(float x,float y,float g,float th,float w,const Step *st,int n,RGB wall,RGB roof,float cap){
 float a=0,px,py;
 for(int i=0;i<n;i++){float b=st[i].end,h=st[i].h;axis(th,(a+b)/2,0,&px,&py);
  markStart();box(x+px,y+py,g-2,th,b-a,w,h+2,roof,wall,1);markAs(HOTEL);
  if(cap>0)box(x+px,y+py,g+h,th,b-a,w,cap,roof,roof,.55f);
  a=b;}
}
/* A curved slab along a centreline (local metres from (x,y)). */
static void slab(float x,float y,float g,const float (*c)[2],int n,float w,float h,RGB wall,RGB top){
 markStart();
 for(int i=0;i+1<n;i++){float dx=c[i+1][0]-c[i][0],dy=c[i+1][1]-c[i][1];
  box(x+(c[i][0]+c[i+1][0])/2,y+(c[i][1]+c[i+1][1])/2,g-2,atan2f(dy,dx),hypotf(dx,dy)+w*.35f,w,h+2,top,wall,1);}
 markAs(HOTEL);
}
static void site(double lat,double lon,float *x,float *y,float *g){at(lat,lon,x,y);*g=groundAt(*x,*y);}

static void mandalayBay(void){
 float x,y,g;site(36.09183,-115.17482,&x,&y,&g);const RGB GOLD={204,162,78},ROOF={150,128,96};
 static const Step st[3]={{55,146},{80,128},{101,108}};
 const float th[3]={90*DEG,-28*DEG,208*DEG};for(int i=0;i<3;i++)wing(x,y,g,th[i],20,st,3,GOLD,ROOF,0);
 markStart();cyl(x,y,g-2,30,152,GOLD,.8f);markAs(HOTEL);
}
static void excalibur(void){
 float x,y,g;site(36.10469,-115.17622,&x,&y,&g);x+=20;y+=1;
 const RGB W={236,232,222},ROOF={196,194,188},RED={196,52,44},BLUE={52,84,168},GOLD={214,170,64};
 const Step w1[1]={{103,81}},w2[1]={{90,81}};
 wing(x,y,g,180*DEG,19,w1,1,W,ROOF,0);wing(x,y,g,64*DEG,18,w2,1,W,ROOF,0);wing(x,y,g,-64*DEG,18,w2,1,W,ROOF,0);
 /* the castle front towards the Strip: a wall and turrets with coloured cone roofs */
 box(x+60,y,g-2,90*DEG,70,26,24,W,W,1);
 static const float tur[][3]={{48,30,36},{48,-30,36},{62,15,44},{62,-15,44},{74,0,52},{54,0,40},{78,24,30},{78,-24,30}};
 const RGB cone[3]={RED,BLUE,GOLD};
 for(int i=0;i<8;i++){float h=tur[i][2];cyl(x+tur[i][0],y+tur[i][1],g-2,14,h+2,W,1);cyl(x+tur[i][0],y+tur[i][1],g+h,17,20,cone[i%3],0);}
 for(int i=0;i<3;i++){float a=(i==0?180:i==1?64:-64)*DEG,l=i?90:103,px,py;axis(a,l-9,0,&px,&py);cyl(x+px,y+py,g+79,16,4,W,1);cyl(x+px,y+py,g+83,19,24,cone[i],0);
  axis(a,l*.55f,0,&px,&py);cyl(x+px,y+py,g+79,12,3,W,1);cyl(x+px,y+py,g+82,14,16,cone[(i+1)%3],0);}
}
static void parisLasVegas(void){
 float x,y,g;const RGB CREAM={228,214,186},SLATE={96,108,122},BRONZE={138,96,64},TAN={206,190,160};
 /* casino podium, then the hotel tower: four wings */
 site(36.11222,-115.17110,&x,&y,&g);box(x+38,y+1,g-2,0,300,170,20,TAN,TAN,1);
 site(36.11249,-115.17051,&x,&y,&g);
 static const Step st[2]={{55,112},{80,100}};
 for(int i=0;i<4;i++)wing(x,y,g,(45+90*i)*DEG,20,st,2,CREAM,SLATE,7);
 /* the Eiffel Tower at half scale: legs to the first and second levels, the upper column, the mast */
 site(36.11243,-115.17216,&x,&y,&g);markStart();
 for(int i=0;i<4;i++){float a=90*i*DEG,c=cosf(a),s=sinf(a);
  strut(x+38*c,y+38*s,g-1,x+22*c,y+22*s,g+29,9,9,BRONZE,0);strut(x+20*c,y+20*s,g+33,x+11*c,y+11*s,g+58,6,6,BRONZE,0);}
 box(x,y,g+29,45*DEG,32,32,4,BRONZE,BRONZE,1);box(x,y,g+58,45*DEG,17,17,3,BRONZE,BRONZE,1);
 box(x,y,g+61,45*DEG,13,13,79,BRONZE,BRONZE,.3f);box(x,y,g+140,45*DEG,5,5,8,BRONZE,BRONZE,.8f);cyl(x,y,g+148,1.5f,17,BRONZE,.5f);
 markAs(NEON);
 /* the Montgolfier balloon sign */
 site(36.11180,-115.17195,&x,&y,&g);cyl(x,y,g-1,5,18,CREAM,1);markStart();sph(x,y,g+16,22,26,(RGB){36,72,170});markAs(NEON);
}
static void bellagio(void){
 float x,y,g;site(36.11312,-115.17646,&x,&y,&g);const RGB WALL={226,206,168},TERRA={176,96,64};
 static const Step st[3]={{50,155},{85,138},{118,118}};
 wing(x,y,g,76*DEG,26,st,3,WALL,TERRA,6);wing(x,y,g,-76*DEG,26,st,3,WALL,TERRA,6);wing(x,y,g,180*DEG,26,st,3,WALL,TERRA,6);
}
static void sphere(void){
 float x,y,g;site(36.12124,-115.16210,&x,&y,&g);
 markStart();sph(x+3,y,g+112-157,157,157,(RGB){58,60,68});markAs(NEON);
}
static void venetian(void){
 float x,y,g;const RGB WALL={228,214,186},TILE={176,96,70};
 site(36.12151,-115.16900,&x,&y,&g);x+=5;y+=3;
 static const Step a[2]={{70,145},{110,130}},b[2]={{55,145},{85,130}};
 wing(x,y,g,180*DEG,31,a,2,WALL,TILE,6);wing(x,y,g,45*DEG,30,b,2,WALL,TILE,6);wing(x,y,g,-45*DEG,30,b,2,WALL,TILE,6);
 site(36.12175,-115.17110,&x,&y,&g);box(x,y,g-2,0,11,11,74,(RGB){190,110,80},(RGB){190,110,80},1);
 box(x,y,g+72,0,11,11,13,(RGB){110,150,120},(RGB){110,150,120},0);
 /* the Palazzo */
 const RGB PW={214,194,150},PR={176,150,110};
 site(36.12399,-115.16784,&x,&y,&g);x+=15;
 static const Step n[2]={{50,196},{82,170}},e[1]={{57,180}},sw[2]={{60,190},{94,160}};
 wing(x,y,g,89*DEG,33,n,2,PW,PR,0);wing(x,y,g,-36*DEG,30,e,1,PW,PR,0);wing(x,y,g,217*DEG,26,sw,2,PW,PR,0);
}
static void wynnEncore(void){
 float x,y,g;const RGB BRONZE={176,132,82},TOP={150,116,80};
 static const float wy[][2]={{-1,-100},{12,-60},{13,-20},{10,20},{2,55},{-12,90},{-27,115}};
 static const float en[][2]={{-62,55},{-40,25},{-23,5},{-5,-15},{20,-32},{45,-40},{67,-47}};
 site(36.12658,-115.16555,&x,&y,&g);slab(x,y,g,wy,7,26,187,BRONZE,TOP);
 site(36.12944,-115.16471,&x,&y,&g);slab(x,y,g,en,7,22,192,BRONZE,TOP);
}
static void fontainebleau(void){
 float x,y,g;site(36.13794,-115.15946,&x,&y,&g);
 static const float c[][2]={{-57,50},{-46,10},{-30,-5},{5,-18},{30,-14},{55,5},{89,26}};
 slab(x,y,g,c,7,26,224,(RGB){70,110,160},(RGB){90,110,130});
}
/* The High Roller: 158 m wheel, top at 167 m, 28 cabins, on an A-frame. */
static void highRoller(void){
 float x,y,g;site(36.117624,-115.168221,&x,&y,&g);const RGB W={232,232,236},CAB={180,210,230};
 const float R=79,hz=g+88.5f;
 markStart();
 for(int i=0;i<36;i++){float a=i*10*DEG,b=(i+1)*10*DEG;strut(x,y+R*cosf(a),hz+R*sinf(a),x,y+R*cosf(b),hz+R*sinf(b),2.6f,2.6f,W,.5f);}
 markAs(NEON);
 for(int i=0;i<18;i++){float a=i*20*DEG;strut(x,y,hz,x,y+R*cosf(a),hz+R*sinf(a),.5f,.5f,W,0);}
 strut(x-7,y,hz,x+7,y,hz,7,7,W,0);
 for(int s=-1;s<=1;s+=2){strut(x-20,y+44*s,g-1,x-6,y,hz,4,4,W,0);strut(x+20,y+44*s,g-1,x+6,y,hz,4,4,W,0);}
 markStart();for(int i=0;i<28;i++){float a=i*(360.f/28)*DEG;sph(x,y+(R+5)*cosf(a),hz+(R+5)*sinf(a)-4,8,8,CAB);}markAs(NEON);
}
static void stripResorts(float g){
 (void)g;anchorLat=36.1150;anchorLon=-115.1700;
 mandalayBay();excalibur();parisLasVegas();bellagio();sphere();venetian();wynnEncore();fontainebleau();highRoller();
}

typedef struct {const char *name;double lat,lon;void (*build)(float ground);double radius;int built,fine;} Landmark; /* radius 0: DRAW_RADIUS */
static Landmark landmarks[]={
 {"Golden Gate Bridge",37.819777,-122.478551,goldenGate},
 {"Hoover Dam",36.015930,-114.737789,hooverDam},
 {"Hoover Dam Bypass bridge",36.012744,-114.741840,tillmanBridge},
 {"Gateway Arch",38.624611,-90.184971,gatewayArch},
 {"Washington Monument",38.889475,-77.035242,washingtonMonument},
 {"US Capitol",38.889811,-77.008940,capitol},
 {"Lincoln Memorial",38.889272,-77.050172,lincolnMemorial},
 {"Empire State Building",40.748442,-73.985659,empireState},
 {"Willis Tower",41.878735,-87.635962,willisTower},
 {"Luxor",36.095471,-115.175804,luxor},
 {"The STRAT",36.147409,-115.155521,stratTower},
 {"Las Vegas Strip resorts",36.1150,-115.1700,stripResorts},
 {"Space Needle",47.620506,-122.349303,spaceNeedle},
 {"Statue of Liberty",40.689243,-74.044542,statueOfLiberty},
 {"Aerial Lift Bridge",46.778955,-92.092870,aerialLiftBridge},
 {"Blatnik Bridge",46.74922,-92.10098,blatnikBridge},
 {"Bong Bridge",46.73158,-92.14334,bongBridge},
 {"Canal Park lights",46.7795,-92.0905,canalLights},
 {"Duluth elevators and ore docks",46.7600,-92.1150,duluthHarbour},
 {"Enger Tower",46.776111,-92.124955,engerTower},
 {"Mission San Xavier del Bac",32.107284,-111.007835,sanXavier},
 {"Sentinel Peak A",32.21025,-110.99234,sentinelA},
 {"Arizona Stadium",32.228857,-110.948779,arizonaStadium},
 {"AMARG boneyard",32.1600,-110.8400,boneyard},
 {"Kitt Peak",31.9600,-111.6000,kittPeak,130000},
};
#define LANDMARKS ((int)(sizeof(landmarks)/sizeof(landmarks[0])))

static void frame(const Landmark *l,double *e,double *n,float *stretch){
 const double m=6371000*3.14159265358979/180;
 *n=(l->lat-FRAME_LAT)*m;*e=(l->lon-FRAME_LON)*m*cos(FRAME_LAT*DEG);*stretch=(float)(cos(FRAME_LAT*DEG)/cos(l->lat*DEG));
}
static void build(int i,int fine){
 Landmark *l=&landmarks[i];frame(l,&anchorE,&anchorN,&anchorStretch);anchorLat=l->lat;anchorLon=l->lon;
 memset(primCount,0,sizeof(primCount));
 l->build(rawElevation((float)anchorE,(float)anchorN));
 const CfObjectInstance *p[3]={prims[0],prims[1],prims[2]};cfLandmarkUpload(i,p,primCount);
 l->built=1;l->fine=fine;
 cfLog("landmark %s: %d boxes, %d cylinders, %d spheres%s",l->name,primCount[0],primCount[1],primCount[2],fine?" (8 m ground)":"");
}
void thorLandmarksDraw(const CfObjectView *view,Vec eye){
 static CfLandmarkDraw draws[CF_LANDMARK_SLOTS];int n=0,built=0;
 for(int i=0;i<LANDMARKS&&i<CF_LANDMARK_SLOTS;i++){
  double e,no;float stretch;frame(&landmarks[i],&e,&no,&stretch);
  double dx=e-eye.x,dy=no-eye.y,d=sqrt(dx*dx+dy*dy);if(d>(landmarks[i].radius>0?landmarks[i].radius:DRAW_RADIUS)*cfQuality()->landmarkScale)continue;
  int near=d<REBUILD_RADIUS;
  if(!built&&(!landmarks[i].built||(near&&!landmarks[i].fine))){build(i,near);built=1;}
  if(!landmarks[i].built)continue;
  draws[n++]=(CfLandmarkDraw){i,{(float)dx,(float)dy,-eye.z},stretch};
 }
 cfLandmarksDraw(view,draws,n);
}
#else
typedef int thorLandmarksUnused; /* 3DS build: no landmark models */
#endif
