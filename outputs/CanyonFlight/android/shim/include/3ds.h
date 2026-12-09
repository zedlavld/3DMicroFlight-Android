/* 3DMicroFlight Android port: the subset of libctru the shared game code
   uses, implemented in android/shim/ctru.c on top of Android/POSIX. */
#ifndef CF_SHIM_3DS_H
#define CF_SHIM_3DS_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <pthread.h>

typedef uint8_t u8;typedef uint16_t u16;typedef uint32_t u32;typedef uint64_t u64;
typedef int8_t s8;typedef int16_t s16;typedef int32_t s32;typedef int64_t s64;
typedef volatile u32 vu32;typedef u32 Handle;typedef s32 Result;
#define R_SUCCEEDED(r) ((Result)(r)>=0)
#define R_FAILED(r) ((Result)(r)<0)
/* v35 lid watch and sleep control (autotests on the 3DS): no hinge or APT on Android, so the
   services report unavailable and the watch stays off. */
typedef enum {APTHOOK_ONSUSPEND=0,APTHOOK_ONRESTORE,APTHOOK_ONSLEEP,APTHOOK_ONWAKEUP,APTHOOK_ONEXIT,APTHOOK_COUNT} APT_HookType;
typedef void (*aptHookFn)(APT_HookType hook,void *param);
typedef struct {int unused;} aptHookCookie;
static inline void aptHook(aptHookCookie *c,aptHookFn fn,void *p){(void)c;(void)fn;(void)p;}
static inline void aptUnhook(aptHookCookie *c){(void)c;}
static inline void aptSetSleepAllowed(bool allowed){(void)allowed;}
static inline Result ptmuInit(void){return -1;}
static inline void ptmuExit(void){}
static inline Result PTMU_GetShellState(u8 *out){*out=1;return -1;}
static inline Result gspLcdInit(void){return -1;}
static inline void gspLcdExit(void){}
static inline Result GSPLCD_PowerOnAllBacklights(void){return -1;}
#define U64_MAX UINT64_MAX
#define BIT(n) (1U<<(n))

/* Ticks are nanoseconds here (svcGetSystemTick), so SYSCLOCK_ARM11/1000
   ticks are one millisecond as in the shared code. */
#define SYSCLOCK_ARM11 1000000000ULL
u64 svcGetSystemTick(void);
void svcSleepThread(s64 ns);
u64 osGetTime(void);
float osGet3DSliderState(void);
static inline void osSetSpeedupEnable(bool on){(void)on;}

/* Only referenced by main.c's heap split, which never runs on Android. */
typedef enum {RESLIMIT_COMMIT=1} ResourceLimitType;
#define CUR_PROCESS_HANDLE 0xFFFF8001
Result svcGetResourceLimit(Handle *limit,Handle process);
Result svcGetResourceLimitLimitValues(s64 *values,Handle limit,ResourceLimitType *names,s32 count);
Result svcGetResourceLimitCurrentValues(s64 *values,Handle limit,ResourceLimitType *names,s32 count);
Result svcCloseHandle(Handle h);
extern u32 __ctru_heap_size;

/* Memory: "linear" memory is ordinary memory here. */
void *linearAlloc(size_t size);
void linearFree(void *mem);
u32 linearSpaceFree(void);
Result GSPGPU_FlushDataCache(const void *addr,u32 size);
Result GSPGPU_InvalidateDataCache(const void *addr,u32 size);
static inline Result DSP_FlushDataCache(const void *addr,u32 size){(void)addr;(void)size;return 0;}

/* Threads and events. */
typedef struct CfThread *Thread;
typedef void (*ThreadFunc)(void *);
Thread threadCreate(ThreadFunc entry,void *arg,size_t stackSize,int prio,int core,bool detached);
Result threadJoin(Thread t,u64 timeoutNs);
void threadFree(Thread t);
typedef enum {RESET_ONESHOT=0,RESET_STICKY=1,RESET_PULSE=2} ResetType;
typedef struct {pthread_mutex_t m;pthread_cond_t c;int state,type;} LightEvent;
void LightEvent_Init(LightEvent *e,ResetType type);
void LightEvent_Signal(LightEvent *e);
void LightEvent_Clear(LightEvent *e);
void LightEvent_Wait(LightEvent *e);
typedef pthread_mutex_t LightLock;
static inline void LightLock_Init(LightLock *l){pthread_mutex_init(l,NULL);}
static inline void LightLock_Lock(LightLock *l){pthread_mutex_lock(l);}
static inline void LightLock_Unlock(LightLock *l){pthread_mutex_unlock(l);}

