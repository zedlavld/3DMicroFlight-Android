/* 3DMicroFlight Android port: single-screen (phone) layout and touch flight controls.

   Without a second display:
   - In flight: the 3D view (16:9) fills the left of the screen; a strip on the
     right holds the lower screen (PFD / map, touchable) at its top and a
     throttle slider below it. On screens near 16:9 the view is letterboxed so
     the strip keeps at least 22 % of the width.
   - In menus: the lower screen is shown large (full height) beside the view.
   - A floating stick: touch anywhere on the left half of the view; it centres
     where the thumb lands and springs back when released (circle pad).
   - The throttle slider is absolute and stays where it is left; it shows the
     real throttle, so D-pad / gamepad changes move it too.
   - Gamepad use hides the stick and slider; touching the view shows them again.

   files/phone_layout ("2400x1080") makes a device with a second screen use this
   layout too, inside a frame of that aspect (for testing on the Thor). */
#include <android/input.h>
#include <GLES3/gl32.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "platform.h"

void cfPanelTouch(int action,float x,float y); /* android_main.c: lower-screen image pixels (320 wide) */

float cfPhoneAspect; /* >0: forced phone layout with this aspect (files/phone_layout) */
typedef struct {float x,y,w,h;} Box; /* top-left origin, surface pixels */
static Box frame,view,panel,thrTrack,stickZone;
static int flying,lastFlightFrame,idleFrames,gamepadActive,layoutValid;
static int stickId=-1,thrId=-1,panelId=-1;
static float stickAx,stickAy,stickX,stickY,stickR,panelScale=1;

void cfPhoneInit(const char *dataPath){
 char p[600];snprintf(p,sizeof(p),"%s/phone_layout",dataPath);FILE *f=fopen(p,"rb");if(!f)return;
 int w=0,h=0;if(fscanf(f,"%dx%d",&w,&h)==2&&w>0&&h>0)cfPhoneAspect=(float)w/h;else cfPhoneAspect=20.f/9;
 fclose(f);cfLog("phone layout forced, aspect %.3f",cfPhoneAspect);
}
void cfPhoneGamepadUsed(void){gamepadActive=1;}
static int inside(Box b,float x,float y){return x>=b.x&&y>=b.y&&x<b.x+b.w&&y<b.y+b.h;}
static int controlsShown(void){return flying&&!gamepadActive;}

static void layout(int w,int h,int bw,int bh){
 frame=(Box){0,0,(float)w,(float)h};
 if(cfPhoneAspect>0){float fw=w,fh=w/cfPhoneAspect;if(fh>h){fh=h;fw=h*cfPhoneAspect;}frame=(Box){(w-fw)/2,(h-fh)/2,fw,fh};}
 float pa=(float)bw/bh; /* lower-screen aspect (320 : CF_BOTTOM_H) */
 if(flying){
  float strip=fmaxf(frame.w-frame.h*16/9,.22f*frame.w);
  float vw=frame.w-strip,vh=fminf(frame.h,vw*9/16);
  view=(Box){frame.x,frame.y+(frame.h-vh)/2,vw,vh};
  panel=(Box){frame.x+vw,frame.y,strip,strip/pa};
  float m=frame.h*.04f,top=panel.y+panel.h+m*1.5f,bottom=frame.y+frame.h-m;
  thrTrack=(Box){panel.x+strip*.3f,top,strip*.4f,fmaxf(bottom-top,40)};
 }else{
  float ph=frame.h,pw=ph*pa;if(pw>frame.w*.5f){pw=frame.w*.5f;ph=pw/pa;}
  float vw=frame.w-pw,vh=fminf(frame.h,vw*9/16);
  view=(Box){frame.x,frame.y+(frame.h-vh)/2,vw,vh};
  panel=(Box){frame.x+vw,frame.y+(frame.h-ph)/2,pw,ph};
  thrTrack=(Box){0,0,0,0};
 }
 stickZone=(Box){frame.x,frame.y,view.w*.5f,frame.h};
 stickR=frame.h*.12f;panelScale=panel.w/320;layoutValid=1;
}

/* ------------------------------------------------------------------ drawing */
static GLuint prog;static GLint uRect,uScreen,uRadius,uRing,uColor;
static const char *vs="#version 300 es\nuniform vec4 uRect;uniform vec2 uScreen;out vec2 vPix;\n"
 "void main(){vec2 c=vec2(float(gl_VertexID&1),float(gl_VertexID>>1));vec2 p=mix(uRect.xy,uRect.zw,c);vPix=p;gl_Position=vec4(p/uScreen*2.-1.,0.,1.);}\n";
static const char *fs="#version 300 es\nprecision mediump float;uniform vec4 uRect;uniform float uRadius,uRing;uniform vec4 uColor;in vec2 vPix;out vec4 o;\n"
 "void main(){vec2 c=(uRect.xy+uRect.zw)*.5,h=(uRect.zw-uRect.xy)*.5;vec2 q=abs(vPix-c)-h+uRadius;\n"
 "float d=length(max(q,0.))+min(max(q.x,q.y),0.)-uRadius;\n"
 "float a=uRing>0.?1.-smoothstep(uRing*.5-1.,uRing*.5+1.,abs(d+uRing*.5)):1.-smoothstep(-1.,1.,d);o=vec4(uColor.rgb,uColor.a*a);}\n";
