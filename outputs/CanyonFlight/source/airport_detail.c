/* See include/airport_detail.h. */
#ifdef CF_ANDROID
#include "airport_detail.h"
#include <stdlib.h>
#include <string.h>
#include "thor_airports_bin.h"

static AirportDetail *details;static int detailCount,parsed;
static const unsigned char *cursor,*end;
static int take(void *dst,size_t n){if(cursor+n>end)return 0;memcpy(dst,cursor,n);cursor+=n;return 1;}
static float *takeFloats(int n){float *p=malloc(sizeof(float)*(n?n:1));if(p&&!take(p,sizeof(float)*n)){free(p);return NULL;}return p;}
static void parse(void){
 parsed=1;cursor=thor_airports_bin;end=thor_airports_bin+thor_airports_bin_size;
 char magic[8];uint32_t count;
 if(!take(magic,8)||memcmp(magic,"CFAPT001",8)||!take(&count,4)||count>256)return;
 details=calloc(count,sizeof(AirportDetail));if(!details)return;
 for(uint32_t a=0;a<count;a++){
  AirportDetail *d=&details[a];uint32_t n[4];
  if(!take(d->id,8)||!take(n,16))break;
  d->line=calloc(n[0]?n[0]:1,sizeof(TaxiLine));d->hold=calloc(n[1]?n[1]:1,sizeof(HoldShort));
  d->sock=calloc(2*(n[2]?n[2]:1),sizeof(float));d->building=calloc(n[3]?n[3]:1,sizeof(AirportBuilding));
  if(!d->line||!d->hold||!d->sock||!d->building)break;
  int ok=1;
  for(uint32_t i=0;i<n[0]&&ok;i++){uint16_t pts;float w;ok=take(&pts,2)&&take(&w,4);if(!ok)break;
   d->line[i].points=pts;d->line[i].width=w;d->line[i].pts=takeFloats(2*pts);ok=d->line[i].pts!=NULL;}
  for(uint32_t i=0;i<n[1]&&ok;i++)ok=take(&d->hold[i],sizeof(HoldShort));
  if(ok)ok=take(d->sock,8*n[2]);
  for(uint32_t i=0;i<n[3]&&ok;i++){AirportBuilding *b=&d->building[i];uint8_t kind;uint16_t pts,tris;
   ok=take(&b->height,4)&&take(&kind,1)&&take(&pts,2);if(!ok)break;
   b->kind=kind;b->points=pts;b->pts=takeFloats(2*pts);ok=b->pts&&take(&tris,2);if(!ok)break;
   b->triangles=tris;b->tris=malloc(6*(tris?tris:1));ok=b->tris&&take(b->tris,6*tris);}
  if(!ok)break;
  d->lines=n[0];d->holds=n[1];d->socks=n[2];d->buildings=n[3];detailCount=a+1;
 }
}
const AirportDetail *airportDetailFor(const char *id){
 if(!parsed)parse();
 for(int i=0;i<detailCount;i++)if(!strncmp(details[i].id,id,8))return &details[i];
 return NULL;
}
int airportDetailCount(void){if(!parsed)parse();return detailCount;}
const AirportDetail *airportDetailAt(int i){if(!parsed)parse();return i>=0&&i<detailCount?&details[i]:NULL;}
#else
typedef int airportDetailUnused; /* 3DS build: generic airport layout only */
#endif
