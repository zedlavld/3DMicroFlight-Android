#include "weather_visual.h"
#include "terrain.h"
static unsigned cellHash(int x,int y){unsigned h=(unsigned)x*374761393u+(unsigned)y*668265263u;h=(h^(h>>13))*1274126177u;return h^(h>>16);}
#ifdef CF_ANDROID
/* ------------------------------------------------------------------ Thor cloud field
   2 km cells out to 24 km, nearest first. Each cell holds up to four layers (from the
   preset, the varied level there, or the nearest METAR station); a layer appears in a
   cell with its cover's probability. Kinds: cumulus (5 puffs), stratus deck (3 wide
   flat puffs: BKN/OVC merge into a ceiling), thunderstorm cell (dark tower, anvil and
   a rain shaft) and high thin cirrus. Visibility (METAR or storm) sets the haze. */
#include "live_weather.h"
#include "scenery.h"
#include <stdlib.h>
#define CELL 2000.f
#define CELL_REACH 12
#define CELL_COUNT ((2*CELL_REACH+1)*(2*CELL_REACH+1))
typedef struct {float base,cover;int kind;} CloudLayer;
enum {CU,DECK,CB,CI};
static float inside;static int order[CELL_COUNT][2],ordered;
static int byDistance(const void *a,const void *b){const int *p=a,*q=b;int d=p[0]*p[0]+p[1]*p[1]-(q[0]*q[0]+q[1]*q[1]);return d;}
static float unit(unsigned h,int k){return ((cellHash((int)h,k*7919+13)>>8)&65535)/65536.f;}
static int layersAt(const Flight *s,float east,float north,CloudLayer *out){
 int n=0,w=s->weather;
 if(weatherLive(w)){LiveSample l=liveWeatherAt((Vec){east,north,0});if(!l.valid)return 0;
  for(int i=0;i<l.layers&&n<3;i++)out[n++]=(CloudLayer){l.baseMSL[i],l.cover[i]/8.f,l.cover[i]>=6?DECK:CU};
  if(l.wx&(LIVE_THUNDER|LIVE_CB))out[n++]=(CloudLayer){l.layers?l.baseMSL[0]:l.elevM+1200,(l.wx&LIVE_THUNDER)?.3f:.18f,CB};
  else if((l.wx&(LIVE_RAIN|LIVE_SNOW))&&!l.layers)out[n++]=(CloudLayer){l.elevM+900,.9f,DECK};
  return n;}
 if(weatherSnowPreset(w)){float ground=terrain(east,north);
  out[n++]=(CloudLayer){ground+700,1,DECK};out[n++]=(CloudLayer){ground+1900,.7f,DECK};return n;}
 float base=fmaxf(3200,terrain(east,north)+700);
 if(weatherVaried(w)){float level=weatherLevelAt(w,(Vec){east,north,0},s->weatherTime);if(level<.25f)return 0;
  out[n++]=(CloudLayer){base,(level<1?.5f*level:fminf(1,.5f+.5f*(level-1)))*.9f,CU};
  if(level>1.5f)out[n++]=(CloudLayer){base-200,(level-1.5f)*.6f,CB};
  if(level>.6f)out[n++]=(CloudLayer){8000,.3f,CI};
  return n;}
 if(w==1){out[n++]=(CloudLayer){base,.5f,CU};out[n++]=(CloudLayer){8200,.35f,CI};}
 else if(w==2){out[n++]=(CloudLayer){base-300,.75f,CU};out[n++]=(CloudLayer){base-300,.28f,CB};out[n++]=(CloudLayer){base+1800,.6f,DECK};}
 return n;
}
static int putShape(WeatherPuff *out,int count,int capacity,const Flight *s,Vec c,float width,float height,float opacity,float shade,int flat){
 if(count>=capacity)return count;
 float dx=(s->pos.x-c.x)/(width*.5f),dy=(s->pos.y-c.y)/(width*.5f),dz=(s->pos.z-c.z)/(height*.5f),q=flat?fmaxf(dx*dx+dy*dy,dz*dz):dx*dx+dy*dy+dz*dz;
 if(q<1)inside=fmaxf(inside,opacity*fminf(1,(1-q)*(flat?3.f:1.6f)));
 out[count]=(WeatherPuff){c,width,height,opacity,shade,flat};return count+1;
}
static int put(WeatherPuff *out,int count,int capacity,const Flight *s,Vec c,float width,float height,float opacity,float shade){return putShape(out,count,capacity,s,c,width,height,opacity,shade,0);}
static Vec drift(const Flight *s){
 if(weatherLive(s->weather)){LiveSample l=liveWeatherAt(s->pos);return (Vec){l.windEast*.7f*s->weatherTime,l.windNorth*.7f*s->weatherTime,0};}
 return (Vec){s->weatherTime*3,0,0};
}
float weatherCloudInside(void){return inside;}
/* Live weather: the top of the lowest broken or overcast layer (deck sheets are 400 m
   thick); above it the surface visibility, fog and precipitation no longer apply. */
