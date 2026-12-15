/* Graphics quality levels; see cf_quality.h. */
#include "cf_quality.h"
#include "platform.h"
#include <ctype.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

/* High = the Thor look (1920x1080, 4x MSAA, 16x AF, full photo tiles, objects
   to 7.5 km). Measured costs and screenshots: android-quality.md (notes). */
static const CfQualitySettings table[CF_QUALITY_LEVELS]={
 /* Very low: half-size view without MSAA, no trees, buildings to 500 m, fewer landmarks and lights.
    Last three: cockpit glass pixel scale, MSAA, redraws per second (Low/Very low: the glass
    PFD/MFD cost 52 ms of CPU per frame on a Mali-G57 tablet when redrawn every frame). */
 {"Very low",.50f,1,2.f,1,0,1,  500,.35f,.4f,.75f,1,10},
 {"Low",   .60f,2, 4.f,1,250,900, 3000,.5f,.6f,1.f,1,15},
 {"Medium",.80f,4, 8.f,0,400,1600,5000,.75f,.8f,1.5f,4,0},
 {"High",  1.f, 4,16.f,0,600,2500,7500,1.f,1.f,2.f,4,0},
};
static CfQualitySettings active;static int level=-1,pinned,userSet,benchmarked;
static char rendererName[128];
static char notice[80];static double noticeUntil;
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static void say(const char *text){snprintf(notice,sizeof(notice),"%s",text);noticeUntil=now()+5;cfLog("quality: %s",text);}
const char *cfQualityName(int l){return l>=0&&l<CF_QUALITY_LEVELS?table[l].name:"?";}
const CfQualitySettings *cfQuality(void){if(level<0){level=CF_QUALITY_HIGH;active=table[level];}return &active;}
int cfQualityLevel(void){cfQuality();return level;}
int cfQualityPinned(void){return pinned;}
const char *cfQualityNotice(void){return notice[0]&&now()<noticeUntil?notice:NULL;}

/* First guess from GL_RENDERER; the benchmark corrects it in flight. */
static int guess(const char *r){
 if(!r||!*r)return CF_QUALITY_MEDIUM;
 const char *a=strstr(r,"Adreno");
 if(a){while(*a&&!isdigit((unsigned char)*a))a++;int n=atoi(a);
  if(n>=830)return CF_QUALITY_HIGH;if(n>=800)return CF_QUALITY_MEDIUM;   /* 8 Elite / 7-series 8xx */
  if(n>=730)return CF_QUALITY_HIGH;if(n>=700)return CF_QUALITY_MEDIUM;   /* 8 Gen 1+ / 7-series 7xx */
  if(n>=640)return CF_QUALITY_MEDIUM;return CF_QUALITY_LOW;}            /* 855..888 / older and 6-series */
 if(strstr(r,"Immortalis"))return CF_QUALITY_HIGH;                        /* Dimensity 9200+ */
 const char *m=strstr(r,"Mali-G");
 if(m){int n=atoi(m+6);if(n>=710||n==78||n==77)return CF_QUALITY_MEDIUM;
  return n==31||n==51||n==52||n==57?CF_QUALITY_VERY_LOW:CF_QUALITY_LOW;} /* G57 MC1: ECOPAD A30Pro, 10 FPS at Low */
 if(strstr(r,"Xclipse"))return CF_QUALITY_MEDIUM;
 if(strstr(r,"PowerVR")||strstr(r,"SwiftShader")||strstr(r,"llvmpipe")||strstr(r,"Emulator")||strstr(r,"Mali"))return CF_QUALITY_LOW;
 return CF_QUALITY_MEDIUM;
}
static void apply(int l){level=l<0?0:l>=CF_QUALITY_LEVELS?CF_QUALITY_LEVELS-1:l;active=table[level];}
static void save(void){
 char p[600];snprintf(p,sizeof(p),"%s/quality.txt",cfDataPath);FILE *f=fopen(p,"w");if(!f)return;
 fprintf(f,"3DMicroFlight quality 2 %d %d %d\n%s\n",level,benchmarked,userSet,rendererName);fclose(f);
}
/* Measurement override: files/quality_override.txt ("level 1", "scale 0.7", "msaa 2", ...). */
static int loadOverride(void){
 char p[600];snprintf(p,sizeof(p),"%s/quality_override.txt",cfDataPath);FILE *f=fopen(p,"r");if(!f)return 0;
 char line[128];
 while(fgets(line,sizeof(line),f)){char key[32];float a=0,b=0;int n=sscanf(line,"%31s %f %f",key,&a,&b);if(n<2)continue;
  if(!strcasecmp(key,"level"))apply((int)a);
  else if(!strcasecmp(key,"scale"))active.renderScale=a<.25f?.25f:a>1?1:a;
  else if(!strcasecmp(key,"msaa"))active.msaa=(int)a;
  else if(!strcasecmp(key,"aniso"))active.anisotropy=a;
  else if(!strcasecmp(key,"photo"))active.photoBaseLevel=(int)a;
  else if(!strcasecmp(key,"trees")){active.treeFull=a;active.treeLast=n>2?b:a*4;}
  else if(!strcasecmp(key,"buildings"))active.buildingLast=a;
  else if(!strcasecmp(key,"landmarks"))active.landmarkScale=a;
  else if(!strcasecmp(key,"lights"))active.lightScale=a;}
 fclose(f);return 1;
}
void cfQualityInit(const char *renderer){
 snprintf(rendererName,sizeof(rendererName),"%s",renderer?renderer:"");
 int saved=-1;
 {char p[600];snprintf(p,sizeof(p),"%s/quality.txt",cfDataPath);FILE *f=fopen(p,"r");
  if(f){char line[160],name[160]="";int l,b,u;
   int fmt=0;
   if(fgets(line,sizeof(line),f)&&sscanf(line,"3DMicroFlight quality %d %d %d %d",&fmt,&l,&b,&u)==4&&(fmt==1||fmt==2)&&fgets(name,sizeof(name),f)){
    if(fmt==1)l++; /* written before Very low was added below Low */
    name[strcspn(name,"\r\n")]=0;
    if(!strcmp(name,rendererName)&&l>=0&&l<CF_QUALITY_LEVELS){saved=l;benchmarked=b;userSet=u;}} /* another GPU: start over */
   fclose(f);}}
 apply(saved>=0?saved:guess(rendererName));
 pinned=loadOverride();
 cfLog("quality: %s (%s%s), GPU \"%s\"",active.name,pinned?"override":saved>=0?"saved":"guess from the GPU",benchmarked||pinned?"":", benchmark in the first flight",rendererName);
}
void cfQualitySet(int l){apply(l);userSet=1;benchmarked=1;save();}