static GLuint shader(GLenum t,const char *src){GLuint s=glCreateShader(t);glShaderSource(s,1,&src,NULL);glCompileShader(s);GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
 if(!ok){char log[512];glGetShaderInfoLog(s,512,NULL,log);cfLog("touch shader: %s",log);glDeleteShader(s);return 0;}return s;}
static int ensureProgram(void){
 if(prog)return 1;GLuint v=shader(GL_VERTEX_SHADER,vs),f=shader(GL_FRAGMENT_SHADER,fs);if(!v||!f)return 0;
 prog=glCreateProgram();glAttachShader(prog,v);glAttachShader(prog,f);glLinkProgram(prog);glDeleteShader(v);glDeleteShader(f);
 uRect=glGetUniformLocation(prog,"uRect");uScreen=glGetUniformLocation(prog,"uScreen");uRadius=glGetUniformLocation(prog,"uRadius");
 uRing=glGetUniformLocation(prog,"uRing");uColor=glGetUniformLocation(prog,"uColor");return 1;
}
static int surfH;
/* Rounded box (radius r; ring>0: outline of that width), top-left coordinates. */
static void shape(float x,float y,float w,float h,float r,float ring,float cr,float cg,float cb,float ca){
 float y0=surfH-(y+h),y1=surfH-y;glUniform4f(uRect,x,y0,x+w,y1);glUniform1f(uRadius,fminf(r,fminf(w,h)*.5f));glUniform1f(uRing,ring);glUniform4f(uColor,cr,cg,cb,ca);
 glDrawArrays(GL_TRIANGLE_STRIP,0,4);
}
static void circle(float cx,float cy,float r,float ring,float cr,float cg,float cb,float ca){shape(cx-r,cy-r,2*r,2*r,r,ring,cr,cg,cb,ca);}

static void drawControls(int w,int h){
 if(!controlsShown()||!ensureProgram())return;
 GLint oldProg,oldVao,oldSrcRgb,oldDstRgb,oldSrcA,oldDstA;GLboolean blend=glIsEnabled(GL_BLEND),depth=glIsEnabled(GL_DEPTH_TEST),cull=glIsEnabled(GL_CULL_FACE),scis=glIsEnabled(GL_SCISSOR_TEST);
 glGetIntegerv(GL_CURRENT_PROGRAM,&oldProg);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&oldVao);
 glGetIntegerv(GL_BLEND_SRC_RGB,&oldSrcRgb);glGetIntegerv(GL_BLEND_DST_RGB,&oldDstRgb);glGetIntegerv(GL_BLEND_SRC_ALPHA,&oldSrcA);glGetIntegerv(GL_BLEND_DST_ALPHA,&oldDstA);
 glViewport(0,0,w,h);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);glEnable(GL_BLEND);glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ZERO,GL_ONE);
 glUseProgram(prog);glBindVertexArray(0);glUniform2f(uScreen,(float)w,(float)h);surfH=h;
 float line=fmaxf(2,frame.h*.005f);
 /* stick: base ring and knob where the thumb is; a faint hint when idle */
 if(stickId>=0){
  circle(stickAx,stickAy,stickR,0,0,0,0,.25f);circle(stickAx,stickAy,stickR,line,1,1,1,.7f);
  circle(stickX,stickY,stickR*.42f,0,1,1,1,.55f);
 }else{float cx=frame.x+frame.h*.22f,cy=frame.y+frame.h*.72f;circle(cx,cy,stickR,line,1,1,1,.25f);circle(cx,cy,stickR*.42f,0,1,1,1,.18f);}
 /* throttle: track, fill to the current throttle, handle */
 if(thrTrack.h>0){
  Box t=thrTrack;float v=cfInput.throttleNow<0?0:cfInput.throttleNow>1?1:cfInput.throttleNow;float r=t.w*.25f;
  shape(t.x,t.y,t.w,t.h,r,0,0,0,0,.45f);
  float fh=t.h*v;if(fh>1)shape(t.x,t.y+t.h-fh,t.w,fh,r,0,.15f,.75f,.3f,thrId>=0?.85f:.6f);
  shape(t.x,t.y,t.w,t.h,r,line,1,1,1,.7f);
  for(int i=1;i<4;i++)shape(t.x+t.w*.15f,t.y+t.h*i/4-line*.5f,t.w*.7f,line,0,0,1,1,1,.35f);
  float hy=t.y+t.h*(1-v),hh=fmaxf(t.w*.32f,frame.h*.035f);
  shape(t.x-t.w*.18f,hy-hh*.5f,t.w*1.36f,hh,hh*.3f,0,.95f,.95f,.95f,.9f);
 }
 glUseProgram(oldProg);glBindVertexArray(oldVao);glBlendFuncSeparate(oldSrcRgb,oldDstRgb,oldSrcA,oldDstA);
 if(!blend)glDisable(GL_BLEND);if(depth)glEnable(GL_DEPTH_TEST);if(cull)glEnable(GL_CULL_FACE);if(scis)glEnable(GL_SCISSOR_TEST);
}

