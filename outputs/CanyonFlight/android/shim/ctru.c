/* 3DMicroFlight Android port: libctru subset (see include/3ds.h). */
#include <3ds.h>
#include <time.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>
#include "platform.h"
#include "cf_android.h"
#undef fopen
#undef mkdir
#undef remove
#undef rename

u32 __ctru_heap_size;
void __real___system_allocateHeaps(void){}
Result svcGetResourceLimit(Handle *limit,Handle process){(void)process;*limit=0;return -1;}
Result svcGetResourceLimitLimitValues(s64 *values,Handle limit,ResourceLimitType *names,s32 count){(void)limit;(void)names;for(int i=0;i<count;i++)values[i]=0;return -1;}
Result svcGetResourceLimitCurrentValues(s64 *values,Handle limit,ResourceLimitType *names,s32 count){(void)limit;(void)names;for(int i=0;i<count;i++)values[i]=0;return -1;}
Result svcCloseHandle(Handle h){(void)h;return 0;}

u64 svcGetSystemTick(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (u64)t.tv_sec*1000000000ull+(u64)t.tv_nsec;}
void svcSleepThread(s64 ns){if(ns<=0)return;struct timespec t={(time_t)(ns/1000000000),(long)(ns%1000000000)};while(nanosleep(&t,&t)&&errno==EINTR){}}
/* libctru: milliseconds since 1900-01-01. Monotonic offset to wall time once,
   so frame timing never jumps with clock changes. */
u64 osGetTime(void){
 static u64 offset;
 if(!offset){struct timespec t;clock_gettime(CLOCK_REALTIME,&t);offset=(u64)t.tv_sec*1000ull+t.tv_nsec/1000000+2208988800000ull-svcGetSystemTick()/1000000;}
 return offset+svcGetSystemTick()/1000000;
}
float osGet3DSliderState(void){return 0;}

void *linearAlloc(size_t size){void *p=NULL;if(posix_memalign(&p,128,size?size:1))return NULL;cfLinearRegister(p,size?size:1);return p;}
void linearFree(void *mem){if(mem)cfLinearUnregister(mem);free(mem);}
/* The scenery pool sizes itself to what is free: give it room for every slot. */
u32 linearSpaceFree(void){return 256u*1024u*1024u;}
Result GSPGPU_FlushDataCache(const void *addr,u32 size){cfTexCacheFlush(addr,size);cfLinearFlush(addr,size);return 0;}
Result GSPGPU_InvalidateDataCache(const void *addr,u32 size){(void)addr;(void)size;return 0;}

struct CfThread {pthread_t id;ThreadFunc entry;void *arg;};
static void *threadStart(void *p){struct CfThread *t=p;t->entry(t->arg);return NULL;}
Thread threadCreate(ThreadFunc entry,void *arg,size_t stackSize,int prio,int core,bool detached){
 (void)prio;(void)core;struct CfThread *t=calloc(1,sizeof(*t));if(!t)return NULL;t->entry=entry;t->arg=arg;
 pthread_attr_t a;pthread_attr_init(&a);pthread_attr_setstacksize(&a,stackSize<65536?65536:stackSize);
 if(detached)pthread_attr_setdetachstate(&a,PTHREAD_CREATE_DETACHED);
 int r=pthread_create(&t->id,&a,threadStart,t);pthread_attr_destroy(&a);if(r){free(t);return NULL;}
 return t;
}
Result threadJoin(Thread t,u64 timeoutNs){(void)timeoutNs;if(!t)return -1;pthread_join(t->id,NULL);return 0;}
void threadFree(Thread t){free(t);}
void LightEvent_Init(LightEvent *e,ResetType type){pthread_mutex_init(&e->m,NULL);pthread_cond_init(&e->c,NULL);e->state=0;e->type=type;}
void LightEvent_Signal(LightEvent *e){pthread_mutex_lock(&e->m);e->state=1;pthread_cond_broadcast(&e->c);pthread_mutex_unlock(&e->m);}
void LightEvent_Clear(LightEvent *e){pthread_mutex_lock(&e->m);e->state=0;pthread_mutex_unlock(&e->m);}
void LightEvent_Wait(LightEvent *e){pthread_mutex_lock(&e->m);while(!e->state)pthread_cond_wait(&e->c,&e->m);if(e->type==RESET_ONESHOT)e->state=0;pthread_mutex_unlock(&e->m);}

bool aptMainLoop(void){return cfPumpEvents()!=0;}
void gspWaitForVBlank(void){svcSleepThread(16666667);cfPumpEvents();}

/* Input snapshot per hidScanInput, like libctru. */
static u32 keysHeld,keysDown,keysUp;static circlePosition circle,cstick;static touchPosition touch;
static s16 axis(float v){float a=v*156.f;return (s16)(a>156?156:a<-156?-156:a);}
void hidScanInput(void){
 cfPumpEvents();
 u32 held=cfInput.held|cfInput.pressed;
 if(cfInput.touching||cfInput.touchPressed)held|=KEY_TOUCH;
 keysDown=held&~keysHeld;keysUp=keysHeld&~held;keysHeld=held;
 cfInput.pressed=0;cfInput.touchPressed=0;
 circle=(circlePosition){axis(cfInput.circleX),axis(cfInput.circleY)};
 cstick=(circlePosition){axis(cfInput.cstickX),axis(cfInput.cstickY)};
 touch=(touchPosition){(u16)cfInput.touchX,(u16)cfInput.touchY};
}
u32 hidKeysDown(void){return keysDown&~(KEY_ZL|KEY_ZR);}
u32 hidKeysHeld(void){return keysHeld&~(KEY_ZL|KEY_ZR);}
u32 hidKeysUp(void){return keysUp;}
void hidCircleRead(circlePosition *pos){*pos=circle;}
void hidTouchRead(touchPosition *pos){*pos=touch;}
Result irrstInit(void){return 0;}
void irrstScanInput(void){}
u32 irrstKeysHeld(void){return keysHeld&(KEY_ZL|KEY_ZR);}
void irrstCstickRead(circlePosition *pos){*pos=cstick;}

/* Paths: sdmc:/3ds/<CanyonFlight|CirrusFlight|3DMicroFlight>/x -> data/x,
   other sdmc:/ paths -> data/sdmc/... */
const char *cf_map_path(const char *path,char *out,size_t size){
 static const char *const roots[]={"sdmc:/3ds/CanyonFlight","sdmc:/3ds/CirrusFlight","sdmc:/3ds/3DMicroFlight"};
 if(strncmp(path,"sdmc:/",6)){snprintf(out,size,"%s",path);return out;}
 for(unsigned i=0;i<sizeof(roots)/sizeof(roots[0]);i++){size_t n=strlen(roots[i]);
  if(!strncmp(path,roots[i],n)&&(path[n]=='/'||!path[n])){snprintf(out,size,"%s%s",cfDataPath,path+n);return out;}}
 snprintf(out,size,"%s/sdmc/%s",cfDataPath,path+6);return out;
}
FILE *cf_fopen(const char *path,const char *mode){char p[640];return fopen(cf_map_path(path,p,sizeof(p)),mode);}
int cf_mkdir(const char *path,mode_t mode){char p[640];return mkdir(cf_map_path(path,p,sizeof(p)),mode);}
int cf_remove(const char *path){char p[640];return remove(cf_map_path(path,p,sizeof(p)));}
int cf_rename(const char *from,const char *to){char a[640],b[640];return rename(cf_map_path(from,a,sizeof(a)),cf_map_path(to,b,sizeof(b)));}
