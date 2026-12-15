/* Cockpit glass for the Thor build: PFD and MFD in the style of an integrated
   flight deck. See include/glass_display.h. Screen units: 480 high, width
   from the panel aspect; y grows downwards (citro2d). */
#ifdef CF_ANDROID
#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "glass_display.h"
#include "instruments.h"
#include "terrain.h"
#include "f16_aero.h"
#include "platform.h"
#include "daylight.h"
#include "cf_quality.h" /* glass pixel scale, MSAA and redraw rate per graphics level */
#define PI 3.14159265359f
#define H 480.f

static C3D_RenderTarget *targets[GLASS_COUNT];static int targetW[GLASS_COUNT];
static int targetStyle=-1,failed;
static float targetScale[GLASS_COUNT]; /* image pixels per unit when made (quality: 2 on High, 0.75 on Very low) */
/* Seconds since the last redraw passes 1/glassHz (0: every frame). */
static int glassDue(double *last){float hz=cfQuality()->glassHz;if(hz<=0)return 1;double t=osGetTime()/1000.0;if(t-*last<1/hz&&t>=*last)return 0;*last=t;return 1;}
static C2D_TextBuf texts;
static ApPanel ap;static int apValid;
void glassSetAutopilot(const ApPanel *panel){if(panel){ap=*panel;apValid=1;}}

float glassAspect(int style){
 switch(style){case 1:return 16.f/10;case 2:case 3:return 1.f;case 4:return 1.f;default:return 4.f/3;}
}

/* ------------------------------------------------------------ drawing kit */
static u32 rgba(int r,int g,int b,int a){return C2D_Color32(r,g,b,a);}
#define WHITE rgba(240,242,244,255)
#define BLACK rgba(0,0,0,255)
#define CYAN rgba(0,220,240,255)
#define MAGENTA rgba(236,64,236,255)
#define GREEN rgba(40,220,70,255)
#define YELLOW rgba(250,220,40,255)
#define RED rgba(236,40,36,255)
#define GRAY rgba(150,154,160,255)
#define PANEL rgba(28,30,36,205)
static void rect(float x,float y,float w,float h,u32 c){C2D_DrawRectSolid(x,y,0,w,h,c);}
static void line(float x0,float y0,float x1,float y1,float t,u32 c){C2D_DrawLine(x0,y0,c,x1,y1,c,t,0);}
static void tri(float x0,float y0,float x1,float y1,float x2,float y2,u32 c){C2D_DrawTriangle(x0,y0,c,x1,y1,c,x2,y2,c,0);}
static void frame(float x,float y,float w,float h,float t,u32 c){line(x,y,x+w,y,t,c);line(x+w,y,x+w,y+h,t,c);line(x+w,y+h,x,y+h,t,c);line(x,y+h,x,y,t,c);}
static void circle(float cx,float cy,float r,float t,u32 c){
 for(int i=0;i<48;i++){float a=i*2*PI/48,b=(i+1)*2*PI/48;line(cx+r*cosf(a),cy+r*sinf(a),cx+r*cosf(b),cy+r*sinf(b),t,c);}
}
static void disc(float cx,float cy,float r,u32 c){
 for(int i=0;i<32;i++){float a=i*2*PI/32,b=(i+1)*2*PI/32;tri(cx,cy,cx+r*cosf(a),cy+r*sinf(a),cx+r*cosf(b),cy+r*sinf(b),c);}
}
/* align: 0 left, 1 centre, 2 right; y is the text's vertical centre. */
static void text(float x,float y,float scale,u32 c,int align,const char *fmt,...){
 char s[96];va_list ap_;va_start(ap_,fmt);vsnprintf(s,sizeof(s),fmt,ap_);va_end(ap_);
 C2D_Text t;C2D_TextParse(&t,texts,s);
 C2D_DrawText(&t,C2D_WithColor|(align==1?C2D_AlignCenter:align==2?C2D_AlignRight:0),x,y-14.5f*scale,0,scale,scale,c);
}
static float wrap360(float d){d=fmodf(d,360);return d<0?d+360:d;}
static float wrap180(float d){d=wrap360(d);return d>180?d-360:d;}

