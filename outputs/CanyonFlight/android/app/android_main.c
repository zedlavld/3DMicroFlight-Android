/* 3DMicroFlight Android port: front end.

   - android_main (native_app_glue thread) sets up EGL / GLES 3.2 on the top
     (main) screen and runs the shared game loop (main.c's main, renamed
     cf_main) on this thread.
   - The lower screen is an Android Presentation on the second display
     (MainActivity.java); its Surface arrives over JNI and gets its own EGL
     window surface on the same context.
   - Both screens are drawn into offscreen images at 3DS proportions (5:3 and
     4:3) and scaled onto the real screens in cfPresent. Without a second
     display (or with files/phone_layout) touch_controls.c lays both out on
     one screen with touch flight controls.
   - Gamepad and touch input feed cfInput (read by hidScanInput). */
#include <android_native_app_glue.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <math.h>
#include <jni.h>
#include <pthread.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "platform.h"
#include <3ds.h>
#undef mkdir

int cf_main(void);

CfInput cfInput;
char cfDataPath[512];
unsigned char *cfFontAtlas;int cfFontW,cfFontH;float cfFontMeta[6+96];
static struct android_app *app;
static EGLDisplay display=EGL_NO_DISPLAY;static EGLConfig config;static EGLContext context=EGL_NO_CONTEXT;
static EGLSurface topSurface=EGL_NO_SURFACE,bottomSurface=EGL_NO_SURFACE,pbuffer=EGL_NO_SURFACE;
static ANativeWindow *bottomWindow;
static int resumed,quitting,hasFocus;

/* Lower-screen surface hand-over from the UI thread. */
static pthread_mutex_t bottomLock=PTHREAD_MUTEX_INITIALIZER;static pthread_cond_t bottomCond=PTHREAD_COND_INITIALIZER;
static ANativeWindow *pendingBottom;static int bottomPending,bottomApplied;
/* Where the lower-screen image sits on its surface (for touch mapping). */
static volatile float bottomScale=1,bottomOffsetX,bottomOffsetY;
static volatile int overlayActive;
static uint32_t keyBits,hatBits,triggerBits;
/* touch_controls.c: single-screen layout and touch flight controls */
extern float cfPhoneAspect;void cfPhoneInit(const char *dataPath);void cfPhoneGamepadUsed(void);void cfPhoneSetDpi(float x,float y);void cfPhoneReset(void);
int cfPhoneTouch(const AInputEvent *e);void cfPhonePresent(int w,int h,unsigned topFbo,int tw,int th,unsigned bottomFbo,int bw,int bh);

void cfLog(const char *fmt,...){va_list ap;va_start(ap,fmt);__android_log_vprint(ANDROID_LOG_INFO,"3DMicroFlight",fmt,ap);va_end(ap);}

/* Offscreen image sizes: 4.5x the 3DS top screen; the lower screen fills the
   Thor's 1240 x 1080 lower panel (320 x CF_BOTTOM_H in 3DS pixels). */
int cfPhoneShownPixels(int lower,int *w,int *h);
/* Image sizes before the quality scale: the Thor's screens (1920 x 1080 top, 1240 x 1080 panel).
   With one screen (phones, tablets) no bigger than the box each is shown in, so a 7 in tablet
   does not draw a 1920 x 1080 view and a 1240 x 1080 panel to show them at 1000 and 280 px wide.
   Same aspect; widths in steps of 16 px so the panel box (which follows this aspect) cannot make
   it change every frame. */
void cfScreenPixels(int screen,int *w,int *h){
 int fw=screen==GFX_BOTTOM?1240:1920,fh=1080,sw,sh;*w=fw;*h=fh;
 if(bottomSurface!=EGL_NO_SURFACE||!cfPhoneShownPixels(screen==GFX_BOTTOM,&sw,&sh))return;
 float s=fmaxf((float)sw/fw,(float)sh/fh);if(s>=1)return;
 int nw=((int)(fw*s)+15)&~15;if(nw<64)nw=64;*w=nw;*h=((int)((float)nw*fh/fw+1))&~1;
}

