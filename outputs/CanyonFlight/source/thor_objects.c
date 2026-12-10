/* See include/thor_objects.h. */
#ifdef CF_ANDROID
#include "thor_objects.h"
#include "terrain.h"
#include "cf_quality.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SPAN 2048.f
/* Distances follow the quality level (cf_quality.h; High: trees all within 600 m of the
   tile, thinning to none at 2500 m, buildings to 7500 m, tiles loaded within 7000 m). */
#define BUILDING_LAST (cfQuality()->buildingLast)
#define TREE_FULL (cfQuality()->treeFull)
#define TREE_LAST (cfQuality()->treeLast)
#define LOAD_RADIUS (fmaxf(BUILDING_LAST,TREE_LAST)*.94f)   /* Chebyshev distance to the tile */
#define KEEP_RADIUS (LOAD_RADIUS+2000.f)

typedef struct {int x,y,used,trees,buildings,prisms;} Slot;
static Slot slots[CF_OBJECT_SLOTS];
static int gx0,gy0,gw,gh;static unsigned char *exists,*failed;static int enabled;static char root[160];

/* Las Vegas: tall buildings along the Strip (Las Vegas Blvd, Mandalay Bay to the STRAT) and
   on Fremont Street get the hotel night lighting (c0.a < 255; android/shim/objects.c). */
static const double vegasLine[][2]={{36.0880,-115.1760},{36.1000,-115.1728},{36.1165,-115.1722},{36.1265,-115.1665},
 {36.1360,-115.1610},{36.1450,-115.1552},{999,0},{36.1712,-115.1468},{36.1675,-115.1380}};
static int vegasHotel(float e,float n,float h){
 const double m=6371000*3.14159265358979/180,k=cos(34.848598480225*3.14159265358979/180);
 int count=(int)(sizeof(vegasLine)/sizeof(vegasLine[0])),fremont=0;
 for(int i=0;i+1<count;i++){
  if(vegasLine[i+1][0]>900){fremont=1;i++;continue;}
  double an=(vegasLine[i][0]-34.848598480225)*m,ae=(vegasLine[i][1]+111.78800201416)*m*k;
  double bn=(vegasLine[i+1][0]-34.848598480225)*m,be=(vegasLine[i+1][1]+111.78800201416)*m*k;
  double dx=be-ae,dy=bn-an,t=((e-ae)*dx+(n-an)*dy)/(dx*dx+dy*dy);t=t<0?0:t>1?1:t;
  double d=hypot(e-(ae+t*dx),n-(an+t*dy));
  if(fremont?(d<130&&h>=8):(d<420&&h>=22))return 1;
 }
 return 0;
}
static int cell(int x,int y){return x>=gx0&&y>=gy0&&x<gx0+gw&&y<gy0+gh?(y-gy0)*gw+(x-gx0):-1;}
int thorObjectsInit(const char *path){
 snprintf(root,sizeof(root),"%s",path);
 char p[200];snprintf(p,sizeof(p),"%s/o_index.bin",root);
 FILE *f=fopen(p,"rb");if(!f)return 0;
 unsigned char head[12];uint32_t n=0;int32_t *keys=NULL;int ok=0;
 if(fread(head,1,12,f)==12&&!memcmp(head,"CFOIDX01",8)){memcpy(&n,head+8,4);keys=n&&n<100000?malloc(n*8):NULL;ok=keys&&fread(keys,8,n,f)==n;}
 fclose(f);if(!ok){free(keys);return 0;}
 int x0=keys[0],x1=keys[0],y0=keys[1],y1=keys[1];
 for(uint32_t k=0;k<n;k++){int x=keys[2*k],y=keys[2*k+1];if(x<x0)x0=x;if(x>x1)x1=x;if(y<y0)y0=y;if(y>y1)y1=y;}
 gx0=x0;gy0=y0;gw=x1-x0+1;gh=y1-y0+1;exists=calloc((size_t)gw*gh,1);failed=calloc((size_t)gw*gh,1);
 if(!exists||!failed){free(keys);return 0;}
 for(uint32_t k=0;k<n;k++)exists[cell(keys[2*k],keys[2*k+1])]=1;
 free(keys);enabled=1;return 1;
}
static float tileDistance(int x,int y,Vec p){
 float w=x*SPAN,s=y*SPAN,dx=fmaxf(fmaxf(w-p.x,p.x-(w+SPAN)),0),dy=fmaxf(fmaxf(s-p.y,p.y-(s+SPAN)),0);return fmaxf(dx,dy);
}
/* Resorts modelled in thor_landmarks.c (stripResorts): their OSM boxes (centroid, 60 m and taller) are dropped. */
static const double vegasModelled[][2]={{36.09183,-115.17482},{36.10469,-115.17622},{36.11243,-115.17216},{36.11222,-115.17110},
 {36.11249,-115.17051},{36.11312,-115.17646},{36.12124,-115.16210},{36.12151,-115.16900},{36.12399,-115.16784},
 {36.12658,-115.16555},{36.12944,-115.16471},{36.13794,-115.15946}};