/* App loop and screens. */
bool aptMainLoop(void);
typedef enum {GFX_TOP=0,GFX_BOTTOM=1} gfxScreen_t;
typedef enum {GFX_LEFT=0,GFX_RIGHT=1} gfx3dSide_t;
static inline void gfxInitDefault(void){}
static inline void gfxExit(void){}
static inline void gfxSet3D(bool on){(void)on;}
void gspWaitForVBlank(void);

/* Input. */
enum {
 KEY_A=BIT(0),KEY_B=BIT(1),KEY_SELECT=BIT(2),KEY_START=BIT(3),KEY_DRIGHT=BIT(4),KEY_DLEFT=BIT(5),KEY_DUP=BIT(6),KEY_DDOWN=BIT(7),
 KEY_R=BIT(8),KEY_L=BIT(9),KEY_X=BIT(10),KEY_Y=BIT(11),KEY_ZL=BIT(14),KEY_ZR=BIT(15),KEY_TOUCH=BIT(20),
 KEY_CSTICK_RIGHT=BIT(24),KEY_CSTICK_LEFT=BIT(25),KEY_CSTICK_UP=BIT(26),KEY_CSTICK_DOWN=BIT(27),
 KEY_CPAD_RIGHT=BIT(28),KEY_CPAD_LEFT=BIT(29),KEY_CPAD_UP=BIT(30),KEY_CPAD_DOWN=BIT(31)
};
typedef struct {s16 dx,dy;} circlePosition;
typedef struct {u16 px,py;} touchPosition;
void hidScanInput(void);
u32 hidKeysDown(void);
u32 hidKeysHeld(void);
u32 hidKeysUp(void);
void hidCircleRead(circlePosition *pos);
void hidTouchRead(touchPosition *pos);
Result irrstInit(void);
static inline void irrstExit(void){}
void irrstScanInput(void);
u32 irrstKeysHeld(void);
void irrstCstickRead(circlePosition *pos);

/* NDSP audio (android/shim/audio.c, AAudio). */
typedef enum {NDSP_WBUF_FREE=0,NDSP_WBUF_QUEUED=1,NDSP_WBUF_PLAYING=2,NDSP_WBUF_DONE=3} ndspWaveBufStatus;
typedef enum {NDSP_OUTPUT_MONO=0,NDSP_OUTPUT_STEREO=1,NDSP_OUTPUT_SURROUND=2} ndspOutputMode;
typedef enum {NDSP_INTERP_POLYPHASE=0,NDSP_INTERP_LINEAR=1,NDSP_INTERP_NONE=2} ndspInterpType;
#define NDSP_FORMAT_MONO_PCM16 5
typedef struct ndspWaveBuf {
 union {s8 *data_pcm8;s16 *data_pcm16;u8 *data_adpcm;u32 data_vaddr;const void *data_vaddr_ptr;};
 u32 nsamples;void *adpcm_data;u32 offset;bool looping;volatile u8 status;u16 sequence_id;struct ndspWaveBuf *next;
} ndspWaveBuf;
Result ndspInit(void);
void ndspExit(void);
void ndspSetOutputMode(ndspOutputMode mode);
void ndspChnReset(int id);
void ndspChnSetInterp(int id,ndspInterpType type);
void ndspChnSetRate(int id,float rate);
void ndspChnSetFormat(int id,u16 format);
void ndspChnSetMix(int id,float mix[12]);
void ndspChnWaveBufAdd(int id,ndspWaveBuf *buf);
void ndspChnWaveBufClear(int id);
#endif