/* ------------------------------------------------------------------ input */
static uint32_t keyBit(int32_t code){
 switch(code){
  case AKEYCODE_BUTTON_A:return KEY_A;case AKEYCODE_BUTTON_B:return KEY_B;case AKEYCODE_BUTTON_X:return KEY_X;case AKEYCODE_BUTTON_Y:return KEY_Y;
  /* Thor layout: L1/R1 are the 3DS ZL/ZR (modifier, view); L2/R2 are the rudder (3DS L/R). */
  case AKEYCODE_BUTTON_L1:return KEY_ZL;case AKEYCODE_BUTTON_R1:return KEY_ZR;case AKEYCODE_BUTTON_L2:return KEY_L;case AKEYCODE_BUTTON_R2:return KEY_R;
  case AKEYCODE_BUTTON_START:return KEY_START;case AKEYCODE_BUTTON_SELECT:return KEY_SELECT;
  case AKEYCODE_DPAD_UP:return KEY_DUP;case AKEYCODE_DPAD_DOWN:return KEY_DDOWN;case AKEYCODE_DPAD_LEFT:return KEY_DLEFT;case AKEYCODE_DPAD_RIGHT:return KEY_DRIGHT;
  case AKEYCODE_BACK:return KEY_START; /* back opens the menu instead of closing the app */
  default:return 0;
 }
}
static int handleKey(int32_t code,int down){
 uint32_t bit=keyBit(code);if(!bit)return 0;
 if(down&&code!=AKEYCODE_BACK)cfPhoneGamepadUsed();
 if(down){if(!(keyBits&bit))cfInput.pressed|=bit;keyBits|=bit;}else keyBits&=~bit;
 cfInput.held=keyBits|hatBits|triggerBits;return 1;
}
static float deadzone(float v){return fabsf(v)<.04f?0:v;}
static void handleAxes(float x,float y,float z,float rz,float hatX,float hatY,float lt,float rt){
 cfInput.circleX=deadzone(x);cfInput.circleY=-deadzone(y);cfInput.cstickX=deadzone(z);cfInput.cstickY=-deadzone(rz);
 cfInput.triggerL=lt;cfInput.triggerR=rt;
 if(fabsf(x)>.3f||fabsf(y)>.3f||fabsf(z)>.3f||fabsf(rz)>.3f||lt>.3f||rt>.3f)cfPhoneGamepadUsed();
 uint32_t hat=(hatX<-.5f?KEY_DLEFT:0)|(hatX>.5f?KEY_DRIGHT:0)|(hatY<-.5f?KEY_DUP:0)|(hatY>.5f?KEY_DDOWN:0);
 uint32_t trig=(lt>.15f?KEY_L:0)|(rt>.15f?KEY_R:0); /* analog rudder; the bits keep brakes and AP disconnect working */
 cfInput.pressed|=(hat&~hatBits)|(trig&~triggerBits);hatBits=hat;triggerBits=trig;
 cfInput.held=keyBits|hatBits|triggerBits;
}
/* Touch in lower-screen image pixels -> 3DS 320x240. */
static void touchAt(int action,float vx,float vy){
 int inside=vx>=0&&vy>=0&&vx<320&&vy<CF_BOTTOM_H; /* the whole lower image, soft keys included */
 if(action==AMOTION_EVENT_ACTION_DOWN||action==AMOTION_EVENT_ACTION_POINTER_DOWN){if(!inside)return;cfInput.touching=1;cfInput.touchPressed=1;}
 if(action==AMOTION_EVENT_ACTION_UP||action==AMOTION_EVENT_ACTION_CANCEL){cfInput.touching=0;return;}
 if(!cfInput.touching&&!cfInput.touchPressed)return;
 cfInput.touchX=(int)(vx<0?0:vx>319?319:vx);cfInput.touchY=(int)(vy<0?0:vy>CF_BOTTOM_H-1?CF_BOTTOM_H-1:vy);
}
void cfPanelTouch(int action,float x,float y){touchAt(action,x,y);}
static int32_t onInput(struct android_app *a,AInputEvent *e){
 (void)a;int32_t type=AInputEvent_getType(e);
 if(type==AINPUT_EVENT_TYPE_KEY){int32_t act=AKeyEvent_getAction(e);if(act==AKEY_EVENT_ACTION_MULTIPLE)return 0;return handleKey(AKeyEvent_getKeyCode(e),act==AKEY_EVENT_ACTION_DOWN);}
 if(type==AINPUT_EVENT_TYPE_MOTION){
  int32_t src=AInputEvent_getSource(e);
  if((src&AINPUT_SOURCE_CLASS_MASK)==AINPUT_SOURCE_CLASS_JOYSTICK){
   float lt=fmaxf(AMotionEvent_getAxisValue(e,AMOTION_EVENT_AXIS_LTRIGGER,0),AMotionEvent_getAxisValue(e,AMOTION_EVENT_AXIS_BRAKE,0));
   float rt=fmaxf(AMotionEvent_getAxisValue(e,AMOTION_EVENT_AXIS_RTRIGGER,0),AMotionEvent_getAxisValue(e,AMOTION_EVENT_AXIS_GAS,0));
   handleAxes(AMotionEvent_getAxisValue(e,AMOTION_EVENT_AXIS_X,0),AMotionEvent_getAxisValue(e,AMOTION_EVENT_AXIS_Y,0),
    AMotionEvent_getAxisValue(e,AMOTION_EVENT_AXIS_Z,0),AMotionEvent_getAxisValue(e,AMOTION_EVENT_AXIS_RZ,0),
    AMotionEvent_getAxisValue(e,AMOTION_EVENT_AXIS_HAT_X,0),AMotionEvent_getAxisValue(e,AMOTION_EVENT_AXIS_HAT_Y,0),lt,rt);
   return 1;
  }
  if(src&AINPUT_SOURCE_TOUCHSCREEN&&overlayActive)return cfPhoneTouch(e);
 }
 return 0;
}