/* ------------------------------------------------------------------- PFD */
static float trendIas,trendAlt,lastIas,lastAlt;static u64 lastTrendMs;
static void updateTrends(const Flight *s,float altitude){
 u64 now=osGetTime();float dt=lastTrendMs?(now-lastTrendMs)/1000.f:0;
 if(lastTrendMs&&dt<.008f)return; /* the PFD may be drawn twice in one frame */
 lastTrendMs=now;
 if(dt>0&&dt<.5f){
  float k=fminf(1,dt/1.2f); /* ~1 s smoothing, shown as a 6 s prediction */
  trendIas+=((s->ias-lastIas)/dt*6-trendIas)*k;trendAlt+=((altitude-lastAlt)/dt*6-trendAlt)*k;
 }
 lastIas=s->ias;lastAlt=altitude;
}
static void attitude(const Flight *s,float W,float cx,float cy){
 float cr=cosf(s->roll),sr=sinf(s->roll),ppd=7.5f,o=s->pitch*180/PI*ppd;
 /* Horizon through (cx + o sr, cy + o cr), along (cr, -sr); ground on +(sr, cr). */
 float hx=cx+o*sr,hy=cy+o*cr,ux=cr,uy=-sr,nx=sr,ny=cr,L=2000;
 rect(0,0,W,H,rgba(36,98,206,255));
 float ax=hx-ux*L,ay=hy-uy*L,bx=hx+ux*L,by=hy+uy*L;
 tri(ax,ay,bx,by,bx+nx*L,by+ny*L,rgba(132,84,38,255));tri(ax,ay,bx+nx*L,by+ny*L,ax+nx*L,ay+ny*L,rgba(132,84,38,255));
 line(ax,ay,bx,by,2.2f,WHITE);
 /* Pitch ladder, clipped to a circle around the aircraft symbol. */
 for(int k=-36;k<=36;k++){
  if(!k)continue;float deg=k*2.5f,d=o-deg*ppd,px=cx+d*sr,py=cy+d*cr;
  if(hypotf(px-cx,py-cy)>125)continue;
  float half=k%4==0?45:k%2==0?24:12;
  line(px-ux*half,py-uy*half,px+ux*half,py+uy*half,1.6f,WHITE);
  if(k%4==0){text(px-ux*(half+16),py-uy*(half+16),.48f,WHITE,1,"%d",abs((int)deg));text(px+ux*(half+16),py+uy*(half+16),.48f,WHITE,1,"%d",abs((int)deg));}
 }
 /* Roll scale rotates with the horizon; fixed pointer at the top. */
 float R=150;
 for(int i=0;i<11;i++){
  static const int marks[11]={-60,-45,-30,-20,-10,0,10,20,30,45,60};
  float a=(marks[i])*PI/180-s->roll,len=abs(marks[i])%30==0?18:abs(marks[i])==45?14:10;
  float sx=sinf(a),sy=-cosf(a);
  if(!marks[i])tri(cx+sx*R,cy+sy*R,cx+sinf(a-.045f)*(R+16),cy-cosf(a-.045f)*(R+16),cx+sinf(a+.045f)*(R+16),cy-cosf(a+.045f)*(R+16),WHITE);
  else line(cx+sx*R,cy+sy*R,cx+sx*(R+len),cy+sy*(R+len),2,WHITE);
 }
 for(int i=0;i<24;i++){float a=(-60+i*5)*PI/180-s->roll,b=(-55+i*5)*PI/180-s->roll;line(cx+sinf(a)*R,cy-cosf(a)*R,cx+sinf(b)*R,cy-cosf(b)*R,1.6f,WHITE);}
 tri(cx,cy-R+2,cx-10,cy-R+18,cx+10,cy-R+18,WHITE);
 PfdData d=readPfd(s);float slip=d.slip*22;
 rect(cx-10+slip,cy-R+21,20,5,WHITE);
 /* Aircraft symbol: yellow chevron with dark edges. */
 tri(cx,cy,cx-86,cy+34,cx-40,cy+34,BLACK);tri(cx,cy,cx+86,cy+34,cx+40,cy+34,BLACK);
 tri(cx,cy+2,cx-80,cy+31,cx-42,cy+31,YELLOW);tri(cx,cy+2,cx+80,cy+31,cx+42,cy+31,YELLOW);
 rect(cx-150,cy-3,40,6,BLACK);rect(cx+110,cy-3,40,6,BLACK);rect(cx-149,cy-2,38,4,YELLOW);rect(cx+111,cy-2,38,4,YELLOW);
}
static void speedTape(const Flight *s,float x,float cy,float trend){
 const Aircraft *a=&aircraft[s->aircraft];float top=cy-135,h=270,w=78,ppk=4;
 rect(x,top,w,h,PANEL);
 float ias=fmaxf(s->ias,0),stall=stallSpeedCAS(s,0),limit=pfdAirspeedLimit(s);
 /* Colour bands on the right edge. */
 for(float y=top;y<top+h;y+=2){
  float v=ias+(cy-y)/ppk;u32 c=0;
  if(v<20)continue;
  if(v<stall)c=RED;else if(a->vno>0&&v>a->vno)c=YELLOW;else c=GREEN;
  if(v>limit)c=(((int)((y-top)/6))&1)?RED:WHITE;
  rect(x+w-8,y,8,2,c);
  if(a->flapArc[1]>0&&v>=a->flapArc[0]&&v<=a->flapArc[1])rect(x+w-14,y,5,2,WHITE);
 }
 int base=(int)floorf(ias/5)*5;
 for(int v=base-40;v<=base+40;v+=5){
  float y=cy-(v-ias)*ppk;if(v<20||y<top+4||y>top+h-4)continue;
  line(x+w-22,y,x+w-8,y,v%10?1.4f:2,WHITE);
  if(v%10==0&&fabsf(y-cy)>22)text(x+w-26,y,.56f,WHITE,2,"%d",v);
 }
 if(fabsf(trend)>1)rect(x+w-5,trend>0?cy-trend*ppk:cy,4,fabsf(trend)*ppk,MAGENTA);
 /* Readout with pointer. */
 rect(x+2,cy-20,w-14,40,BLACK);tri(x+w-12,cy-20,x+w,cy,x+w-12,cy+20,BLACK);
 frame(x+2,cy-20,w-14,40,1.5f,WHITE);
 text(x+w-16,cy,.9f,ias>limit?RED:WHITE,2,"%d",(int)roundf(ias));
 PfdData d=readPfd(s);
 rect(x,top+h,w,26,BLACK);text(x+w/2,top+h+13,.5f,WHITE,1,"TAS %dKT",(int)roundf(d.tas));
}
static void altitudeTape(const Flight *s,float x,float cy,float altitude,float trend,float verticalSpeed){
 float top=cy-135,h=270,w=86,ppf=.4f;
 rect(x,top,w,h,PANEL);
 int base=(int)floorf(altitude/20)*20;
 for(int v=base-360;v<=base+360;v+=20){
  float y=cy-(v-altitude)*ppf;if(y<top+4||y>top+h-4)continue;
  int major=v%100==0;line(x,y,x+(major?14:7),y,major?2:1.2f,WHITE);
  if(major&&fabsf(y-cy)>22)text(x+18,y,.56f,WHITE,0,"%d",v);
 }
 if(fabsf(trend)>10)rect(x,trend>0?cy-trend*ppf:cy,4,fminf(fabsf(trend)*ppf,130),MAGENTA);
 /* Selected altitude (autopilot ALT target) above the tape and as a bug. */
 if(apValid&&ap.ap&&ap.alt){
  float sel=ap.altitude*3.2808399f,y=cy-(sel-altitude)*ppf;
  if(y>top&&y<top+h){rect(x,y-9,7,18,CYAN);}
  rect(x,top-30,w,28,BLACK);text(x+w/2,top-16,.62f,CYAN,1,"%d",(int)(roundf(sel/10)*10));
 }
 tri(x-12,cy,x,cy-20,x,cy+20,BLACK);rect(x,cy-20,w,40,BLACK);frame(x,cy-20,w,40,1.5f,WHITE);
 text(x+w-6,cy,.78f,WHITE,2,"%d",(int)(roundf(altitude/10)*10));
 rect(x,top+h,w,26,BLACK);text(x+w/2,top+h+13,.5f,CYAN,1,"29.92IN");
 /* Vertical speed scale: +-2000 ft/min. */
 float vx=x+w+4,vw=34,vh=200,k=vh/2/2000;
 rect(vx,cy-vh/2,vw,vh,PANEL);
 for(int v=-2000;v<=2000;v+=500){float y=cy-v*k;line(vx,y,vx+(v%1000?8:14),y,v%1000?1.2f:2,WHITE);if(v&&v%1000==0)text(vx+30,y,.48f,WHITE,2,"%d",abs(v/1000));}
 float vy=cy-fmaxf(-2100,fminf(2100,verticalSpeed))*k;
 tri(vx,vy,vx+12,vy-10,vx+12,vy+10,WHITE);
 if(fabsf(verticalSpeed)>=100){rect(vx+12,vy-11,vw+30,22,BLACK);text(vx+14,vy,.5f,WHITE,0,"%d",(int)(roundf(verticalSpeed/10)*10));}
 if(apValid&&ap.ap&&ap.vs){float y=cy-ap.verticalSpeed*196.850394f*k;rect(vx,y-5,6,10,CYAN);}
}
static void hsi(const Flight *s,float cx,float cy,float r){
 PfdData d=readPfd(s);
 disc(cx,cy,r+4,rgba(14,16,20,225));circle(cx,cy,r,2,GRAY);
 for(int deg=0;deg<360;deg+=5){
  float a=(deg-d.heading)*PI/180,len=deg%10?8:14,sx=sinf(a),sy=-cosf(a);
  line(cx+sx*(r-len),cy+sy*(r-len),cx+sx*r,cy+sy*r,deg%10?1.2f:2,WHITE);
  if(deg%30==0){
   static const char *const card[12]={"N","3","6","E","12","15","S","21","24","W","30","33"};
   text(cx+sx*(r-30),cy+sy*(r-30),.62f,WHITE,1,"%s",card[deg/30]);
  }
 }
 /* Turn-rate trend: where the heading will be in 6 s. */
 float turn=fmaxf(-24,fminf(24,d.turnRate*6))*PI/180;
 for(int i=0;i<8;i++){float a0=turn*i/8,a1=turn*(i+1)/8;line(cx+sinf(a0)*(r+9),cy-cosf(a0)*(r+9),cx+sinf(a1)*(r+9),cy-cosf(a1)*(r+9),3,MAGENTA);}
 /* GPS course pointer and course deviation (runway axis of the selected airport). */
 float c=(d.course-d.heading)*PI/180,dx=sinf(c),dy=-cosf(c),px=cosf(c),py=sinf(c);
 for(int k=-2;k<=2;k++)if(k)circle(cx+px*k*22,cy+py*k*22,3.5f,1.4f,WHITE);
 line(cx+dx*(r-14),cy+dy*(r-14),cx+dx*44,cy+dy*44,4,MAGENTA);
 tri(cx+dx*(r-6),cy+dy*(r-6),cx+dx*(r-26)+px*9,cy+dy*(r-26)+py*9,cx+dx*(r-26)-px*9,cy+dy*(r-26)-py*9,MAGENTA);
 line(cx-dx*44,cy-dy*44,cx-dx*(r-14),cy-dy*(r-14),4,MAGENTA);
 float off=d.cdi*44;line(cx+px*off-dx*40,cy+py*off-dy*40,cx+px*off+dx*40,cy+py*off+dy*40,4,MAGENTA);
 float t=d.to?1:-1;tri(cx+dx*30*t+px*22,cy+dy*30*t+py*22,cx+dx*18*t+px*14,cy+dy*18*t+py*14,cx+dx*18*t+px*30,cy+dy*18*t+py*30,MAGENTA);
 /* Bearing to the selected airport: thin cyan needle. */
 float b=(d.bearing-d.heading)*PI/180;line(cx+sinf(b)*(r-4),cy-cosf(b)*(r-4),cx+sinf(b)*(r-40),cy-cosf(b)*(r-40),2,CYAN);
 /* Heading bug. */
 if(apValid&&ap.hdg){float a=ap.heading-d.heading*PI/180,sx=sinf(a),sy=-cosf(a),qx=cosf(a),qy=sinf(a);
  tri(cx+sx*r-qx*9,cy+sy*r-qy*9,cx+sx*r+qx*9,cy+sy*r+qy*9,cx+sx*(r-10),cy+sy*(r-10),CYAN);}
 /* Own aircraft and lubber line. */
 line(cx,cy-18,cx,cy+20,3,WHITE);line(cx-16,cy-2,cx+16,cy-2,3,WHITE);line(cx-7,cy+16,cx+7,cy+16,3,WHITE);
 tri(cx,cy-r+2,cx-8,cy-r-12,cx+8,cy-r-12,WHITE);
 rect(cx-34,cy-r-44,68,30,BLACK);frame(cx-34,cy-r-44,68,30,1.5f,WHITE);text(cx,cy-r-29,.7f,WHITE,1,"%03d\177",(int)roundf(d.heading)%360);
 if(apValid&&ap.hdg){rect(cx-r-70,cy-r-10,96,26,BLACK);text(cx-r-22,cy-r+3,.52f,CYAN,1,"HDG %03d\177",(int)roundf(wrap360(ap.heading*180/PI))%360);}
 text(cx+r+14,cy+r-14,.52f,MAGENTA,0,"CRS %03d\177",(int)roundf(d.course)%360);
}
static void pfdTopBars(const Flight *s,float W){
 PfdData d=readPfd(s);const Airport *dest=&airports[s->airport];
 rect(0,0,W,30,rgba(10,12,16,240));line(0,30,W,30,1,GRAY);
 text(10,15,.56f,MAGENTA,0,"GPS  %s",dest->id);
 text(W*.30f,15,.56f,WHITE,0,"DIS %.1fNM",d.distance);
 text(W*.52f,15,.56f,WHITE,0,"BRG %03d\177",(int)roundf(d.bearing)%360);
 text(W*.72f,15,.56f,WHITE,0,"TRK %03d\177",(int)roundf(d.track)%360);
 /* Flight-guidance annunciation from the autopilot panel; nothing invented. */
 float y=44;rect(W*.28f,32,W*.44f,24,rgba(10,12,16,220));
 if(apValid&&ap.ap){
  text(W*.30f,y,.56f,GREEN,0,"%s",ap.nav?"GPS":ap.hdg?"HDG":"ROL");
  text(W*.5f,y,.56f,GREEN,1,"AP%s",ap.athr?"  A/T":"");
  if(ap.vs)text(W*.70f,y,.56f,GREEN,2,"VS %+d",(int)(roundf(ap.verticalSpeed*196.850394f/100)*100));
  else text(W*.70f,y,.56f,GREEN,2,"%s",ap.alt?"ALT":"PIT");
 }else text(W*.5f,y,.5f,GRAY,1,"AP OFF");
}
static void windOat(const Flight *s,float x,float y){
 PfdData d=readPfd(s);Atmosphere atm=atmosphere(s->pos.z,s->isaOffset);
 rect(x,y,104,52,BLACK);frame(x,y,104,52,1.2f,GRAY);
 if(d.windSpeed<1)text(x+52,y+26,.48f,WHITE,1,"NO WIND");
 else{float a=(d.windFrom+180-d.heading)*PI/180,sx=sinf(a),sy=-cosf(a),ax=x+22,ay=y+26;
  line(ax-sx*14,ay-sy*14,ax+sx*14,ay+sy*14,2.5f,WHITE);tri(ax+sx*18,ay+sy*18,ax+sx*6+sy*7,ay+sy*6-sx*7,ax+sx*6-sy*7,ay+sy*6+sx*7,WHITE);
  text(x+70,y+16,.46f,WHITE,1,"%03d\177",(int)roundf(d.windFrom)%360);text(x+70,y+36,.46f,WHITE,1,"%dKT",(int)roundf(d.windSpeed));}
 rect(x,y+58,104,26,BLACK);text(x+52,y+71,.48f,WHITE,1,"OAT %d\177C",(int)roundf(atm.temperature-273.15f));
}
static void drawPfd(const Flight *s,float W){
 PfdData d=readPfd(s);updateTrends(s,d.altitude);
 float cx=W/2,cy=H*.40f;
 attitude(s,W,cx,cy);
 speedTape(s,cx-W*.40f,cy,trendIas);
 altitudeTape(s,cx+W*.25f,cy,d.altitude,trendAlt,d.verticalSpeed);
 hsi(s,cx,H-86,82);
 windOat(s,10,H-92);
 pfdTopBars(s,W);
}