static float liveCeilingTop(LiveSample l){for(int i=0;i<l.layers;i++)if(l.cover[i]>=6)return l.baseMSL[i]+400;return 1e9f;}
float weatherGrey(const Flight *s){
 if(weatherLive(s->weather)){LiveSample l=liveWeatherAt(s->pos);if(!l.valid)return 0;
  int cover=0;for(int i=0;i<l.layers;i++)if(l.baseMSL[i]+400>s->pos.z&&l.cover[i]>cover)cover=l.cover[i];
  float g=cover>=8?.85f:cover>=6?.5f:cover>=4?.15f:0;
  if(s->pos.z<liveCeilingTop(l)){if(l.wx&(LIVE_FOG|LIVE_RAIN|LIVE_SNOW))g=fmaxf(g,.6f);if(l.wx&LIVE_THUNDER)g=fmaxf(g,.85f);}return g;}
 if(weatherSnowPreset(s->weather))return s->pos.z<terrain(s->pos.x,s->pos.y)+1100?.8f:.3f;
 if(weatherVaried(s->weather))return clampf((weatherLevel(s)-.8f)*.7f,0,.8f);
 return s->weather==2?.8f:s->weather==1?.08f:0;
}
static void setVisibility(const Flight *s){
 float vis=16093;
 if(weatherLive(s->weather)){LiveSample l=liveWeatherAt(s->pos);if(l.valid&&s->pos.z<liveCeilingTop(l))vis=l.visM;}
 else if(weatherSnowPreset(s->weather)&&s->pos.z<terrain(s->pos.x,s->pos.y)+1100)vis=2500;
 else if(s->weather==2||(weatherVaried(s->weather)&&weatherLevel(s)>1.5f))vis=14000;
 scenerySetVisibility(vis);scenerySetHazeGrey(weatherGrey(s));
 /* Snow on the ground: everywhere while it snows (Snow preset, a station reporting
    snow); otherwise a snow line 200 m under the freezing level (live temperature)
    or the usual 3350 m. */
 float cover=0,line=3350;
 if(weatherSnowPreset(s->weather)){cover=1;line=0;}
 else if(weatherLive(s->weather)){LiveSample l=liveWeatherAt(s->pos);if(l.valid){
  line=clampf(l.elevM+l.tempC/.0065f-200,-500,4800);if(l.wx&LIVE_SNOW)cover=(l.wx&LIVE_HEAVY)?1:.8f;}}
 scenerySetSnow(line,cover);
}
static int thorPuffs(const Flight *s,WeatherPuff *out,int capacity){
 inside=0;setVisibility(s);
 if(!ordered){int k=0;for(int y=-CELL_REACH;y<=CELL_REACH;y++)for(int x=-CELL_REACH;x<=CELL_REACH;x++){order[k][0]=x;order[k][1]=y;k++;}
  qsort(order,CELL_COUNT,sizeof(order[0]),byDistance);ordered=1;}
 Vec d=drift(s);int cx=(int)floorf((s->pos.x-d.x)/CELL),cy=(int)floorf((s->pos.y-d.y)/CELL),count=0;
 for(int k=0;k<CELL_COUNT&&count<capacity;k++){
  int gx=cx+order[k][0],gy=cy+order[k][1];unsigned h=cellHash(gx,gy);
  float cellEast=(gx+.5f)*CELL+d.x,cellNorth=(gy+.5f)*CELL+d.y,east=cellEast+(unit(h,1)-.5f)*900,north=cellNorth+(unit(h,2)-.5f)*900;
  float distance=hypotf(east-s->pos.x,north-s->pos.y);
  /* Haze fades puffs by their centre; flat sheets are hazed per vertex when drawn. */
  float edge=clampf((CELL_REACH*CELL-1500-distance)/5000,0,1),fade=edge*(1-sceneryHaze(distance));if(edge<=.02f)continue;
  CloudLayer layers[4];int n=layersAt(s,east,north,layers);
  for(int i=0;i<n;i++){CloudLayer L=layers[i];if(unit(h,10+i)>=L.cover)continue;
   unsigned g=h*31u+(unsigned)i*977u;
   if(L.kind==CU){float W=600+900*unit(g,3),a0=unit(g,4)*6.283f;
    count=put(out,count,capacity,s,(Vec){east,north,L.base+W*.18f},W*1.5f,W*.42f,fade*.82f,.74f);
    for(int j=0;j<3;j++){float a=a0+j*2.094f;
     count=put(out,count,capacity,s,(Vec){east+cosf(a)*W*.32f,north+sinf(a)*W*.32f,L.base+W*(.40f+.08f*j)},W*(.8f+.1f*unit(g,5+j)),W*.62f,fade*.80f,.88f);}
    count=put(out,count,capacity,s,(Vec){east,north,L.base+W*(.72f+.3f*unit(g,9))},W*.7f,W*.58f,fade*.78f,1);}
   else if(L.kind==DECK){
    /* Overcast: one sheet per cell on the cell centre, wide enough to close the gaps;
       broken: jittered and a little smaller, so holes show. */
    int overcast=L.cover>.95f;float jitter=overcast?0:800;
    count=putShape(out,count,capacity,s,(Vec){cellEast+(unit(g,3)-.5f)*jitter,cellNorth+(unit(g,4)-.5f)*jitter,L.base+200},overcast?3700:3000+500*unit(g,5),400,edge*(overcast?.97f:.9f),.93f,1);}
   else if(L.kind==CB){float ground=terrain(east,north);
    for(int j=0;j<5;j++)count=put(out,count,capacity,s,(Vec){east+(j-2)*120.f,north,L.base+600+j*1300},2600-180*j,1700,fade*.9f,.36f+.12f*j);
    for(int j=0;j<2;j++)count=put(out,count,capacity,s,(Vec){east+(j?1500.f:-700.f),north+(j?400.f:-300.f),L.base+7600},6500,900,fade*.85f,.84f);
    if(L.base>ground+300)count=put(out,count,capacity,s,(Vec){east,north,(ground+L.base)*.5f},1700,L.base-ground,fade*.38f,.42f);}
   else count=put(out,count,capacity,s,(Vec){east,north,L.base},5000,160,fade*.35f,1);
  }
 }
 return count;
}
#endif
#ifdef CF_ANDROID
void weatherVisualUpdate(const Flight *s){liveWeatherUpdate(s);if(s->weather)setVisibility(s);else{scenerySetVisibility(16093);scenerySetHazeGrey(0);scenerySetSnow(3350,0);inside=0;}}
/* Live weather at the aircraft: what the nearest station reports. */
static LiveSample here(const Flight *s){return liveWeatherAt(s->pos);}
static float belowBase(const Flight *s,LiveSample l){float base=l.layers?l.baseMSL[0]:l.elevM+900;return clampf((base+150-s->pos.z)/300,0,1);}
float weatherSnow(const Flight *s){if(weatherSnowPreset(s->weather))return clampf((terrain(s->pos.x,s->pos.y)+850-s->pos.z)/300,0,1)*.85f;if(!weatherLive(s->weather))return 0;LiveSample l=here(s);return l.valid&&(l.wx&LIVE_SNOW)?belowBase(s,l)*((l.wx&LIVE_HEAVY)?1:.6f):0;}
#else
void weatherVisualUpdate(const Flight *s){(void)s;}
float weatherSnow(const Flight *s){(void)s;return 0;}
float weatherCloudInside(void){return 0;}
float weatherGrey(const Flight *s){(void)s;return 0;}
#endif
/* v31.22: effects follow the local level, so VARIED weather storms only
   where it is stormy; the presets give exactly the v31 values. */