/* JNI from MainActivity / its lower-screen Presentation (UI thread). */
JNIEXPORT void JNICALL Java_com_threedmicroflight_app_MainActivity_nativeSetBottomSurface(JNIEnv *env,jclass cls,jobject surface){
 (void)cls;ANativeWindow *w=surface?ANativeWindow_fromSurface(env,surface):NULL;
 pthread_mutex_lock(&bottomLock);
 if(bottomPending&&pendingBottom)ANativeWindow_release(pendingBottom);
 pendingBottom=w;bottomPending=1;bottomApplied=0;
 if(app&&app->looper)ALooper_wake(app->looper);
 if(!w){ /* surfaceDestroyed: wait until the render thread lets go of it */
  struct timespec t;clock_gettime(CLOCK_REALTIME,&t);t.tv_sec+=2;
  while(!bottomApplied)if(pthread_cond_timedwait(&bottomCond,&bottomLock,&t))break;
 }
 pthread_mutex_unlock(&bottomLock);
}
JNIEXPORT void JNICALL Java_com_threedmicroflight_app_MainActivity_nativeBottomTouch(JNIEnv *env,jclass cls,jint action,jfloat x,jfloat y){
 (void)env;(void)cls;float s=bottomScale>0?bottomScale:1;touchAt(action,(x-bottomOffsetX)/s,(y-bottomOffsetY)/s);
}
/* Called from MainActivity.onCreate before the native thread starts. */
JNIEXPORT void JNICALL Java_com_threedmicroflight_app_MainActivity_nativeFontAtlas(JNIEnv *env,jclass cls,jbyteArray alpha,jint w,jint h,jfloatArray meta){
 (void)cls;if(cfFontAtlas||(*env)->GetArrayLength(env,meta)<6+96||(*env)->GetArrayLength(env,alpha)<w*h)return;
 unsigned char *p=malloc((size_t)w*h);if(!p)return;(*env)->GetByteArrayRegion(env,alpha,0,w*h,(jbyte*)p);
 (*env)->GetFloatArrayRegion(env,meta,0,6+96,cfFontMeta);cfFontW=w;cfFontH=h;cfFontAtlas=p;
}
/* The main display's real density (MainActivity, at start and when the display changes, e.g. a foldable opened). */
JNIEXPORT void JNICALL Java_com_threedmicroflight_app_MainActivity_nativeDisplayDpi(JNIEnv *env,jclass cls,jfloat x,jfloat y){
 (void)env;(void)cls;cfPhoneSetDpi(x,y);
}
JNIEXPORT jboolean JNICALL Java_com_threedmicroflight_app_MainActivity_nativeKey(JNIEnv *env,jclass cls,jint code,jboolean down){
 (void)env;(void)cls;return handleKey(code,down)?JNI_TRUE:JNI_FALSE;
}
JNIEXPORT void JNICALL Java_com_threedmicroflight_app_MainActivity_nativeMotion(JNIEnv *env,jclass cls,jfloat x,jfloat y,jfloat z,jfloat rz,jfloat hx,jfloat hy,jfloat lt,jfloat rt){
 (void)env;(void)cls;handleAxes(x,y,z,rz,hx,hy,lt,rt);
}

