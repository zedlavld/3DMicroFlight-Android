/* 3DMicroFlight Android port: single-screen layouts and touch flight controls.

   Without a second display the 3D view and the 3DS lower screen share one
   screen. The layout follows the screen's shape and real size (density from
   MainActivity, cfPhoneSetDpi):
   - STRIP (phones of about 6 in and up, aspect 1.5 and wider): the 16:9 view
     on the left; a strip on the right holds the lower screen (touchable) and
     a throttle slider below it. In menus the lower screen is shown large
     beside the view.
   - HUD (smaller phones, where the strip would be too small to read): the
     view fills the screen with speed, altitude, heading and vertical speed
     drawn over it; the lower screen is a drawer that slides in from the right
     (tab at the top right edge); the throttle slider sits at the right edge.
     Menus use the side-by-side layout.
   - STACK (tablets and unfolded foldables, aspect under 1.5): the view on top
     and the lower screen below it, like a 3DS; the throttle beside the lower
     screen.
   Touch flight controls in every layout:
   - a floating stick: touch anywhere on the left half; it centres where the
     thumb lands and springs back when released (circle pad);
   - the throttle slider is absolute and stays where it is left; it shows the
     real throttle, so D-pad / gamepad changes move it too;
   - gamepad use hides the stick and slider; touching the view shows them again;
   - a look crosshair at the lower right of the view: press and drag to turn
     the view (like the 3DS C-stick: further = faster, it stays where left);
     a quick tap centres it again;
   - STRIP, flying: the panel's soft-key row (AP AIRPORT WEATHER VIEW MENU FLAPS) is cut off the
     panel and shown as six big keys under it, right of a slim throttle; GEAR, FLAPS and VIEW
     buttons sit in the bar under the view (the 3DS X, B
     and ZR buttons; they show the gear, the selected flap detent and the view).

   files/phone_layout forces a single-screen layout on a device with a second
   screen (for testing on the Thor), drawn inside a frame of that aspect:
     "2400x1080"          phone pixels; size from pixels at 400 dpi
     "1600x720@5.2"       with the diagonal in inches
     "2208x1768 stack"    with the layout named (strip, hud or stack) */
#include <android/input.h>
#include <GLES3/gl3.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "platform.h"

void cfPanelTouch(int action,float x,float y); /* android_main.c: lower-screen image pixels (320 wide) */

enum {MODE_STRIP,MODE_HUD,MODE_STACK};
static const char *modeNames[]={"strip","hud","stack"};
float cfPhoneAspect; /* >0: forced single-screen layout with this aspect (files/phone_layout) */
static float forcedDiag;static int forcedMode=-1,mode=-1;
static float dpiX,dpiY; /* the real display's density (MainActivity) */
typedef struct {float x,y,w,h;} Box; /* top-left origin, surface pixels */
static Box frame,view,panel,thrTrack,thrZone,stickZone,tab;
/* Buttons above the view (STRIP): the 3DS keys they press (3ds.h KEY_X, KEY_B, KEY_ZR). */
enum {BTN_GEAR,BTN_FLAPS,BTN_VIEW,BTN_COUNT};
static const uint32_t btnKeys[BTN_COUNT]={1u<<10,1u<<1,1u<<15};
static Box btn[BTN_COUNT];static int btnId=-1,btnDown=-1;
/* The panel's soft keys as big touch keys (STRIP): softCut = rows cut off the panel's bottom. */
#define SOFT_COUNT 6
static Box soft[SOFT_COUNT];static int softId=-1,softDown=-1;static float softCut;
/* Look crosshair: home position, radius; drag from it = C-stick. */
static float lookHomeX,lookHomeY,lookR,lookX,lookY,lookMoved;static int lookId=-1;static double lookStart;
static int flying,lastFlightFrame,idleFrames,gamepadActive,layoutValid,drawerOpen;
static int stickId=-1,thrId=-1,panelId=-1,tabId=-1;
static float stickAx,stickAy,stickX,stickY,stickR,panelScale=1,drawerT,stickHintX,stickHintY;

void cfPhoneInit(const char *dataPath){
 char p[600],text[128]={0};snprintf(p,sizeof(p),"%s/phone_layout",dataPath);FILE *f=fopen(p,"rb");if(!f)return;
 size_t n=fread(text,1,sizeof(text)-1,f);text[n]=0;fclose(f);
 int w=0,h=0;float diag=0;
 if(sscanf(text,"%dx%d",&w,&h)==2&&w>0&&h>0){cfPhoneAspect=(float)w/h;const char *at=strchr(text,'@');if(at)sscanf(at+1,"%f",&diag);
  forcedDiag=diag>0?diag:hypotf((float)w,(float)h)/400;}
 else{cfPhoneAspect=20.f/9;forcedDiag=6.5f;}
 for(int m=0;m<3;m++)if(strstr(text,modeNames[m]))forcedMode=m;
 cfLog("phone layout forced: aspect %.3f, %.1f in, mode %s",cfPhoneAspect,forcedDiag,forcedMode>=0?modeNames[forcedMode]:"auto");
}
/* Pixel size of the box the flight view (lower=0) or the panel (lower=1) is shown in; 0 before the first layout. */
int cfPhoneShownPixels(int lower,int *w,int *h){
 if(!layoutValid)return 0;Box b=lower?panel:view;if(b.w<16||b.h<16)return 0;*w=(int)(b.w+.5f);*h=(int)(b.h+.5f);return 1;
}
void cfPhoneSetDpi(float x,float y){dpiX=x;dpiY=y;cfLog("display density %.0f x %.0f dpi",x,y);}
void cfPhoneGamepadUsed(void){gamepadActive=1;}
/* Two-screen mode took over (a second display was plugged in): let go of every touch. */
void cfPhoneReset(void){
 if(stickId>=0||thrId>=0){cfInput.circleX=cfInput.circleY=0;cfInput.throttleSet=-1;}
 if(panelId>=0||softId>=0)cfPanelTouch(AMOTION_EVENT_ACTION_UP,0,0);
 if(lookId>=0)cfInput.cstickX=cfInput.cstickY=0;
 stickId=thrId=panelId=tabId=btnId=btnDown=lookId=softId=softDown=-1;layoutValid=0;
}
static int inside(Box b,float x,float y){return x>=b.x&&y>=b.y&&x<b.x+b.w&&y<b.y+b.h;}
static int controlsShown(void){return flying&&!gamepadActive;}