/* ------------------------------------------------------------------- MFD */
#define MAP_COLS 96
#define MAP_ROWS 84
static float mapElevation[MAP_ROWS+1][MAP_COLS+1];static int mapRow;static float mapRange=10;
static Vec mapOrigin;static float mapTrack;
static void topoColor(float m,float shade,float relative,u32 *out){
 static const float stops[6][4]={{0,46,84,44},{700,86,106,52},{1300,140,124,74},{1900,128,92,58},{2500,160,150,140},{3500,220,220,220}};
 float r=stops[5][1],g=stops[5][2],b=stops[5][3];
 for(int i=0;i<5;i++)if(m<stops[i+1][0]){float t=fmaxf(0,(m-stops[i][0])/(stops[i+1][0]-stops[i][0]));
  r=stops[i][1]+(stops[i+1][1]-stops[i][1])*t;g=stops[i][2]+(stops[i+1][2]-stops[i][2])*t;b=stops[i][3]+(stops[i+1][3]-stops[i][3])*t;break;}
 r*=shade;g*=shade;b*=shade;
 /* Terrain awareness as a tint over the relief: red at or above the
    aircraft (within 100 ft), amber within 500 ft below. */
 float t=relative>-30?.7f:relative>-150?.55f:0;
 if(t>0){float wr=relative>-30?220:235,wg=relative>-30?40:170,wb=relative>-30?30:30;r+=(wr-r)*t;g+=(wg-g)*t;b+=(wb-b)*t;}
 *out=rgba((int)fminf(r,255),(int)fminf(g,255),(int)fminf(b,255),255);
}
static void drawMfd(const Flight *s,float W){
 PfdData d=readPfd(s);const Aircraft *a=&aircraft[s->aircraft];
 float ex=0,ew=140,mx=ew,mw=W-ew,my=30,mh=H-my;
 rect(0,0,W,H,rgba(8,10,14,255));
 /* Map: track up, own aircraft low in the frame. Elevation is sampled a few
    rows per frame in map space (a full refresh every ~0.4 s). */
 float ox=mx+mw/2,oy=my+mh*.70f,pxPerM=(mh*.66f)/(mapRange*1852);
 float track=d.track*PI/180,ct=cosf(track),st=sinf(track);
 if(mapRow==0){mapOrigin=s->pos;mapTrack=track;}
 float mct=cosf(mapTrack),mst=sinf(mapTrack),cw=mw/MAP_COLS,chh=mh/MAP_ROWS;
 for(int k=0;k<4&&mapRow<=MAP_ROWS;k++,mapRow++)for(int c=0;c<=MAP_COLS;c++){
  float sx=(mx+c*cw-ox)/pxPerM,sy=(oy-(my+mapRow*chh))/pxPerM; /* right, ahead (m) */
  float e=mapOrigin.x+sx*mct+sy*mst,n=mapOrigin.y-sx*mst+sy*mct;
  mapElevation[mapRow][c]=terrain(e,n);
 }
 if(mapRow>MAP_ROWS)mapRow=0;
 /* Colours at grid points (hill shading from the local slope), drawn as
    smooth-shaded triangles. */
 static u32 colors[MAP_ROWS+1][MAP_COLS+1];
 for(int r=0;r<=MAP_ROWS;r++)for(int c=0;c<=MAP_COLS;c++){
  int c1=c<MAP_COLS?c+1:c,c0=c<MAP_COLS?c:c-1,r1=r<MAP_ROWS?r+1:r,r0=r<MAP_ROWS?r:r-1;
  float h=mapElevation[r][c],gx=mapElevation[r][c1]-mapElevation[r][c0],gy=mapElevation[r1][c]-mapElevation[r0][c];
  float shade=fmaxf(.6f,fminf(1.3f,1+(-gx+gy)*.02f));
  topoColor(h,shade,h-s->pos.z,&colors[r][c]);
 }
 for(int r=0;r<MAP_ROWS;r++)for(int c=0;c<MAP_COLS;c++){
  float x0=mx+c*cw,y0=my+r*chh,x1=x0+cw,y1=y0+chh;
  C2D_DrawTriangle(x0,y0,colors[r][c],x1,y0,colors[r][c+1],x1,y1,colors[r+1][c+1],0);
  C2D_DrawTriangle(x0,y0,colors[r][c],x1,y1,colors[r+1][c+1],x0,y1,colors[r+1][c],0);
 }
 /* World (east, north) -> map point. */
 #define MAPX(e,n) (ox+(((e)-s->pos.x)*ct-((n)-s->pos.y)*st)*pxPerM)
 #define MAPY(e,n) (oy-(((e)-s->pos.x)*st+((n)-s->pos.y)*ct)*pxPerM)
 /* Airports: runway lines, a ring and the identifier. */
 for(int i=0;i<AIRPORT_COUNT;i++){
  const Airport *p=&airports[i];float x=MAPX(p->east,p->north),y=MAPY(p->east,p->north);
  if(x<mx-40||x>W+40||y<my-40||y>H+40)continue;
  float hd=p->heading*PI/180,hl=p->length/2,e0=p->east-sinf(hd)*hl,n0=p->north-cosf(hd)*hl,e1=p->east+sinf(hd)*hl,n1=p->north+cosf(hd)*hl;
  line(MAPX(e0,n0),MAPY(e0,n0),MAPX(e1,n1),MAPY(e1,n1),fmaxf(2,p->width*pxPerM),WHITE);
  if(p->primary){circle(x,y,fmaxf(9,hl*pxPerM+5),2,CYAN);text(x+14,y-14,.5f,CYAN,0,"%s",p->id);}
 }
 /* Direct route to the selected airport. */
 {int dest=apValid&&ap.nav&&ap.destination>=0?ap.destination:s->airport;const Airport *p=&airports[dest];
  line(ox,oy,MAPX(p->east,p->north),MAPY(p->east,p->north),3.5f,MAGENTA);}
 /* Range ring and heading arc. */
 float rr=mh*.33f;circle(ox,oy,rr,1.5f,rgba(230,230,230,160));text(ox-rr*.70f-8,oy-rr*.70f-8,.5f,WHITE,2,"%gNM",mapRange/2);
 float ra=mh*.66f;
 for(int deg=-60;deg<=60;deg+=5){
  float hd2=wrap360(d.track+deg),a2=deg*PI/180,sx=sinf(a2),sy=-cosf(a2);int whole=((int)roundf(hd2))%30==0;
  line(ox+sx*ra,oy+sy*ra,ox+sx*(ra-(whole?14:7)),oy+sy*(ra-(whole?14:7)),1.6f,WHITE);
  if(whole)text(ox+sx*(ra-28),oy+sy*(ra-28),.5f,WHITE,1,"%d",((int)roundf(hd2)%360)/10);
 }
 /* Own aircraft. */
 tri(ox,oy-18,ox-12,oy+12,ox+12,oy+12,BLACK);tri(ox,oy-15,ox-9,oy+9,ox+9,oy+9,WHITE);
 text(W-8,H-16,.56f,WHITE,2,"%gNM",mapRange);
 /* Top bar. */
 rect(0,0,W,30,rgba(10,12,16,240));line(0,30,W,30,1,GRAY);
 text(ew+8,15,.54f,WHITE,0,"GS %dKT",(int)roundf(d.groundSpeed));
 text(ew+mw*.26f,15,.54f,MAGENTA,0,"DTK %03d\177",(int)roundf(d.bearing)%360);
 text(ew+mw*.50f,15,.54f,WHITE,0,"TRK %03d\177",(int)roundf(d.track)%360);
 if(d.groundSpeed>20){int ete=(int)(d.distance/d.groundSpeed*3600);text(W-8,15,.54f,WHITE,2,"ETE %d:%02d",ete/60,ete%60);}
 else text(W-8,15,.54f,WHITE,2,"ETE --:--");
 /* Engine and configuration strip: values the simulation models. */
 rect(0,30,ew,H-30,rgba(16,18,22,255));line(ew,30,ew,H,1.5f,GRAY);
 text(ew/2,48,.52f,WHITE,1,a->engine==ENGINE_PISTON?"ENGINE":"ENGINES");
 float pwr=a->aeroModel==AERO_F16?f16Power(s->engine):s->engine*100,gx=ew/2,gy=112,gr=44;
 for(int i=0;i<24;i++){float t0=-.75f*PI+1.5f*PI*i/24,t1=-.75f*PI+1.5f*PI*(i+1)/24;
  u32 c=i<20?GREEN:YELLOW;line(gx+sinf(t0)*gr,gy-cosf(t0)*gr,gx+sinf(t1)*gr,gy-cosf(t1)*gr,4,c);}
 {float t=-.75f*PI+1.5f*PI*fminf(1,fmaxf(0,pwr/100));tri(gx+sinf(t)*(gr-2),gy-cosf(t)*(gr-2),gx+cosf(t)*4,gy+sinf(t)*4,gx-cosf(t)*4,gy-sinf(t)*4,WHITE);}
 text(gx,gy+30,.66f,WHITE,1,"%d",(int)roundf(pwr));text(gx,gy+52,.46f,GRAY,1,"%% POWER");
 /* Flaps: detent scale with a pointer. */
 float fy=210;text(10,fy,.5f,WHITE,0,"FLAPS");
 int steps=a->flapSteps>0?a->flapSteps:2;
 for(int i=0;i<=steps;i++){float y=fy+20+i*24;line(70,y,82,y,2,WHITE);
  if(a->flapNames[0])text(88,y,.42f,WHITE,0,"%s",a->flapNames[i]);else text(88,y,.42f,WHITE,0,"%d",i*100/steps);}
 {float y=fy+20+s->flapActual*steps*24;tri(68,y,56,y-7,56,y+7,CYAN);}
 /* Gear, trim, load. */
 float gy2=fy+40+steps*24;
 if(a->retractableGear){const char *g=s->gearActual>.99f?"GEAR DN":s->gearActual<.01f?"GEAR UP":"GEAR ...";
  text(10,gy2,.5f,s->gearActual>.99f?GREEN:s->gearActual<.01f?WHITE:YELLOW,0,"%s",g);}
 else text(10,gy2,.5f,GRAY,0,"GEAR FIXED");
 text(10,gy2+30,.5f,WHITE,0,"TRIM");
 rect(70,gy2+18,50,24,BLACK);frame(70,gy2+18,50,24,1,GRAY);
 {float t=fmaxf(-1,fminf(1,s->trim));rect(94+t*22,gy2+20,3,20,CYAN);text(66,gy2+30,.36f,GRAY,2,"DN");}
 text(10,gy2+62,.5f,WHITE,0,"LOAD %.1fG",s->loadFactor);
 if(s->spoilerActual>.02f)text(10,gy2+90,.5f,YELLOW,0,"%s %d%%",a->spoilerLift>0?"SPLR":"SPD BRK",(int)roundf(s->spoilerActual*100));
 #undef MAPX
 #undef MAPY
}