/* ------------------------------------------------------------------ EGL */
static int initEgl(void){
 display=eglGetDisplay(EGL_DEFAULT_DISPLAY);if(!eglInitialize(display,NULL,NULL))return 0;
 const EGLint attribs[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_SURFACE_TYPE,EGL_WINDOW_BIT|EGL_PBUFFER_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_NONE};
 EGLint n=0;if(!eglChooseConfig(display,attribs,&config,1,&n)||n<1)return 0;
 /* GLES 3.2 where the device has it, else 3.0 (no geometry-shader night lights).
    A files/gles30 flag file forces the 3.0 path for testing. */
 char flag[600];snprintf(flag,sizeof(flag),"%s/gles30",cfDataPath);struct stat st;int force30=stat(flag,&st)==0;
 if(!force30){const EGLint ctx[]={EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,2,EGL_NONE};
  context=eglCreateContext(display,config,EGL_NO_CONTEXT,ctx);}
 if(context!=EGL_NO_CONTEXT)cfGlesMinor=2;
 else{const EGLint ctx[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
  context=eglCreateContext(display,config,EGL_NO_CONTEXT,ctx);cfGlesMinor=0;}
 if(context==EGL_NO_CONTEXT){cfLog("no GLES 3.0 context: 0x%x",eglGetError());return 0;}
 cfLog("GLES context: 3.%d%s",cfGlesMinor,force30?" (forced by files/gles30)":"");
 const EGLint pb[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};pbuffer=eglCreatePbufferSurface(display,config,pb);
 return 1;
}
static void makeCurrent(EGLSurface s){if(!eglMakeCurrent(display,s,s,context))cfLog("eglMakeCurrent failed: 0x%x",eglGetError());}
static void restCurrent(void){makeCurrent(topSurface!=EGL_NO_SURFACE?topSurface:bottomSurface!=EGL_NO_SURFACE?bottomSurface:pbuffer);}
static void createTopSurface(void){
 if(topSurface!=EGL_NO_SURFACE||!app->window)return;
 ANativeWindow_setFrameRate(app->window,60.f,ANATIVEWINDOW_FRAME_RATE_COMPATIBILITY_DEFAULT);
 topSurface=eglCreateWindowSurface(display,config,app->window,NULL);
 if(topSurface==EGL_NO_SURFACE){cfLog("top surface failed: 0x%x",eglGetError());return;}
 makeCurrent(topSurface);eglSwapInterval(display,1);
}
static void destroyTopSurface(void){
 if(topSurface==EGL_NO_SURFACE)return;makeCurrent(pbuffer);eglDestroySurface(display,topSurface);topSurface=EGL_NO_SURFACE;restCurrent();
}
static void applyBottom(void){
 pthread_mutex_lock(&bottomLock);
 if(bottomPending){
  ANativeWindow *w=pendingBottom;bottomPending=0;pendingBottom=NULL;
  if(w&&w==bottomWindow&&bottomSurface!=EGL_NO_SURFACE)ANativeWindow_release(w); /* same surface, resized */
  else{
   if(bottomSurface!=EGL_NO_SURFACE){makeCurrent(pbuffer);eglDestroySurface(display,bottomSurface);bottomSurface=EGL_NO_SURFACE;}
   if(bottomWindow){ANativeWindow_release(bottomWindow);bottomWindow=NULL;}
   if(w){bottomWindow=w;bottomSurface=eglCreateWindowSurface(display,config,w,NULL);
    if(bottomSurface==EGL_NO_SURFACE)cfLog("lower surface failed: 0x%x",eglGetError());
    else{makeCurrent(bottomSurface);eglSwapInterval(display,0);}}
   restCurrent();
  }
  bottomApplied=1;pthread_cond_broadcast(&bottomCond);
 }
 pthread_mutex_unlock(&bottomLock);
}
static void onCommand(struct android_app *a,int32_t cmd){
 (void)a;
 switch(cmd){
  case APP_CMD_INIT_WINDOW:if(context!=EGL_NO_CONTEXT)createTopSurface();break;
  case APP_CMD_TERM_WINDOW:destroyTopSurface();break;
  case APP_CMD_RESUME:resumed=1;break;
  case APP_CMD_PAUSE:resumed=0;break;
  case APP_CMD_GAINED_FOCUS:hasFocus=1;break;
  case APP_CMD_LOST_FOCUS:hasFocus=0;break;
  case APP_CMD_DESTROY:quitting=1;break;
 }
}
int cfPumpEvents(void){
 for(;;){
  int events;struct android_poll_source *source;
  int active=resumed&&topSurface!=EGL_NO_SURFACE;
  while(ALooper_pollOnce(active||quitting?0:200,NULL,&events,(void**)&source)>=0){
   if(source)source->process(app,source);
   applyBottom();
   if(app->destroyRequested){quitting=1;break;}
   active=resumed&&topSurface!=EGL_NO_SURFACE;
  }
  applyBottom();
  if(quitting)return 0;
  if(resumed&&topSurface!=EGL_NO_SURFACE)return 1;
 }
}

/* ------------------------------------------------------------------ present */
static void blitFit(GLuint fbo,int sw,int sh,int dx,int dy,int dw,int dh){
 glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
 glBlitFramebuffer(0,0,sw,sh,dx,dy,dx+dw,dy+dh,GL_COLOR_BUFFER_BIT,GL_LINEAR);
}
static void clearBlack(int w,int h){
 glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);glViewport(0,0,w,h);glDisable(GL_SCISSOR_TEST);glColorMask(1,1,1,1);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);
}
void cfPresent(unsigned topFbo,int tw,int th,unsigned bottomFbo,int bw,int bh){
 /* A lower-screen surface exists while MainActivity shows the Presentation on a second display;
    it comes and goes with display hotplug, and the layout follows on the next frame. */
 static int wasSeparate;
 int separate=bottomSurface!=EGL_NO_SURFACE;
 if(separate!=wasSeparate){cfLog("screens: %s",separate?"two (lower screen on the second display)":"one (single-screen layout)");if(separate)cfPhoneReset();wasSeparate=separate;}
 if(topSurface!=EGL_NO_SURFACE&&topFbo){
  makeCurrent(topSurface);EGLint w=0,h=0;eglQuerySurface(display,topSurface,EGL_WIDTH,&w);eglQuerySurface(display,topSurface,EGL_HEIGHT,&h);
  clearBlack(w,h);
  if(!separate){cfPhonePresent(w,h,topFbo,tw,th,bottomFbo,bw,bh);overlayActive=1;} /* one screen: phone layout */
  else{
   float s=fminf((float)w/tw,(float)h/th);int dw=(int)(tw*s),dh=(int)(th*s);
   blitFit(topFbo,tw,th,(w-dw)/2,(h-dh)/2,dw,dh);overlayActive=0;
  }
  eglSwapBuffers(display,topSurface);
 }
 if(separate&&bottomFbo){
  makeCurrent(bottomSurface);EGLint w=0,h=0;eglQuerySurface(display,bottomSurface,EGL_WIDTH,&w);eglQuerySurface(display,bottomSurface,EGL_HEIGHT,&h);
  clearBlack(w,h);
  float s=fminf((float)w/bw,(float)h/bh);int dw=(int)(bw*s),dh=(int)(bh*s);int dx=(w-dw)/2;
  blitFit(bottomFbo,bw,bh,dx,h-dh,dw,dh); /* top of the panel */
  bottomScale=(float)dw/320;bottomOffsetX=dx;bottomOffsetY=0;
  eglSwapBuffers(display,bottomSurface);
 }
 restCurrent();
}