/* ------------------------------------------------------------------ automatic changes */
/* Thermal status through dlsym (AThermal is API 30; avoids a hard link). */
typedef struct AThermalManager AThermalManager;
static int thermalStatus(void){
 static int tried;static AThermalManager *mgr;static int (*getStatus)(AThermalManager*);
 if(!tried){tried=1;void *lib=dlopen("libandroid.so",RTLD_NOW);
  if(lib){AThermalManager *(*acquire)(void)=(AThermalManager*(*)(void))dlsym(lib,"AThermal_acquireManager");
   getStatus=(int(*)(AThermalManager*))dlsym(lib,"AThermal_getCurrentThermalStatus");if(acquire&&getStatus)mgr=acquire();}}
 return mgr&&getStatus?getStatus(mgr):-1;
}
#define BENCH_WARMUP 3.f   /* s of flight before measuring (streaming settles) */
#define BENCH_TIME 10.f
#define SLOW_FRAME_MS 22.f /* under ~45 FPS */
static float benchClock,benchFrame,benchGpu;static int benchFrames,benchRounds,benchWentDown;
static float secondClock,secondFrame,secondScenery;static int secondFrames,slowSeconds;static double coolUntil,thermalCheck;
static void change(int to,const char *why,int persist){
 apply(to);char t[80];snprintf(t,sizeof(t),"Graphics: %s (%s)",active.name,why);say(t);
 if(persist)save();coolUntil=now()+30;slowSeconds=0;
}
/* CPU time the last frame spent streaming and building scenery parts. A graphics level does not
   change it (KLAS at night: 27 ms builds, 17-34 ms frames on High and Low alike), so the
   low-frame-rate step-down judges frames without it. */
static float sceneryMs;
void cfQualityScenery(float ms){sceneryMs=ms>0?ms:0;}
void cfQualityFrame(float frameMs,float gpuMs,int flying){
 float scenery=sceneryMs;sceneryMs=0;
 if(pinned||level<0||!flying||frameMs<=0||frameMs>250)return;
 double t=now();
 if(!benchmarked&&!userSet){
  /* Closed-loop benchmark: 10 s per level; GPU time (or frame time) picks the next. */
  benchClock+=frameMs/1000;if(benchClock<BENCH_WARMUP)return;
  benchFrame+=frameMs;benchGpu+=gpuMs;benchFrames++;
  if(benchClock<BENCH_WARMUP+BENCH_TIME)return;
  float f=benchFrame/benchFrames,g=benchGpu/benchFrames,cost=g>0?g:f;
  cfLog("quality: benchmark %s: frame %.1f ms, GPU %.1f ms (round %d)",active.name,f,g,benchRounds+1);
  benchClock=benchFrame=benchGpu=0;benchFrames=0;benchRounds++;
  int next=level;
  /* Frame time decides going down: Adreno's timer queries read low on binned frames (Thor High:
     4-8 ms GPU against 18-21 ms frames). Under 50 FPS steps down; 58+ FPS with GPU room steps up. */
  if((f>20.f||g>13.5f)&&level>CF_QUALITY_VERY_LOW){next=level-1;benchWentDown=1;}
  else if(f<17.2f&&(g<=0||g<7.5f)&&level<CF_QUALITY_HIGH&&!benchWentDown)next=level+1;
  if(next!=level&&benchRounds<4){apply(next);return;}
  (void)cost;benchmarked=1;save();{char s[80];snprintf(s,sizeof(s),"Graphics: %s (auto)",active.name);say(s);}
  coolUntil=t+30;return;
 }
 if(t>=thermalCheck){thermalCheck=t+2;
  int st=thermalStatus(); /* 3 = ATHERMAL_STATUS_SEVERE */
  if(st>=3&&level>CF_QUALITY_VERY_LOW&&t>=coolUntil){change(level-1,"device hot",0);coolUntil=t+60;return;}}
 secondClock+=frameMs/1000;secondFrame+=frameMs>scenery?frameMs-scenery:0;secondScenery+=scenery;secondFrames++;
 if(secondClock>=1){float avg=secondFrame/secondFrames,avgScenery=secondScenery/secondFrames;secondClock=secondFrame=secondScenery=0;secondFrames=0;
  if(avg>SLOW_FRAME_MS)slowSeconds++;else if(slowSeconds>0)slowSeconds=slowSeconds>2?slowSeconds-2:0;
  if(slowSeconds>=15&&level>CF_QUALITY_VERY_LOW&&t>=coolUntil){
   cfLog("quality: %.1f ms frames without %.1f ms of scenery building",avg,avgScenery);change(level-1,"low frame rate",1);}}
}