static int chooseMode(int w,int h){
 if(forcedMode>=0)return forcedMode;
 float aspect=frame.w/frame.h,diag;
 if(cfPhoneAspect>0)diag=forcedDiag;
 else diag=hypotf(w/(dpiX>0?dpiX:400),h/(dpiY>0?dpiY:400));
 if(aspect<1.5f)return MODE_STACK;
 return diag<6.f?MODE_HUD:MODE_STRIP;
}
static Box fit169(Box area){float vw=fminf(area.w,area.h*16/9),vh=vw*9/16;return (Box){area.x,area.y+(area.h-vh)/2,vw,vh};}

static void layout(int w,int h,int bw,int bh){
 frame=(Box){0,0,(float)w,(float)h};
 if(cfPhoneAspect>0){float fw=w,fh=w/cfPhoneAspect;if(fh>h){fh=h;fw=h*cfPhoneAspect;}frame=(Box){(w-fw)/2,(h-fh)/2,fw,fh};}
 int m=chooseMode(w,h);if(m!=mode){mode=m;cfLog("single-screen layout: %s (%.0f x %.0f)",modeNames[m],frame.w,frame.h);}
 float pa=(float)bw/bh; /* lower-screen aspect (320 : CF_BOTTOM_H) */
 float margin=frame.h*.04f;
 thrTrack=thrZone=tab=(Box){0,0,0,0};
 for(int i=0;i<BTN_COUNT;i++)btn[i]=(Box){0,0,0,0};
 for(int i=0;i<SOFT_COUNT;i++)soft[i]=(Box){0,0,0,0};softCut=0;
 stickHintX=frame.x+frame.h*.22f;stickHintY=frame.y+frame.h*.72f;
 if(mode==MODE_STACK){
  float vh=fminf(frame.w*9/16,frame.h*.6f),vw=vh*16/9;
  view=(Box){frame.x+(frame.w-vw)/2,frame.y,vw,vh};
  float rh=frame.h-vh,ph=rh,pw=ph*pa;if(pw>frame.w*.7f){pw=frame.w*.7f;ph=pw/pa;}
  panel=(Box){frame.x+(frame.w-pw)/2,frame.y+vh+(rh-ph)/2,pw,ph};
  float side=frame.x+frame.w-(panel.x+panel.w),tw=fminf(side*.4f,frame.h*.09f);
  thrZone=(Box){panel.x+panel.w,frame.y+vh,side,rh};
  thrTrack=(Box){thrZone.x+(side-tw)/2,thrZone.y+margin,tw,fmaxf(rh-2*margin,40)};
  stickHintX=frame.x+(panel.x-frame.x)/2;stickHintY=frame.y+vh+rh/2;
  stickZone=(Box){frame.x,frame.y,frame.w*.5f,frame.h};
  stickR=fminf(frame.h*.09f,(panel.x-frame.x)*.4f);
 }else if(!flying){ /* menus (strip and HUD): the lower screen large beside the view */
  float ph=frame.h,pw=ph*pa;if(pw>frame.w*.5f){pw=frame.w*.5f;ph=pw/pa;}
  view=fit169((Box){frame.x,frame.y,frame.w-pw,frame.h});
  panel=(Box){frame.x+frame.w-pw,frame.y+(frame.h-ph)/2,pw,ph};
  stickZone=(Box){0,0,0,0};stickR=frame.h*.12f;
 }else if(mode==MODE_STRIP){
  /* tall phones (19.5:9 and up): shrink the view so the bar under it can hold GEAR / FLAPS / VIEW */
  float bmin=fmaxf(frame.h*.07f,(dpiY>0?dpiY:400)*.28f);
  float strip=fmaxf(frame.w-(frame.h-bmin)*16/9,.22f*frame.w);
  view=fit169((Box){frame.x,frame.y,frame.w-strip,frame.h});
  if(frame.h-view.h<2*bmin)view.y=frame.y; /* too little height to centre it: the whole bar goes under the view */
  panel=(Box){frame.x+frame.w-strip,frame.y,strip,strip/pa};
  stickZone=(Box){frame.x,frame.y,view.w*.5f,frame.h};stickR=frame.h*.12f;
  /* flying: cut the soft-key row (24 of the panel's 3DS rows) off the panel and stack the
     six keys under it, right of a slim throttle (two columns of three when one column is too short) */
  float cut=flying?24.f*panel.w/320:0,top=panel.y+panel.h-cut+margin*1.5f,bottom=frame.y+frame.h-margin;
  float colH=bottom-top,gap=margin*.3f,thrW=strip*.34f,minH=fmaxf(frame.h*.055f,(dpiY>0?dpiY:400)*.2f); /* about 5 mm */
  float bx=panel.x+thrW,bw=panel.x+strip-margin*.5f-bx;
  if(cut>0&&(colH-gap*(SOFT_COUNT-1))/SOFT_COUNT>=minH){ /* one column of six */
   softCut=cut;float bh=(colH-gap*(SOFT_COUNT-1))/SOFT_COUNT;
   for(int i=0;i<SOFT_COUNT;i++)soft[i]=(Box){bx,top+i*(bh+gap),bw,bh};
  }else if(cut>0&&(colH-gap*2)/3>=minH){ /* short column: two columns of three, still beside a slim throttle */
   softCut=cut;float bh=(colH-gap*2)/3,cw=(bw-gap)/2;
   for(int i=0;i<SOFT_COUNT;i++)soft[i]=(Box){bx+(i/3)*(cw+gap),top+(i%3)*(bh+gap),cw,bh};
  }else{thrW=strip;top+=cut;colH-=cut;} /* the panel keeps its own row */
  thrZone=(Box){panel.x,panel.y+panel.h-softCut,thrW,frame.y+frame.h-(panel.y+panel.h-softCut)};
  /* GEAR / FLAPS / VIEW in the bar under the 16:9 view, when it is tall enough to hit (about 7 mm) */
  float bar=frame.y+frame.h-(view.y+view.h);
  if(bar>=bmin-1){
   float bh=fminf(bar*.72f,frame.h*.11f),bgap=view.w*.025f,bw=fminf((view.w-bgap*(BTN_COUNT+1))/BTN_COUNT,bh*3.4f);
   float x0=view.x+(view.w-(bw*BTN_COUNT+bgap*(BTN_COUNT-1)))/2;
   for(int i=0;i<BTN_COUNT;i++)btn[i]=(Box){x0+i*(bw+bgap),view.y+view.h+(bar-bh)/2,bw,bh};
   stickZone.h=view.y+view.h-frame.y; /* the stick ends above the buttons */
  }
  float tw=fminf(strip*.4f,thrW*.38f);
  thrTrack=(Box){panel.x+(thrW-tw)/2,top,tw,fmaxf(colH,40)};
 }else{ /* HUD: the view fills the frame; the lower screen is a drawer from the right */
  view=fit169(frame);if(view.w<frame.w)view.x=frame.x+(frame.w-view.w)*.5f;
  float ph=frame.h,pw=ph*pa;if(pw>frame.w*.75f){pw=frame.w*.75f;ph=pw/pa;}
  panel=(Box){frame.x+frame.w-pw*drawerT,frame.y+(frame.h-ph)/2,pw,ph};
  float tw=frame.h*.09f,th=frame.h*.2f;
  tab=(Box){panel.x-tw,frame.y+frame.h*.04f,tw,th};
  float zw=frame.h*.26f,trw=frame.h*.1f;
  thrZone=(Box){frame.x+frame.w-zw,tab.y+tab.h,zw,frame.y+frame.h-(tab.y+tab.h)};
  thrTrack=(Box){frame.x+frame.w-zw*.5f-trw*.5f,tab.y+tab.h+margin,trw,fmaxf(frame.y+frame.h-margin-(tab.y+tab.h+margin),40)};
  stickZone=(Box){frame.x,frame.y,frame.w*.5f,frame.h};stickR=frame.h*.14f;
 }
 /* look crosshair: lower right of the view, left of a throttle that sits beside it (HUD) */
 lookR=stickR*.8f;{float right=view.x+view.w;
  if(thrZone.w>0&&thrZone.y<view.y+view.h&&thrZone.x<right)right=thrZone.x;
  lookHomeX=right-lookR*1.7f;lookHomeY=view.y+view.h-lookR*1.7f;}
 /* keep the throttle handle (centred on the ends at 0 and 100 %) inside the frame */
 if(thrTrack.h>0){float k=frame.h*.025f;thrTrack.y+=k;thrTrack.h=fmaxf(thrTrack.h-2*k,40);}
 panelScale=panel.w/320;layoutValid=1;
}