/* ------------------------------------------------------------------ entry */
void android_main(struct android_app *state){
 /* The game (cf_main and its statics) runs once per process. When Android keeps the process and
    makes a new activity (after Exit, a back gesture, or a task relaunch), MainActivity.java sends it
    through RestartActivity to a fresh process; this second native thread only waits for that and
    leaves the old game's globals alone. */
 static int gameStarted;
 if(gameStarted){
  cfLog("activity reopened in a used process: restarting the app");
  while(!state->destroyRequested){int events;struct android_poll_source *source;
   if(ALooper_pollOnce(200,NULL,&events,(void**)&source)>=0&&source)source->process(state,source);}
  return;
 }
 gameStarted=1;
 app=state;app->onAppCmd=onCommand;app->onInputEvent=onInput;
 const char *base=app->activity->externalDataPath?app->activity->externalDataPath:app->activity->internalDataPath;
 snprintf(cfDataPath,sizeof(cfDataPath),"%s",base?base:"/sdcard/3DMicroFlight");mkdir(cfDataPath,0777);
 cfLog("data folder: %s",cfDataPath);
 cfInput.throttleSet=-1;cfPhoneInit(cfDataPath);
 if(!initEgl()){cfLog("EGL init failed");ANativeActivity_finish(app->activity);return;}
 makeCurrent(pbuffer);
 while(!app->window&&!app->destroyRequested){int events;struct android_poll_source *source;
  if(ALooper_pollOnce(200,NULL,&events,(void**)&source)>=0&&source)source->process(app,source);}
 createTopSurface();
 if(!app->destroyRequested&&cfPumpEvents()){
  cfLog("GL: %s / %s",glGetString(GL_RENDERER),glGetString(GL_VERSION));
  cf_main();
 }
 cfLog("game loop ended");
 ANativeActivity_finish(app->activity);
 while(!app->destroyRequested){int events;struct android_poll_source *source;
  if(ALooper_pollOnce(200,NULL,&events,(void**)&source)>=0&&source)source->process(app,source);}
}