float weatherStorm(const Flight *s){
#ifdef CF_ANDROID
 if(weatherSnowPreset(s->weather))return .3f;
 if(weatherLive(s->weather)){LiveSample l=here(s);if(!l.valid)return 0;if(l.wx&LIVE_THUNDER)return 1;
  int cover=0;for(int i=0;i<l.layers;i++)if(l.cover[i]>cover)cover=l.cover[i];
  return fminf(.85f,(l.wx&(LIVE_RAIN|LIVE_SNOW)?.45f:0)+(cover>=8?.35f:cover>=6?.18f:0)+(l.wx&LIVE_FOG?.2f:0));}
#endif
 return weatherVaried(s->weather)?clampf(weatherLevel(s)-1,0,1):s->weather==2?1:0;}
float weatherFlash(const Flight *s){
#ifdef CF_ANDROID
 if(weatherLive(s->weather)&&!(here(s).wx&LIVE_THUNDER))return 0;
#endif
 float k=weatherStorm(s);if(k<.5f)return 0;
 float t=fmodf(s->weatherTime+10,23);return (t<.10f?1:(t>.24f&&t<.32f?.65f:0))*fminf(1,(k-.5f)*2);
}
float weatherThunder(const Flight *s){
#ifdef CF_ANDROID
 if(weatherLive(s->weather)&&!(here(s).wx&LIVE_THUNDER))return 0;
#endif
 float k=weatherStorm(s);if(k<.5f)return 0;
 float t=fmodf(s->weatherTime+10,23)-1.8f;
 return (t>=0&&t<3?(.25f+.75f*fminf(t*5,1))*(1-t/3):0)*fminf(1,(k-.5f)*2);
}
float weatherRain(const Flight *s){
#ifdef CF_ANDROID
 if(weatherLive(s->weather)){LiveSample l=here(s);return l.valid&&(l.wx&(LIVE_RAIN|LIVE_THUNDER))?belowBase(s,l)*((l.wx&(LIVE_HEAVY|LIVE_THUNDER))?1:.55f):0;}
#endif
 float k=weatherStorm(s);return k>0?clampf((3300-s->pos.z)/400,0,1)*k:0;}
