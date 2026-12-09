/* 8 m elevation for the Thor build. See include/terrain_fine.h. */
#ifdef CF_ANDROID
#include "terrain_fine.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {SLOT_EMPTY,SLOT_PENDING,SLOT_PUBLISHED};
typedef struct {int x,y,state;float scale;int16_t *data;} Slot;
static Slot slots[FINE_SLOTS];
/* Key grid covering the index: exists bit and published slot + 1 per tile. */
static int gx0,gy0,gw,gh;static unsigned char *exists,*failed;static unsigned char *table;
static int enabled;static unsigned generation;static char rootPath[160];
static unsigned char *fileBuffer;

static int cell(int x,int y){return x>=gx0&&y>=gy0&&x<gx0+gw&&y<gy0+gh?(y-gy0)*gw+(x-gx0):-1;}
static int hasTile(int x,int y){int c=cell(x,y);return c>=0&&exists[c];}

static unsigned crcTable[256];static int crcReady;
static unsigned crc32(const unsigned char *d,unsigned n){
 if(!crcReady){for(unsigned k=0;k<256;k++){unsigned c=k;for(int b=0;b<8;b++)c=c&1?0xedb88320u^(c>>1):c>>1;crcTable[k]=c;}crcReady=1;}
 unsigned c=0xffffffffu;for(unsigned i=0;i<n;i++)c=crcTable[(c^d[i])&255]^(c>>8);return c^0xffffffffu;
}
static int readTile(Slot *s,int x,int y){
 char path[200];snprintf(path,sizeof(path),"%s/h_%d_%d.bin",rootPath,x,y);
 FILE *f=fopen(path,"rb");if(!f)return 0;
 size_t n=fread(fileBuffer,1,FINE_HEADER+FINE_PAYLOAD,f);int extra=fgetc(f);fclose(f);
 if(n!=FINE_HEADER+FINE_PAYLOAD||extra!=EOF||memcmp(fileBuffer,"CFELEV08",8))return 0;
 int32_t h[6];memcpy(h,fileBuffer+8,24);
 if(h[0]!=x||h[1]!=y||h[2]!=FINE_SAMPLES||h[3]!=8000||h[4]<=0||crc32(fileBuffer+FINE_HEADER,FINE_PAYLOAD)!=(unsigned)h[5])return 0;
 memcpy(s->data,fileBuffer+FINE_HEADER,FINE_PAYLOAD);s->scale=1.f/h[4];s->x=x;s->y=y;
 return 1;
}

int initTerrainFine(const char *root){
 freeTerrainFine();
 snprintf(rootPath,sizeof(rootPath),"%s",root);
 char path[200];snprintf(path,sizeof(path),"%s/h_index.bin",rootPath);
 FILE *f=fopen(path,"rb");if(!f)return 0;
 unsigned char head[12];uint32_t count=0;int32_t *keys=NULL;int ok=0;
 if(fread(head,1,12,f)==12&&!memcmp(head,"CFEIDX01",8)){
  memcpy(&count,head+8,4);
  keys=count&&count<1000000?malloc(count*8):NULL;
  ok=keys&&fread(keys,8,count,f)==count;
 }
 fclose(f);
 if(!ok){free(keys);return 0;}
 int x0=keys[0],x1=keys[0],y0=keys[1],y1=keys[1];
 for(uint32_t k=0;k<count;k++){int x=keys[2*k],y=keys[2*k+1];if(x<x0)x0=x;if(x>x1)x1=x;if(y<y0)y0=y;if(y>y1)y1=y;}
 gx0=x0;gy0=y0;gw=x1-x0+1;gh=y1-y0+1;
 exists=calloc((size_t)gw*gh,1);failed=calloc((size_t)gw*gh,1);table=calloc((size_t)gw*gh,1);
 fileBuffer=malloc(FINE_HEADER+FINE_PAYLOAD);
 if(!exists||!failed||!table||!fileBuffer){free(keys);freeTerrainFine();return 0;}
 for(uint32_t k=0;k<count;k++)exists[cell(keys[2*k],keys[2*k+1])]=1;
 free(keys);
 for(int s=0;s<FINE_SLOTS;s++){slots[s].data=malloc(FINE_PAYLOAD);slots[s].state=SLOT_EMPTY;if(!slots[s].data){freeTerrainFine();return 0;}}
 enabled=1;generation++;
 return 1;
}
void freeTerrainFine(void){
 for(int s=0;s<FINE_SLOTS;s++){free(slots[s].data);slots[s].data=NULL;slots[s].state=SLOT_EMPTY;}
 free(exists);free(failed);free(table);free(fileBuffer);exists=failed=table=fileBuffer=NULL;
 if(enabled)generation++;enabled=0;
}

/* Distance from (e,n) to the nearest place without 8 m data, looking at the
   eight neighbours of tile (x,y); capped at FINE_FEATHER. */