static int vegasDropped(float e,float n,float h){
 if(h<60)return 0;
 const double m=6371000*3.14159265358979/180,k=cos(34.848598480225*3.14159265358979/180);
 for(int i=0;i<(int)(sizeof(vegasModelled)/sizeof(vegasModelled[0]));i++){
  double dn=(vegasModelled[i][0]-34.848598480225)*m-n,de=(vegasModelled[i][1]+111.78800201416)*m*k-e;
  if(de*de+dn*dn<70.0*70.0)return 1;}
 return 0;
}
static int findSlot(int x,int y){for(int i=0;i<CF_OBJECT_SLOTS;i++)if(slots[i].used&&slots[i].x==x&&slots[i].y==y)return i;return -1;}
static float hashYaw(int i){unsigned h=(unsigned)i*2654435761u;return (h>>8)*(6.2831853f/16777216.f);}
/* Real-outline buildings (CFOBJ002, tools/build_thor_objects.py prism_bytes): walls as quads with
   the distance along the wall for the window grid, roofs from the stored triangles. */
typedef struct {CfPrismVertex *v;unsigned *i;int nv,ni,cv,ci;} PrismMesh;
static int grow(PrismMesh *m,int nv,int ni){
 if(m->nv+nv>m->cv){int c=m->cv?m->cv:4096;while(c<m->nv+nv)c*=2;void *p=realloc(m->v,c*sizeof(CfPrismVertex));if(!p)return 0;m->v=p;m->cv=c;}
 if(m->ni+ni>m->ci){int c=m->ci?m->ci:8192;while(c<m->ni+ni)c*=2;void *p=realloc(m->i,c*sizeof(unsigned));if(!p)return 0;m->i=p;m->ci=c;}
 return 1;
}
static void prismVertex(PrismMesh *m,float e,float n,float z,float nx,float ny,float nz,float part,float along,float h,float top,float seed,const unsigned char *c0,const unsigned char *c1){
 CfPrismVertex *v=&m->v[m->nv++];v->p[0]=e;v->p[1]=n;v->p[2]=z;v->n[0]=nx;v->n[1]=ny;v->n[2]=nz;v->part=part;
 v->i0[0]=along;v->i0[1]=h;v->i0[2]=top;v->i0[3]=seed;memcpy(v->c0,c0,4);memcpy(v->c1,c1,4);
}
static int loadPrisms(PrismMesh *m,const unsigned char *q,const unsigned char *end,int x,int y){
 if(end-q<4)return 0;uint32_t count;memcpy(&count,q,4);q+=4;int built=0;
 for(uint32_t b=0;b<count;b++){
  if(end-q<20)return built;float h[3];memcpy(h,q,12);unsigned char c0[4]={q[12],q[13],q[14],255},c1[4]={q[15],q[16],q[17],255};int parts=q[18];q+=20;
  float z=(h[2]<-5000?rawElevation(x*SPAN+h[0],y*SPAN+h[1]):h[2])-1.2f,maxTop=0,seed=fmodf(fabsf(h[0]*12.9898f+h[1]*78.233f),1.f);
  const unsigned char *start=q;
  for(int pass=0;pass<2;pass++){q=start; /* pass 0: tallest tier (night flag, drop test); pass 1: geometry */
   int drop=pass&&vegasDropped(x*SPAN+h[0],y*SPAN+h[1],maxTop);
   if(pass&&vegasHotel(x*SPAN+h[0],y*SPAN+h[1],maxTop))c0[3]=204;
   for(int p=0;p<parts;p++){
    if(end-q<6)return built;uint16_t hd[3];memcpy(hd,q,6);q+=6;int rings=hd[1],tris=hd[2];float top=hd[0]/10.f+1.2f;
    if(end-q<rings*2)return built;uint16_t len[64];int total=0;
    for(int r=0;r<rings;r++){uint16_t l;memcpy(&l,q+r*2,2);if(r<64)len[r]=l;total+=l;}q+=rings*2;
    if(rings>64||end-q<total*4+tris*6)return built;
    const unsigned char *vx=q,*tx=q+total*4;q+=total*4+tris*6;
    if(!pass){if(top>maxTop)maxTop=top;continue;}
    if(drop||!grow(m,total*4+total,total*6+tris*3))continue;
    float zt=z+top;int base=0;
    for(int r=0;r<rings;r++){float along=0;
     for(int k=0;k<len[r];k++){int16_t a[2],c[2];memcpy(a,vx+(base+k)*4,4);memcpy(c,vx+(base+(k+1)%len[r])*4,4);
      float ax=a[0]/10.f,ay=a[1]/10.f,bx=c[0]/10.f,by=c[1]/10.f,dx=bx-ax,dy=by-ay,l=sqrtf(dx*dx+dy*dy);if(l<.05f)continue;
      float nx=dy/l,ny=-dx/l;unsigned v0=(unsigned)m->nv;
      prismVertex(m,ax,ay,z,nx,ny,0,0,along,-1.2f,top,seed,c0,c1);prismVertex(m,bx,by,z,nx,ny,0,0,along+l,-1.2f,top,seed,c0,c1);
      prismVertex(m,bx,by,zt,nx,ny,0,0,along+l,top,top,seed,c0,c1);prismVertex(m,ax,ay,zt,nx,ny,0,0,along,top,top,seed,c0,c1);
      unsigned *ix=&m->i[m->ni];ix[0]=v0;ix[1]=v0+1;ix[2]=v0+2;ix[3]=v0;ix[4]=v0+2;ix[5]=v0+3;m->ni+=6;along+=l;}
     base+=len[r];}
    unsigned r0=(unsigned)m->nv;
    for(int k=0;k<total;k++){int16_t a[2];memcpy(a,vx+k*4,4);prismVertex(m,a[0]/10.f,a[1]/10.f,zt,0,0,1,1,0,top,top,seed,c0,c1);}
    for(int t=0;t<tris*3;t++){uint16_t ix;memcpy(&ix,tx+t*2,2);m->i[m->ni++]=r0+(ix<total?ix:0);}
   }
  }
  built++;
 }
 return built;
}
static int load(int slot,int x,int y){
 char p[200];snprintf(p,sizeof(p),"%s/o_%d_%d.bin",root,x,y);
 FILE *f=fopen(p,"rb");if(!f)return 0;
 fseek(f,0,SEEK_END);long size=ftell(f);fseek(f,0,SEEK_SET);
 unsigned char *file=size>=24&&size<64000000?malloc(size):NULL;int got=file&&fread(file,1,size,f)==(size_t)size;fclose(f);
 if(!got||(memcmp(file,"CFOBJ001",8)&&memcmp(file,"CFOBJ002",8))){free(file);return 0;}
 int v2=!memcmp(file,"CFOBJ002",8);
 int32_t k[2];uint32_t n[2];memcpy(k,file+8,8);memcpy(n,file+16,8);
 if(k[0]!=x||k[1]!=y||n[0]>200000||n[1]>200000||24+(long)n[0]*20+(long)n[1]*28>size){free(file);return 0;}
 unsigned char *raw=file+24;CfObjectInstance *t=malloc(sizeof(CfObjectInstance)*(n[0]+1)),*b=malloc(sizeof(CfObjectInstance)*(n[1]+1));
 int ok=t&&b;
 if(ok){
  const unsigned char *q=raw;
  for(uint32_t i=0;i<n[0];i++,q+=20){float e[3];uint16_t rh[2];memcpy(e,q,12);memcpy(rh,q+16,4);
   CfObjectInstance *o=&t[i];o->i0[0]=e[0];o->i0[1]=e[1];o->i0[2]=e[2]-.4f;o->i0[3]=hashYaw((int)i+x*7919+y*104729);
   float r=rh[0]/100.f,h=rh[1]/100.f;o->i1[0]=r;o->i1[1]=r*(.85f+.3f*((i*37)%10)/10.f);o->i1[2]=h;o->i1[3]=q[15];
   o->c0[0]=q[12];o->c0[1]=q[13];o->c0[2]=q[14];o->c0[3]=255;{static const unsigned char trunk[4][3]={{92,74,56},{78,60,46},{128,112,92},{92,74,56}};const unsigned char *tc=trunk[q[15]&3]; /* broadleaf, conifer, palm, shrub */
   o->c1[0]=tc[0];o->c1[1]=tc[1];o->c1[2]=tc[2];o->c1[3]=255;}}
  uint32_t nb=0;
  for(uint32_t i=0;i<n[1];i++,q+=28){float e[4];uint16_t d[3];memcpy(e,q,16);memcpy(d,q+16,6);
   if(vegasDropped(x*SPAN+e[0],y*SPAN+e[1],d[2]/10.f))continue;
   CfObjectInstance *o=&b[nb++];o->i0[0]=e[0];o->i0[1]=e[1];o->i0[3]=e[3];
   /* city tiles (no 8 m ground there): z -10000 = on the terrain the game draws */
   o->i0[2]=(e[2]<-5000?rawElevation(x*SPAN+e[0],y*SPAN+e[1]):e[2])-1.2f;
   o->i1[0]=d[0]/10.f;o->i1[1]=d[1]/10.f;o->i1[2]=d[2]/10.f+1.2f;o->i1[3]=0;
   for(int c=0;c<3;c++){o->c0[c]=q[22+c];o->c1[c]=q[25+c];}o->c0[3]=o->c1[3]=255;
   if(vegasHotel(x*SPAN+e[0],y*SPAN+e[1],o->i1[2]))o->c0[3]=204;}
  cfObjectsUpload(slot,t,(int)n[0],b,(int)nb);
  PrismMesh m={0};if(v2)loadPrisms(&m,q,file+size,x,y);
  cfObjectsUploadPrisms(slot,m.v,m.nv,m.i,m.ni);free(m.v);free(m.i);
  slots[slot]=(Slot){x,y,1,(int)n[0],(int)nb,m.ni};
 }
 free(file);free(t);free(b);return ok;
}
void thorObjectsDraw(const CfObjectView *view,Vec eye,Vec forward){
 if(!enabled)return;
 /* Release far tiles, then load the nearest missing one (one per frame). */
 for(int i=0;i<CF_OBJECT_SLOTS;i++)if(slots[i].used&&tileDistance(slots[i].x,slots[i].y,eye)>KEEP_RADIUS){cfObjectsRelease(i);slots[i].used=0;}
 int r=(int)ceilf(LOAD_RADIUS/SPAN)+1,px=(int)floorf(eye.x/SPAN),py=(int)floorf(eye.y/SPAN),bx=0,by=0;float best=1e30f;
 for(int y=py-r;y<=py+r;y++)for(int x=px-r;x<=px+r;x++){int c=cell(x,y);
  if(c<0||!exists[c]||failed[c]||findSlot(x,y)>=0)continue;float d=tileDistance(x,y,eye);if(d<=LOAD_RADIUS&&d<best){best=d;bx=x;by=y;}}
 if(best<1e30f){int s=-1;for(int i=0;i<CF_OBJECT_SLOTS;i++)if(!slots[i].used){s=i;break;}
  if(s>=0&&!load(s,bx,by))failed[cell(bx,by)]=1;}
 static CfObjectDraw draws[CF_OBJECT_SLOTS];int n=0;
 for(int i=0;i<CF_OBJECT_SLOTS;i++){if(!slots[i].used)continue;
  float cx=(slots[i].x+.5f)*SPAN-eye.x,cy=(slots[i].y+.5f)*SPAN-eye.y,d=fmaxf(0,hypotf(cx,cy)-SPAN*.5f);
  int trees=d<TREE_FULL?slots[i].trees:d<TREE_LAST?(int)(slots[i].trees*(TREE_FULL/d)*(TREE_FULL/d)):0;
  int blds=d<BUILDING_LAST?slots[i].buildings:0,prisms=d<BUILDING_LAST?slots[i].prisms:0;
  if(!trees&&!blds&&!prisms)continue;
  /* Skip tiles behind the camera or well outside the view (tile half-diagonal 1450 m). */
  {float fl=hypotf(forward.x,forward.y);if(fl>.1f&&d>0){float along=(cx*forward.x+cy*forward.y)/fl,dist=hypotf(cx,cy),side=sqrtf(fmaxf(dist*dist-along*along,0));
   if(along<-1450||(along>0&&side-1450>along*1.3f))continue;}}
  draws[n++]=(CfObjectDraw){i,trees,blds,{slots[i].x*SPAN-eye.x,slots[i].y*SPAN-eye.y,-eye.z},prisms};}
 cfObjectsDraw(view,draws,n);
}
int thorObjectsResident(void){int n=0;for(int i=0;i<CF_OBJECT_SLOTS;i++)n+=slots[i].used;return n;}
#else
typedef int thorObjectsUnused; /* 3DS build: procedural scatter only (scenery.c) */
#endif