/* ------------------------------------------------------------------ drawing */
static GLuint prog,textProg,fontTex;static GLint uRect,uScreen,uRadius,uRing,uColor,tRect,tScreen,tUv,tColor;
static const char *vs="#version 300 es\nuniform vec4 uRect;uniform vec2 uScreen;out vec2 vPix;\n"
 "void main(){vec2 c=vec2(float(gl_VertexID&1),float(gl_VertexID>>1));vec2 p=mix(uRect.xy,uRect.zw,c);vPix=p;gl_Position=vec4(p/uScreen*2.-1.,0.,1.);}\n";
static const char *fs="#version 300 es\nprecision highp float;uniform vec4 uRect;uniform float uRadius,uRing;uniform vec4 uColor;in vec2 vPix;out vec4 o;\n"
 "void main(){vec2 c=(uRect.xy+uRect.zw)*.5,h=(uRect.zw-uRect.xy)*.5;vec2 q=abs(vPix-c)-h+uRadius;\n"
 "float d=length(max(q,0.))+min(max(q.x,q.y),0.)-uRadius;\n"
 "float a=uRing>0.?1.-smoothstep(uRing*.5-1.,uRing*.5+1.,abs(d+uRing*.5)):1.-smoothstep(-1.,1.,d);o=vec4(uColor.rgb,uColor.a*a);}\n";
