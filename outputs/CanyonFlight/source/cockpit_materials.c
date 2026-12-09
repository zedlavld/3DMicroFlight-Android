/* Thor (Android): cockpit surface textures, generated at start-up (original procedural
   patterns, no photographs or third-party assets). One 512 px repeating texture per
   material (include/cockpit.h COCKPIT_MAT_*), near-white so the cockpit colours keep their
   tone; the detail is in the light and dark variation. Mipmapped, RGB565, 3DS tile order
   like every other texture the shim uploads. */
#ifdef CF_ANDROID
#include <3ds.h>
#include <citro3d.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "cockpit.h"
#include "cockpit_materials.h"

#define SIZE 512
static C3D_Tex textures[COCKPIT_MAT_COUNT];static int ready;

static unsigned hash2(int x,int y,unsigned seed){unsigned h=(unsigned)x*374761393u+(unsigned)y*668265263u+seed*2246822519u;h=(h^(h>>13))*1274126177u;return h^(h>>16);}
static float rnd(int x,int y,unsigned seed){return (hash2(x,y,seed)&0xffffff)/16777216.f;}
/* Tileable value noise with period p cells over the texture. */
static float vnoise(float x,float y,int p,unsigned seed){
 float fx=x*p/SIZE,fy=y*p/SIZE;int ix=(int)floorf(fx),iy=(int)floorf(fy);float tx=fx-ix,ty=fy-iy;
 tx=tx*tx*(3-2*tx);ty=ty*ty*(3-2*ty);
 int x0=((ix%p)+p)%p,y0=((iy%p)+p)%p,x1=(x0+1)%p,y1=(y0+1)%p;
 float a=rnd(x0,y0,seed),b=rnd(x1,y0,seed),c=rnd(x0,y1,seed),d=rnd(x1,y1,seed);
 return (a+(b-a)*tx)+((c+(d-c)*tx)-(a+(b-a)*tx))*ty;
}
static float fbm(float x,float y,int p,int octaves,unsigned seed){float s=0,w=.5f,t=0;for(int o=0;o<octaves;o++){s+=w*vnoise(x,y,p<<o,seed+o*17);t+=w;w*=.5f;}return s/t;}
/* Tileable cellular noise: distance to the nearest of one jittered point per cell. */
static float cells(float x,float y,int p,unsigned seed){
 float fx=x*p/SIZE,fy=y*p/SIZE;int ix=(int)floorf(fx),iy=(int)floorf(fy);float best=9;
 for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){int cx=ix+i,cy=iy+j,wx=((cx%p)+p)%p,wy=((cy%p)+p)%p;
  float px=cx+rnd(wx,wy,seed),py=cy+rnd(wx,wy,seed+7),d=(px-fx)*(px-fx)+(py-fy)*(py-fy);if(d<best)best=d;}
 return sqrtf(best);
}
/* Grey level (0..1.1) of one material at a texel. */
static float texel(int m,int x,int y){
 switch(m){
  case COCKPIT_MAT_LEATHER:{ /* pebbled grain, soft creases, a stitched seam every 128 px */
   float g=cells(x,y,96,11),pebble=.94f+.08f*fminf(g*1.6f,1),crease=.97f+.05f*fbm(x,y,6,3,12);
   int sx=x%128,sy=y%128;float seam=1;
   if(abs(sx-64)<=1||abs(sy-64)<=1)seam=.80f;                       /* the seam groove */
   else if((abs(sx-60)<=1||abs(sx-68)<=1)&&(sy/6)%2==0)seam=1.10f;   /* stitches beside it */
   else if((abs(sy-60)<=1||abs(sy-68)<=1)&&(sx/6)%2==0)seam=1.10f;
   return pebble*crease*seam;}
  case COCKPIT_MAT_PAINT: /* satin powder coat: faint orange peel and speckle */
   return .93f+.10f*fbm(x,y,16,3,21)+.07f*(rnd(x,y,22)-.5f)+.05f*(fbm(x,y,3,2,23)-.5f);
  case COCKPIT_MAT_CRINKLE:{ /* anti-glare crinkle finish: embossed fine bumps */
   float h0=fbm(x,y,64,3,31),hx=fbm(x+1,y,64,3,31),hy=fbm(x,y+1,64,3,31);
   return .90f+4.5f*((h0-hx)+(h0-hy))+.06f*h0;}
  case COCKPIT_MAT_FABRIC:{ /* woven headliner/trim cloth: over-under weave plus slubs */
   int tx=x/4,ty=y/4;float over=((tx+ty)&1)?1:0;float fx=(x%4)/3.f,fy=(y%4)/3.f;
   float thread=over?.90f+.14f*sinf(fx*3.14159f):.90f+.14f*sinf(fy*3.14159f);
   return thread*(.96f+.06f*fbm(x,y,8,2,41))+.03f*(rnd(x/2,y/2,42)-.5f);}
  case COCKPIT_MAT_GRIP:{ /* diamond knurl on the yoke and stick grips */
   float a=fmodf((x+y)/12.f,1),b=fmodf((x-y+SIZE)/12.f,1);
   float ridge=fminf(fabsf(a-.5f),fabsf(b-.5f));return .82f+.5f*ridge+.04f*(rnd(x,y,51)-.5f);}
  case COCKPIT_MAT_CARPET:{ /* loop-pile carpet: fibre noise and gentle mottling */
   float fibre=rnd(x,y,61)*.5f+rnd(x/2,y/2,62)*.5f;
   return .86f+.20f*fibre*fbm(x,y,4,3,63)+.06f*fbm(x,y,12,2,64);}
  case COCKPIT_MAT_PLASTIC: /* moulded trim: fine pebble texture */
   return .88f+.16f*fminf(cells(x,y,160,71)*1.4f,1)+.05f*fbm(x,y,8,2,72);
 }
 return 1;
}
static unsigned morton(int x,int y){unsigned m=0;for(int b=0;b<3;b++)m|=((x>>b)&1)<<(2*b)|((y>>b)&1)<<(2*b+1);return m;}
static void store(u16 *level,int w,int x,int y,float r,float g,float b){
 int R=(int)(fminf(fmaxf(r,0),1)*31+.5f),G=(int)(fminf(fmaxf(g,0),1)*63+.5f),B=(int)(fminf(fmaxf(b,0),1)*31+.5f);
 level[((y/8)*(w/8)+x/8)*64+morton(x%8,y%8)]=(u16)(R<<11|G<<5|B);
}
static int build(int m){
 C3D_Tex *t=&textures[m];if(!C3D_TexInitMipmap(t,SIZE,SIZE,GPU_RGB565))return 0;
 float *img=malloc(sizeof(float)*SIZE*SIZE);if(!img){C3D_TexDelete(t);return 0;}
 for(int y=0;y<SIZE;y++)for(int x=0;x<SIZE;x++)img[y*SIZE+x]=texel(m,x,y);
 /* Leather and fabric carry a slight warm tint in the texture so grey vertex colours read as material. */
 float tr=m==COCKPIT_MAT_LEATHER?1.0f:1,tb=m==COCKPIT_MAT_LEATHER?.96f:m==COCKPIT_MAT_CARPET?.98f:1;
 u16 *p=(u16*)t->data;int w=SIZE;
 for(int l=0;l<=t->maxLevel&&w>=8;l++){
  for(int y=0;y<w;y++)for(int x=0;x<w;x++){float v=img[y*w+x]*.93f;store(p,w,x,y,v*tr,v,v*tb);}
  p+=w*w;
  int n=w/2;for(int y=0;y<n;y++)for(int x=0;x<n;x++)img[y*n+x]=(img[2*y*w+2*x]+img[2*y*w+2*x+1]+img[(2*y+1)*w+2*x]+img[(2*y+1)*w+2*x+1])*.25f;
  w=n;
 }
 free(img);C3D_TexFlush(t);
 C3D_TexSetFilter(t,GPU_LINEAR,GPU_LINEAR);C3D_TexSetFilterMipmap(t,GPU_LINEAR);C3D_TexSetWrap(t,GPU_REPEAT,GPU_REPEAT);
 return 1;
}
int cockpitMaterialsInit(void){
 if(ready)return 1;
 for(int m=1;m<COCKPIT_MAT_COUNT;m++)if(!build(m)){cockpitMaterialsFree();return 0;}
 ready=1;return 1;
}
void cockpitMaterialsFree(void){for(int m=1;m<COCKPIT_MAT_COUNT;m++)if(textures[m].data){C3D_TexDelete(&textures[m]);memset(&textures[m],0,sizeof(textures[m]));}ready=0;}
C3D_Tex *cockpitMaterialTexture(int m){return ready&&m>0&&m<COCKPIT_MAT_COUNT?&textures[m]:NULL;}
/* Metres per texture repeat, per material. */
float cockpitMaterialRepeat(int m){
 static const float repeat[COCKPIT_MAT_COUNT]={1,.42f,.55f,.22f,.30f,.07f,.45f,.32f};
 return m>0&&m<COCKPIT_MAT_COUNT?repeat[m]:1;
}
#else
typedef int cockpitMaterialsUnused;
#endif