static void blit(GLuint fbo,int sw,int sh,Box d,int surfaceH){
 glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
 int x0=(int)d.x,x1=(int)(d.x+d.w),y0=surfaceH-(int)(d.y+d.h),y1=surfaceH-(int)d.y;
 glBlitFramebuffer(0,0,sw,sh,x0,y0,x1,y1,GL_COLOR_BUFFER_BIT,GL_LINEAR);
}
/* Draws the whole single-screen frame on the bound default framebuffer (already cleared). */
void cfPhonePresent(int w,int h,unsigned topFbo,int tw,int th,unsigned bottomFbo,int bw,int bh){
 /* the game counts flight frames (main.c); a few presents without one = menus */
 if(cfInput.flightFrame!=lastFlightFrame){lastFlightFrame=cfInput.flightFrame;idleFrames=0;flying=1;}
 else if(++idleFrames>3)flying=0;
 if(!flying){stickId=thrId=-1;cfInput.circleX=cfInput.circleY=0;cfInput.throttleSet=-1;}
 layout(w,h,bw,bh);
 if(topFbo){float s=fminf(view.w/tw,view.h/th);Box d={view.x+(view.w-tw*s)/2,view.y+(view.h-th*s)/2,tw*s,th*s};blit(topFbo,tw,th,d,h);}
 if(bottomFbo)blit(bottomFbo,bw,bh,panel,h);
 drawControls(w,h);
}

/* ------------------------------------------------------------------ touch */
static void stickMove(float x,float y){
 float dx=(x-stickAx)/stickR,dy=(y-stickAy)/stickR,l=sqrtf(dx*dx+dy*dy);if(l>1){dx/=l;dy/=l;}
 stickX=stickAx+dx*stickR;stickY=stickAy+dy*stickR;cfInput.circleX=dx;cfInput.circleY=-dy;
}
static void throttleAt(float y){float v=1-(y-thrTrack.y)/thrTrack.h;cfInput.throttleSet=v<0?0:v>1?1:v;}
static void down(int id,float x,float y){
 if(panelId<0&&inside(panel,x,y)){panelId=id;cfPanelTouch(AMOTION_EVENT_ACTION_DOWN,(x-panel.x)/panelScale,(y-panel.y)/panelScale);return;}
 if(!flying)return;
 /* throttle: the strip below the lower screen, a generous target */
 Box tz={panel.x,panel.y+panel.h,panel.w,frame.y+frame.h-(panel.y+panel.h)};
 if(thrId<0&&thrTrack.h>0&&inside(tz,x,y)){gamepadActive=0;thrId=id;throttleAt(y);return;}
 if(stickId<0&&inside(stickZone,x,y)){gamepadActive=0;stickId=id;stickAx=x;stickAy=y;stickMove(x,y);return;}
 if(inside(view,x,y))gamepadActive=0;
}
static void move(int id,float x,float y){
 if(id==panelId)cfPanelTouch(AMOTION_EVENT_ACTION_MOVE,(x-panel.x)/panelScale,(y-panel.y)/panelScale);
 else if(id==thrId)throttleAt(y);
 else if(id==stickId)stickMove(x,y);
}
static void up(int id){
 if(id<0)return;
 if(id==panelId){panelId=-1;cfPanelTouch(AMOTION_EVENT_ACTION_UP,0,0);}
 if(id==thrId){thrId=-1;cfInput.throttleSet=-1;}
 if(id==stickId){stickId=-1;cfInput.circleX=cfInput.circleY=0;}
}
int cfPhoneTouch(const AInputEvent *e){
 if(!layoutValid)return 1;
 int32_t a=AMotionEvent_getAction(e),act=a&AMOTION_EVENT_ACTION_MASK;
 size_t idx=(size_t)((a&AMOTION_EVENT_ACTION_POINTER_INDEX_MASK)>>AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
 switch(act){
  case AMOTION_EVENT_ACTION_DOWN:case AMOTION_EVENT_ACTION_POINTER_DOWN:
   down(AMotionEvent_getPointerId(e,idx),AMotionEvent_getX(e,idx),AMotionEvent_getY(e,idx));break;
  case AMOTION_EVENT_ACTION_MOVE:
   for(size_t i=0;i<AMotionEvent_getPointerCount(e);i++)move(AMotionEvent_getPointerId(e,i),AMotionEvent_getX(e,i),AMotionEvent_getY(e,i));break;
  case AMOTION_EVENT_ACTION_UP:case AMOTION_EVENT_ACTION_POINTER_UP:up(AMotionEvent_getPointerId(e,idx));break;
  case AMOTION_EVENT_ACTION_CANCEL:up(panelId);up(thrId);up(stickId);break;
 }
 return 1;
}