/* text: one glyph cell per draw; uUv = atlas rectangle (u0, v0 top, u1, v1 bottom) */
static const char *tvs="#version 300 es\nuniform vec4 uRect,uUv;uniform vec2 uScreen;out vec2 vUv;\n"
 "void main(){vec2 c=vec2(float(gl_VertexID&1),float(gl_VertexID>>1));vec2 p=mix(uRect.xy,uRect.zw,c);vUv=mix(uUv.xw,uUv.zy,c);gl_Position=vec4(p/uScreen*2.-1.,0.,1.);}\n";
static const char *tfs="#version 300 es\nprecision highp float;uniform sampler2D uTex;uniform vec4 uColor;in vec2 vUv;out vec4 o;\n"
 "void main(){o=vec4(uColor.rgb,uColor.a*texture(uTex,vUv).r);}\n";
static GLuint shader(GLenum t,const char *src){GLuint s=glCreateShader(t);glShaderSource(s,1,&src,NULL);glCompileShader(s);GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
 if(!ok){char log[512];glGetShaderInfoLog(s,512,NULL,log);cfLog("touch shader: %s",log);glDeleteShader(s);return 0;}return s;}
static GLuint linkProgram(const char *v0,const char *f0){
 GLuint v=shader(GL_VERTEX_SHADER,v0),f=shader(GL_FRAGMENT_SHADER,f0);if(!v||!f)return 0;
 GLuint p=glCreateProgram();glAttachShader(p,v);glAttachShader(p,f);glLinkProgram(p);glDeleteShader(v);glDeleteShader(f);
 GLint ok=0;glGetProgramiv(p,GL_LINK_STATUS,&ok);if(!ok){char log[512];glGetProgramInfoLog(p,512,NULL,log);cfLog("touch program: %s",log);glDeleteProgram(p);return 0;}return p;
}
static int ensureProgram(void){
 static int failed;if(prog)return 1;if(failed)return 0;prog=linkProgram(vs,fs);if(!prog){failed=1;return 0;}
 uRect=glGetUniformLocation(prog,"uRect");uScreen=glGetUniformLocation(prog,"uScreen");uRadius=glGetUniformLocation(prog,"uRadius");
 uRing=glGetUniformLocation(prog,"uRing");uColor=glGetUniformLocation(prog,"uColor");
 if(cfFontAtlas&&(textProg=linkProgram(tvs,tfs))){
  tRect=glGetUniformLocation(textProg,"uRect");tScreen=glGetUniformLocation(textProg,"uScreen");tUv=glGetUniformLocation(textProg,"uUv");tColor=glGetUniformLocation(textProg,"uColor");
  glGenTextures(1,&fontTex);glBindTexture(GL_TEXTURE_2D,fontTex);glPixelStorei(GL_UNPACK_ALIGNMENT,1);
  glTexImage2D(GL_TEXTURE_2D,0,GL_R8,cfFontW,cfFontH,0,GL_RED,GL_UNSIGNED_BYTE,cfFontAtlas);glPixelStorei(GL_UNPACK_ALIGNMENT,4);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
  glUseProgram(textProg);glUniform1i(glGetUniformLocation(textProg,"uTex"),0);
 }
 return 1;
}
static int surfW,surfH;
/* Rounded box (radius r; ring>0: outline of that width), top-left coordinates. */
static void shape(float x,float y,float w,float h,float r,float ring,float cr,float cg,float cb,float ca){
 glUseProgram(prog);float y0=surfH-(y+h),y1=surfH-y;glUniform4f(uRect,x,y0,x+w,y1);glUniform1f(uRadius,fminf(r,fminf(w,h)*.5f));glUniform1f(uRing,ring);glUniform4f(uColor,cr,cg,cb,ca);
 glDrawArrays(GL_TRIANGLE_STRIP,0,4);
}
static void circle(float cx,float cy,float r,float ring,float cr,float cg,float cb,float ca){shape(cx-r,cy-r,2*r,2*r,r,ring,cr,cg,cb,ca);}
/* Text width in pixels at cap height cap. */
static float textWidth(const char *s,float cap){
 if(!textProg)return 0;float k=cap/cfFontMeta[3],w=0;
 for(;*s;s++){int i=(unsigned char)*s-32;if(i<0||i>95)i=0;w+=cfFontMeta[6+i]*k;}return w;
}
/* Text with its baseline at y; align 0 left, 1 right. */
static void text(float x,float y,float cap,int align,const char *s,float cr,float cg,float cb,float ca){
 if(!textProg)return;float k=cap/cfFontMeta[3],cw=cfFontMeta[0],ch=cfFontMeta[1],base=cfFontMeta[2],pad=cfFontMeta[5];int cols=(int)cfFontMeta[4];
 if(align)x-=textWidth(s,cap);
 glUseProgram(textProg);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,fontTex);glUniform2f(tScreen,(float)surfW,(float)surfH);glUniform4f(tColor,cr,cg,cb,ca);
 for(;*s;s++){
  int i=(unsigned char)*s-32;if(i<0||i>95)i=0;
  if(i){float gx=x-pad*k,gy=y-base*k,u0=(i%cols)*cw/cfFontW,v0=(i/cols)*ch/cfFontH;
   glUniform4f(tRect,gx,surfH-(gy+ch*k),gx+cw*k,surfH-gy);glUniform4f(tUv,u0,v0,u0+cw/cfFontW,v0+ch/cfFontH);glDrawArrays(GL_TRIANGLE_STRIP,0,4);}
  x+=cfFontMeta[6+i]*k;
 }
}
/* One HUD readout: small label above a large value, on a dark plate. */
static void readout(float x,float y,int align,const char *label,const char *value){
 float cap=frame.h*.05f,lc=cap*.5f,pad=cap*.45f;
 float w=fmaxf(textWidth(value,cap),textWidth(label,lc))+2*pad,h=cap+lc+pad*2.6f;
 float bx=align?x-w:x;
 shape(bx,y,w,h,pad,0,0,0,0,.45f);
 text(align?x-pad:x+pad,y+pad+lc,lc,align,label,.75f,.9f,1,.9f);
 text(align?x-pad:x+pad,y+pad*1.8f+lc+cap,cap,align,value,1,1,1,.95f);
}
static void drawHud(void){
 if(mode!=MODE_HUD||!flying||!textProg)return;
 /* below the game's own title and status lines at the top of the view; fixed while the drawer moves */
 char v[32];float m=frame.h*.03f,top=view.y+view.h*.2f;
 snprintf(v,sizeof(v),"%.0f",fmaxf(cfInput.hudIas,0));readout(view.x+m,top,0,"IAS KT",v);
 snprintf(v,sizeof(v),"%03.0f\x7f",fmodf(roundf(cfInput.hudHeading)+360,360));
 float cap=frame.h*.05f,w=textWidth(v,cap)+cap*.9f;readout(view.x+view.w*.5f-w*.5f,top,0,"HDG",v);
 float right=fminf(view.x+view.w,frame.x+frame.w-tab.w)-m;
 snprintf(v,sizeof(v),"%.0f",roundf(cfInput.hudAltitude/10)*10);readout(right,top,1,"ALT FT",v);
 float vs=roundf(cfInput.hudVerticalSpeed/50)*50;snprintf(v,sizeof(v),"%+.0f",vs==0?0.f:vs);
 readout(right,top+frame.h*.15f,1,"VS FPM",v);
}
static void drawControls(void){
 float line=fmaxf(2,frame.h*.005f);
 if(!controlsShown())return;
 /* stick: base ring and knob where the thumb is; a faint hint when idle */
 if(stickId>=0){
  circle(stickAx,stickAy,stickR,0,0,0,0,.25f);circle(stickAx,stickAy,stickR,line,1,1,1,.7f);
  circle(stickX,stickY,stickR*.42f,0,1,1,1,.55f);
 }else{circle(stickHintX,stickHintY,stickR,line,1,1,1,.25f);circle(stickHintX,stickHintY,stickR*.42f,0,1,1,1,.18f);}
 /* throttle: track, fill to the current throttle, handle */
 if(thrTrack.h>0){
  Box t=thrTrack;float v=cfInput.throttleNow<0?0:cfInput.throttleNow>1?1:cfInput.throttleNow;float r=t.w*.25f;
  shape(t.x,t.y,t.w,t.h,r,0,0,0,0,.45f);
  float fh=t.h*v;if(fh>1)shape(t.x,t.y+t.h-fh,t.w,fh,r,0,.15f,.75f,.3f,thrId>=0?.85f:.6f);
  shape(t.x,t.y,t.w,t.h,r,line,1,1,1,.7f);
  for(int i=1;i<4;i++)shape(t.x+t.w*.15f,t.y+t.h*i/4-line*.5f,t.w*.7f,line,0,0,1,1,1,.35f);
  float hy=t.y+t.h*(1-v),hh=fmaxf(t.w*.32f,frame.h*.035f),hw=fmaxf(t.w*1.36f,fminf(thrZone.w*.8f,frame.h*.09f));
  shape(t.x+t.w*.5f-hw*.5f,hy-hh*.5f,hw,hh,hh*.3f,0,.95f,.95f,.95f,.9f);
 }
}
static void drawLook(void){
 if(!controlsShown()||lookR<=0)return;float line=fmaxf(2,frame.h*.004f),a=lookId>=0?.85f:.45f,r=lookR*.55f;
 if(lookId>=0){circle(lookHomeX,lookHomeY,lookR,0,0,0,0,.25f);circle(lookHomeX,lookHomeY,lookR,line,1,1,1,.6f);}
 float cx=lookId>=0?lookX:lookHomeX,cy=lookId>=0?lookY:lookHomeY;
 circle(cx,cy,r,0,0,0,0,.3f);circle(cx,cy,r,line,1,1,1,a); /* crosshair: ring, four ticks, centre dot */
 shape(cx-r*1.35f,cy-line*.5f,r*.75f,line,0,0,1,1,1,a);shape(cx+r*.6f,cy-line*.5f,r*.75f,line,0,0,1,1,1,a);
 shape(cx-line*.5f,cy-r*1.35f,line,r*.75f,0,0,1,1,1,a);shape(cx-line*.5f,cy+r*.6f,line,r*.75f,0,0,1,1,1,a);
 circle(cx,cy,line*1.2f,0,1,1,1,a);
}
/* GEAR / FLAPS / VIEW above the view: a label over the current state. */
static void drawButtons(void){
 if(!flying||btn[0].w<=0||!textProg)return;float line=fmaxf(2,frame.h*.004f);
 char state[3][24];const char *labels[BTN_COUNT]={"GEAR","FLAPS","VIEW"};
 int g=cfInput.hudGear;snprintf(state[0],24,"%s",g<0?"FIXED":g==2?"MOVING":g?"DOWN":"UP");
 snprintf(state[1],24,"%s",cfInput.hudFlaps[0]?cfInput.hudFlaps:"0");
 snprintf(state[2],24,"%s",cfInput.hudExterior?"OUTSIDE":"COCKPIT");
 for(int i=0;i<BTN_COUNT;i++){Box b=btn[i];int pressed=btnDown==i;float dim=i==BTN_GEAR&&g<0?.45f:1;
  float s=fminf(b.h,b.w*.42f),rad=s*.22f; /* text and corners from the shorter side (tall buttons in the column) */
  shape(b.x,b.y,b.w,b.h,rad,0,pressed?.25f:.1f,pressed?.45f:.14f,pressed?.6f:.18f,.92f);
  shape(b.x,b.y,b.w,b.h,rad,line,1,1,1,(pressed?.95f:.55f)*dim);
  float cap=s*.2f,big=s*.3f,cx=b.x+b.w/2,my=b.y+b.h/2;
  text(cx-textWidth(labels[i],cap)/2,my-s*.12f,cap,0,labels[i],.7f,.88f,1,.9f*dim);
  float gr=i==BTN_GEAR&&g==1?.3f:1,gg=1,gb=i==BTN_GEAR&&g==1?.45f:1; /* gear down: green, like the PFD */
  if(i==BTN_GEAR&&g==2){gr=1;gg=.8f;gb=.2f;}
  text(cx-textWidth(state[i],big)/2,my+s*.3f,big,0,state[i],gr,gg,gb,.95f*dim);
 }
}
/* The panel's soft keys, cut off the panel (STRIP): AP (green when on; PFD while the AP page is open) ... FLAPS. */
static void drawSoft(void){
 if(!flying||soft[0].w<=0||!textProg)return;float line=fmaxf(2,frame.h*.004f);
 const char *names[SOFT_COUNT]={cfInput.hudApOpen?"PFD":"AP","AIRPORT","WEATHER","VIEW","MENU","FLAPS"};
 for(int i=0;i<SOFT_COUNT;i++){Box b=soft[i];int pressed=softDown==i,on=i==0&&cfInput.hudApOn;
  shape(b.x,b.y,b.w,b.h,b.h*.2f,0,pressed?.25f:.1f,pressed?.45f:.14f,pressed?.6f:.18f,.92f);
  shape(b.x,b.y,b.w,b.h,b.h*.2f,line,on?.3f:1,1,on?.45f:1,pressed?.95f:on?.9f:.55f);
  float sz=fminf(b.h*.36f,b.w*.13f);
  text(b.x+(b.w-textWidth(names[i],sz))/2,b.y+b.h*.5f+sz*.36f,sz,0,names[i],on?.3f:1,1,on?.45f:1,.95f);
 }
}
/* The drawer tab (HUD layout): a handle with a chevron pointing the way it will move. */
static void drawTab(void){
 if(tab.w<=0)return;float line=fmaxf(2,frame.h*.005f);
 shape(tab.x,tab.y,tab.w*1.4f,tab.h,tab.w*.35f,0,0,0,0,.55f);
 shape(tab.x,tab.y,tab.w*1.4f,tab.h,tab.w*.35f,line,1,1,1,tabId>=0?.9f:.6f);
 float cx=tab.x+tab.w*.5f,cy=tab.y+tab.h*.5f,s=tab.w*.22f,d=drawerOpen?1:-1;
 for(int i=-1;i<=1;i+=2){ /* chevron from small dots */
  for(int k=0;k<=4;k++){float t=k/4.f;circle(cx-d*s*.5f+d*s*t,cy+i*s*(1-t)*1.2f,line*.9f,0,1,1,1,.85f);}
 }
}
typedef struct {GLint prog,vao,srcRgb,dstRgb,srcA,dstA,tex,active,eqRgb,eqA;GLboolean blend,depth,cull,scis,stencil,mask[4];} GlState;
static void saveState(GlState *g){
 g->blend=glIsEnabled(GL_BLEND);g->depth=glIsEnabled(GL_DEPTH_TEST);g->cull=glIsEnabled(GL_CULL_FACE);g->scis=glIsEnabled(GL_SCISSOR_TEST);
 g->stencil=glIsEnabled(GL_STENCIL_TEST);glGetBooleanv(GL_COLOR_WRITEMASK,g->mask);glGetIntegerv(GL_BLEND_EQUATION_RGB,&g->eqRgb);glGetIntegerv(GL_BLEND_EQUATION_ALPHA,&g->eqA);
 glGetIntegerv(GL_CURRENT_PROGRAM,&g->prog);glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&g->vao);glGetIntegerv(GL_ACTIVE_TEXTURE,&g->active);
 glActiveTexture(GL_TEXTURE0);glGetIntegerv(GL_TEXTURE_BINDING_2D,&g->tex);
 glGetIntegerv(GL_BLEND_SRC_RGB,&g->srcRgb);glGetIntegerv(GL_BLEND_DST_RGB,&g->dstRgb);glGetIntegerv(GL_BLEND_SRC_ALPHA,&g->srcA);glGetIntegerv(GL_BLEND_DST_ALPHA,&g->dstA);
}
static void restoreState(const GlState *g){
 glUseProgram(g->prog);glBindVertexArray(g->vao);glBindTexture(GL_TEXTURE_2D,g->tex);glActiveTexture(g->active);glBlendFuncSeparate(g->srcRgb,g->dstRgb,g->srcA,g->dstA);
 if(!g->blend)glDisable(GL_BLEND);if(g->depth)glEnable(GL_DEPTH_TEST);if(g->cull)glEnable(GL_CULL_FACE);if(g->scis)glEnable(GL_SCISSOR_TEST);
 if(g->stencil)glEnable(GL_STENCIL_TEST);glColorMask(g->mask[0],g->mask[1],g->mask[2],g->mask[3]);glBlendEquationSeparate(g->eqRgb,g->eqA);
}
static void beginOverlay(int w,int h){
 /* the game leaves its own state behind (stencil test, colour mask, blend equation) */
 glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);glViewport(0,0,w,h);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);
 glColorMask(1,1,1,1);glEnable(GL_BLEND);glBlendEquation(GL_FUNC_ADD);
 glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ZERO,GL_ONE);
 glBindVertexArray(0);glUseProgram(prog);glUniform2f(uScreen,(float)w,(float)h);surfW=w;surfH=h;
}