int weatherPuffs(const Flight *s,WeatherPuff *out,int capacity){
 if(s->weather==0||!out||capacity<=0)return 0;
#ifdef CF_ANDROID
 return thorPuffs(s,out,capacity);
#endif
 if(weatherVaried(s->weather)){
  /* Each 2.5 km cell takes the level where it is: coverage rises from
     nothing (clear) through half (scattered) to all (storm); cells above
     1.5 are tall dark storm cells. */
  float drift=s->weatherTime*3,cx=floorf((s->pos.x-drift)/2500),cy=floorf(s->pos.y/2500);int count=0;
  for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
   int gx=(int)cx+x,gy=(int)cy+y;unsigned hash=cellHash(gx,gy);
   float east=(gx+.5f)*2500+drift,north=(gy+.5f)*2500;
   float level=weatherLevelAt(s->weather,(Vec){east,north,0},s->weatherTime);
   float cover=level<1?.5f*level:fminf(1,.5f+.5f*(level-1));
   if(level<.25f||((hash>>8)&1023)/1024.f>=cover)continue;
   float distance=hypotf(east-s->pos.x,north-s->pos.y),fade=clampf((3500-distance)/1200,0,1);if(fade==0)continue;
   int storm=level>1.5f;float base=fmaxf(3200,terrain(east,north)+700);
   for(int i=0;i<(storm?3:2)&&count<capacity;i++){
    float offset=i==1?280:i==2?-180:0;
    out[count++]=(WeatherPuff){{east+offset,north+offset*.4f,base+(storm?i*430:i*100)},storm?1200+i*180:650+i*180,storm?750:340,
     fade*(storm?.88f:.80f),storm?.40f+i*.13f:.94f};
   }
  }
  return count;
 }
 float drift=s->weatherTime*3,cx=floorf((s->pos.x-drift)/2500),cy=floorf(s->pos.y/2500);
 int count=0;
 for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
  int gx=(int)cx+x,gy=(int)cy+y;unsigned hash=cellHash(gx,gy);
  if(s->weather==1&&(hash&1))continue;
  float east=(gx+.5f)*2500+drift,north=(gy+.5f)*2500;
  float distance=hypotf(east-s->pos.x,north-s->pos.y);
  /* Fade completely before a cell can leave the surrounding 3x3 window. */
  float fade=clampf((3500-distance)/1200,0,1);if(fade==0)continue;
  float base=fmaxf(3200,terrain(east,north)+700);
  int layers=s->weather==2?3:2;
  for(int i=0;i<layers&&count<capacity;i++){
   float offset=i==1?280:i==2?-180:0;
   out[count++]=(WeatherPuff){{east+offset,north+offset*.4f,base+(s->weather==2?i*430:i*100)},
    s->weather==2?1200+i*180:650+i*180,s->weather==2?750:340,
    fade*(s->weather==2?.88f:.80f),s->weather==2?.40f+i*.13f:.94f};
  }
 }
 return count;
}