static float coverageMargin(int x,int y,float e,float n){
 float lx=e-x*FINE_SPAN,ly=n-y*FINE_SPAN,best=FINE_FEATHER;
 for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){
  if((!dx&&!dy)||hasTile(x+dx,y+dy))continue;
  float ex=dx<0?lx:dx>0?FINE_SPAN-lx:0,ey=dy<0?ly:dy>0?FINE_SPAN-ly:0;
  float d=dx&&dy?hypotf(ex,ey):dx?ex:ey;
  if(d<best)best=d;
 }
 return best;
}
int fineElevation(float e,float n,float *height,float *weight){
 if(!enabled||!(e==e)||!(n==n))return 0;
 float fx=e*(1/FINE_SPAN),fy=n*(1/FINE_SPAN);int x=(int)floorf(fx),y=(int)floorf(fy);
 int c=cell(x,y);if(c<0||!table[c])return 0;
 const Slot *s=&slots[table[c]-1];
 float px=(e-x*FINE_SPAN)*(1/FINE_SPACING),py=(n-y*FINE_SPAN)*(1/FINE_SPACING);
 int cx=(int)px,cy=(int)py;if(cx>FINE_SAMPLES-2)cx=FINE_SAMPLES-2;if(cy>FINE_SAMPLES-2)cy=FINE_SAMPLES-2;if(cx<0)cx=0;if(cy<0)cy=0;
 float ax=px-cx,ay=py-cy;const int16_t *p=s->data+cy*FINE_SAMPLES+cx;
 *height=(((1-ax)*p[0]+ax*p[1])*(1-ay)+((1-ax)*p[FINE_SAMPLES]+ax*p[FINE_SAMPLES+1])*ay)*s->scale;
 float t=coverageMargin(x,y,e,n)/FINE_FEATHER;*weight=t*t*(3-2*t);
 return *weight>0;
}

static float tileDistance(int x,int y,Vec p){
 float w=x*FINE_SPAN,s=y*FINE_SPAN;
 float dx=fmaxf(fmaxf(w-p.x,p.x-(w+FINE_SPAN)),0),dy=fmaxf(fmaxf(s-p.y,p.y-(s+FINE_SPAN)),0);
 return fmaxf(dx,dy);
}
static int findSlot(int x,int y){for(int s=0;s<FINE_SLOTS;s++)if(slots[s].state!=SLOT_EMPTY&&slots[s].x==x&&slots[s].y==y)return s;return -1;}
static int freeSlot(void){for(int s=0;s<FINE_SLOTS;s++)if(slots[s].state==SLOT_EMPTY)return s;return -1;}
static int wanted(int x,int y){int c=cell(x,y);return c>=0&&exists[c]&&!failed[c]&&!table[c]&&findSlot(x,y)<0;}
static void load(int x,int y){
 int s=freeSlot();if(s<0)return;
 if(readTile(&slots[s],x,y))slots[s].state=SLOT_PENDING;else failed[cell(x,y)]=1;
}

int terrainFinePublish(Vec pos){
 if(!enabled)return 0;
 int changed=0;
 for(int s=0;s<FINE_SLOTS;s++){
  Slot *t=&slots[s];
  if(t->state==SLOT_PENDING){table[cell(t->x,t->y)]=(unsigned char)(s+1);t->state=SLOT_PUBLISHED;changed=1;}
  else if(t->state==SLOT_PUBLISHED&&tileDistance(t->x,t->y,pos)>FINE_KEEP_RADIUS){table[cell(t->x,t->y)]=0;t->state=SLOT_EMPTY;changed=1;}
 }
 if(changed)generation++;
 return changed;
}
int terrainFineUpdate(Vec pos){
 if(!enabled||!isfinite(pos.x)||!isfinite(pos.y))return 0;
 int changed=0;
 /* Tiles under and right around the aircraft are read now (new flights,
    teleports, saves), so the ground never switches under the wheels later. */
 int x0=(int)floorf((pos.x-FINE_BLOCK_RADIUS)/FINE_SPAN),x1=(int)floorf((pos.x+FINE_BLOCK_RADIUS)/FINE_SPAN);
 int y0=(int)floorf((pos.y-FINE_BLOCK_RADIUS)/FINE_SPAN),y1=(int)floorf((pos.y+FINE_BLOCK_RADIUS)/FINE_SPAN);
 int missing=0;
 for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++)if(wanted(x,y))missing=1;
 if(missing){
  terrainFinePublish(pos);
  for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++)if(wanted(x,y))load(x,y);
  changed=terrainFinePublish(pos);
 }
 /* Background: the nearest missing tile within the request radius, one per frame. */
 int r=(int)ceilf(FINE_NEED_RADIUS/FINE_SPAN)+1,px=(int)floorf(pos.x/FINE_SPAN),py=(int)floorf(pos.y/FINE_SPAN);
 int bx=0,by=0;float best=1e30f;
 for(int y=py-r;y<=py+r;y++)for(int x=px-r;x<=px+r;x++){
  if(!wanted(x,y))continue;
  float d=tileDistance(x,y,pos);if(d<=FINE_NEED_RADIUS&&d<best){best=d;bx=x;by=y;}
 }
 /* 180 slots hold the ~144 tiles within the request radius; distant ones are
    released by the next rebuild's publish, never in the middle of a build. */
 if(best<1e30f)load(bx,by);
 return changed;
}
int terrainFinePending(void){
 if(!enabled)return 0;
 for(int s=0;s<FINE_SLOTS;s++)if(slots[s].state==SLOT_PENDING)return 1;
 return 0;
}
unsigned terrainFineGeneration(void){return generation;}
int terrainFineResident(void){int n=0;for(int s=0;s<FINE_SLOTS;s++)n+=slots[s].state==SLOT_PUBLISHED;return n;}
#else
typedef int terrainFineUnused; /* 3DS build: the 100 m stream only */
#endif