static void blit(GLuint fbo,int sw,int sh,Box d,int surfaceH){
 glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
 int x0=(int)d.x,x1=(int)(d.x+d.w),y0=surfaceH-(int)(d.y+d.h),y1=surfaceH-(int)d.y;
 glBlitFramebuffer(0,0,sw,sh,x0,y0,x1,y1,GL_COLOR_BUFFER_BIT,GL_LINEAR);
}
/* Same, leaving out the bottom fromRow rows of the source (GL rows count from the bottom). */
static void blitRows(GLuint fbo,int sw,int sh,int fromRow,Box d,int surfaceH){
 glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
 int x0=(int)d.x,x1=(int)(d.x+d.w),y0=surfaceH-(int)(d.y+d.h),y1=surfaceH-(int)d.y;
 glBlitFramebuffer(0,fromRow,sw,sh,x0,y0,x1,y1,GL_COLOR_BUFFER_BIT,GL_LINEAR);
}
/* Draws the whole single-screen frame on the bound default framebuffer (already cleared). */
void cfPhonePresent(int w,int h,unsigned topFbo,int tw,int th,unsigned bottomFbo,int bw,int bh){
 /* the game counts flight frames (main.c); a few presents without one = menus */
 if(cfInput.flightFrame!=lastFlightFrame){lastFlightFrame=cfInput.flightFrame;idleFrames=0;if(!flying)drawerOpen=0;flying=1;}
 else if(++idleFrames>3)flying=0;
 if(!flying){if(lookId>=0)cfInput.cstickX=cfInput.cstickY=0;stickId=thrId=lookId=-1;cfInput.circleX=cfInput.circleY=0;cfInput.throttleSet=-1;}
 {static int lastState=-1;int st=flying|gamepadActive<<1;if(st!=lastState){cfLog("touch controls: %s, %s",flying?"flying":"menus",gamepadActive?"hidden (gamepad used)":"shown");lastState=st;}}
 /* drawer: slides in about 0.15 s; fully open in menus */
 float target=(!flying||drawerOpen)?1.f:0.f;drawerT+=(target-drawerT)*.35f;if(fabsf(target-drawerT)<.01f)drawerT=target;
 if(mode==MODE_HUD&&flying&&drawerT<.99f&&panelId>=0){cfPanelTouch(AMOTION_EVENT_ACTION_UP,0,0);panelId=-1;}
 layout(w,h,bw,bh);
 if(topFbo){float s=fminf(view.w/tw,view.h/th);Box d={view.x+(view.w-tw*s)/2,view.y+(view.h-th*s)/2,tw*s,th*s};blit(topFbo,tw,th,d,h);}
 GlState g;int overlay=ensureProgram();
 if(overlay){saveState(&g);beginOverlay(w,h);drawHud();drawControls();drawButtons();drawSoft();drawLook();}
 int panelShown=!(mode==MODE_HUD&&flying)||drawerT>.01f;
 if(bottomFbo&&panelShown){
  if(softCut>0){Box d=panel;d.h-=softCut;int cutRows=(int)(bh*softCut/panel.h);blitRows(bottomFbo,bw,bh,cutRows,d,h);}
  else blit(bottomFbo,bw,bh,panel,h);
  if(overlay&&mode==MODE_HUD&&flying){beginOverlay(w,h);shape(panel.x-2,panel.y,2,panel.h,0,0,1,1,1,.5f);}
 }
 if(overlay){if(mode==MODE_HUD&&flying){beginOverlay(w,h);drawTab();}restoreState(&g);}
}