/* ------------------------------------------------------------- targets */
static int ensureTarget(int i,float aspect){
 int w=(int)roundf(H*aspect);float scale=cfQuality()->glassScale;if(targets[i]&&targetW[i]==w&&targetScale[i]==scale)return 1;
 targetScale[i]=scale;
 targets[i]=cfDisplayTargetCreate(w,(int)H,(int)(w*scale),(int)(H*scale));targetW[i]=w;
 if(!targets[i]){failed=1;cfLog("glass: display target failed");return 0;}
 if(!texts)texts=C2D_TextBufNew(8192);
 return 1;
}
static int ensureTargets(int style){
 if(failed)return 0;
 float scale=cfQuality()->glassScale;
 if(targetStyle==style&&targets[0]&&targetScale[0]==scale)return 1;
 float aspect=glassAspect(style);int w=(int)roundf(H*aspect);
 for(int i=0;i<GLASS_BOTTOM;i++)if(!targets[i]||targetW[i]!=w||targetScale[i]!=scale){
  targetScale[i]=scale;targets[i]=cfDisplayTargetCreate(w,(int)H,(int)(w*scale),(int)(H*scale));targetW[i]=w;
  if(!targets[i]){failed=1;cfLog("glass: display target failed");return 0;}
 }
 if(!texts)texts=C2D_TextBufNew(8192);
 targetStyle=style;return 1;
}
int glassRender(const Flight *s){
 int style=aircraft[s->aircraft].cockpitStyle;
 if(!ensureTargets(style))return 0;
 static double last;if(!glassDue(&last))return 1; /* the textures keep the last picture */
 C3D_RenderTarget *was=cfCurrentTarget();
 C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
 for(int i=0;i<GLASS_BOTTOM;i++){
  C2D_TextBufClear(texts);
  C3D_RenderTargetClear(targets[i],C3D_CLEAR_ALL,0x000000FF,0);
  C2D_SceneBegin(targets[i]);
  if(i==GLASS_PFD)drawPfd(s,(float)targetW[i]);else drawMfd(s,(float)targetW[i]);
  cfDisplayFinish(targets[i]);
 }
 if(was)C2D_SceneBegin(was);
 return 1;
}
int glassRenderBottom(const Flight *s,float aspect){
 static u64 lastMs;u64 now=osGetTime();
 if(failed||!ensureTarget(GLASS_BOTTOM,aspect))return 0;
 if(lastMs==now)return 1;lastMs=now;
 static double last;if(!glassDue(&last))return 1;
 C3D_RenderTarget *was=cfCurrentTarget();
 C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
 C2D_TextBufClear(texts);C3D_RenderTargetClear(targets[GLASS_BOTTOM],C3D_CLEAR_ALL,0x000000FF,0);
 C2D_SceneBegin(targets[GLASS_BOTTOM]);drawPfd(s,(float)targetW[GLASS_BOTTOM]);cfDisplayFinish(targets[GLASS_BOTTOM]);
 if(was)C2D_SceneBegin(was);
 return 1;
}
void glassDrawBottom(float x,float y,float w,float h){
 C3D_Tex *t=targets[GLASS_BOTTOM]?cfDisplayTexture(targets[GLASS_BOTTOM]):NULL;
 /* Displays dim to 70% at night, like a real unit's photocell. */
 int k=(int)roundf(255*(1-.3f*daylightNight()));
 if(t)cfC2DDrawTexture(t,x,y,w,h,C2D_Color32(k,k,k,255));
}
void *glassTexture(int which){return which>=0&&which<GLASS_COUNT?cfDisplayTexture(targets[which]):NULL;}
#else
typedef int glassDisplayUnused; /* 3DS build: panel instruments in cockpit.c */
#endif