/* ------------------------------------------------------------------ touch */
static void stickMove(float x,float y){
 float dx=(x-stickAx)/stickR,dy=(y-stickAy)/stickR,l=sqrtf(dx*dx+dy*dy);if(l>1){dx/=l;dy/=l;}
 stickX=stickAx+dx*stickR;stickY=stickAy+dy*stickR;cfInput.circleX=dx;cfInput.circleY=-dy;
}
static double nowSeconds(void){struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);return ts.tv_sec+ts.tv_nsec*1e-9;}
static void lookMove(float x,float y){
 float dx=(x-lookHomeX)/lookR,dy=(y-lookHomeY)/lookR,l=sqrtf(dx*dx+dy*dy);if(l>1){dx/=l;dy/=l;}
 lookX=lookHomeX+dx*lookR;lookY=lookHomeY+dy*lookR;if(l>.25f)lookMoved=1;
 cfInput.cstickX=dx;cfInput.cstickY=-dy;
}
static void throttleAt(float y){float v=1-(y-thrTrack.y)/thrTrack.h;cfInput.throttleSet=v<0?0:v>1?1:v;}
static int panelTouchable(void){return !(mode==MODE_HUD&&flying)||drawerT>.99f;}
static void down(int id,float x,float y){
 if(mode==MODE_HUD&&flying&&tabId<0){Box t=tab;t.x-=t.w*.4f;t.w*=1.8f;t.h*=1.2f;if(inside(t,x,y)){tabId=id;return;}}
 if(panelId<0&&panelTouchable()&&inside(panel,x,y)&&y<panel.y+panel.h-softCut){panelId=id;cfPanelTouch(AMOTION_EVENT_ACTION_DOWN,(x-panel.x)/panelScale,(y-panel.y)/panelScale);return;}
 if(!flying)return;
 if(btnId<0)for(int i=0;i<BTN_COUNT;i++)if(btn[i].w>0&&inside(btn[i],x,y)){btnId=id;btnDown=i;return;}
 if(softId<0&&panelId<0)for(int i=0;i<SOFT_COUNT;i++)if(soft[i].w>0&&inside(soft[i],x,y)){ /* a touch in the middle of that key on the panel */
  softId=id;softDown=i;cfPanelTouch(AMOTION_EVENT_ACTION_DOWN,(i+.5f)*320/SOFT_COUNT,panel.h/panelScale-12);return;}
 if(mode==MODE_HUD&&drawerT>.01f&&x>=panel.x)return; /* on the drawer */
 if(thrId<0&&thrTrack.h>0&&inside(thrZone,x,y)){gamepadActive=0;thrId=id;throttleAt(y);return;}
 if(lookId<0&&lookR>0&&hypotf(x-lookHomeX,y-lookHomeY)<lookR*1.3f){gamepadActive=0;lookId=id;lookMoved=0;lookStart=nowSeconds();lookMove(x,y);return;}
 if(stickId<0&&inside(stickZone,x,y)){gamepadActive=0;stickId=id;stickAx=x;stickAy=y;stickMove(x,y);return;}
 if(inside(view,x,y))gamepadActive=0;
}
static void move(int id,float x,float y){
 if(id==panelId)cfPanelTouch(AMOTION_EVENT_ACTION_MOVE,(x-panel.x)/panelScale,(y-panel.y)/panelScale);
 else if(id==thrId)throttleAt(y);
 else if(id==stickId)stickMove(x,y);
 else if(id==lookId)lookMove(x,y);
}
static void up(int id,float x,float y){
 if(id<0)return;
 if(id==btnId){btnId=-1;int i=btnDown;btnDown=-1; /* pressed when let go on the same button */
  if(i>=0&&flying&&inside(btn[i],x,y))cfInput.pressed|=btnKeys[i];}
 if(id==tabId){tabId=-1;Box t=tab;t.x-=t.w*.4f;t.w*=1.8f;t.h*=1.2f;if(inside(t,x,y))drawerOpen=!drawerOpen;}
 if(id==panelId){panelId=-1;cfPanelTouch(AMOTION_EVENT_ACTION_UP,0,0);}
 if(id==softId){softId=softDown=-1;cfPanelTouch(AMOTION_EVENT_ACTION_UP,0,0);}
 if(id==thrId){thrId=-1;cfInput.throttleSet=-1;}
 if(id==stickId){stickId=-1;cfInput.circleX=cfInput.circleY=0;}
 if(id==lookId){lookId=-1;cfInput.cstickX=cfInput.cstickY=0;
  if(!lookMoved&&nowSeconds()-lookStart<.35f&&x>-1e8f)cfInput.viewReset=1;} /* quick tap: centre the view */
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
  case AMOTION_EVENT_ACTION_UP:case AMOTION_EVENT_ACTION_POINTER_UP:up(AMotionEvent_getPointerId(e,idx),AMotionEvent_getX(e,idx),AMotionEvent_getY(e,idx));break;
  case AMOTION_EVENT_ACTION_CANCEL:up(btnId,-1e9f,-1e9f);up(tabId,-1e9f,-1e9f);up(panelId,0,0);up(softId,0,0);up(thrId,0,0);up(stickId,0,0);up(lookId,-1e9f,-1e9f);break;
 }
 return 1;
}
