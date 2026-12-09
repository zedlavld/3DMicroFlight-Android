#include "live_weather.h"
#ifdef CF_ANDROID
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "terrain.h"
/* The Sedona-centred frame of tools/build_west_v35.py (as autotest AT positions). */
#define LW_LAT0 34.848598480225
#define LW_LON0 -111.78800201416
#define LW_M (6371000*3.14159265358979/180)
#define LW_STATIONS 96
typedef struct {char id[8];float east,north,elev,windFrom,windKt,gustKt,visM,tempC;int wx,layers,cover[LIVE_LAYERS];float base[LIVE_LAYERS];long obs;char raw[160];} Station;
static Station stations[LW_STATIONS];static int stationCount,state,checkTick;
static Vec askedAt;static time_t askedTime;static long fileStamp=-1;
int liveWeatherState(void){return state;}
static void toLatLon(Vec p,double *lat,double *lon){
 *lat=LW_LAT0+p.y/LW_M;*lon=LW_LON0+p.x/(LW_M*cos(LW_LAT0*3.14159265358979/180));
}
static void ask(Vec p){
 double lat,lon;toLatLon(p,&lat,&lon);
 FILE *f=fopen("sdmc:/3ds/3DMicroFlight/weather_request.tmp","w");if(!f){state=3;return;}
 fprintf(f,"%.3f %.3f %.3f %.3f\n",lat-1.0,lon-1.2,lat+1.0,lon+1.2);fclose(f);
 rename("sdmc:/3ds/3DMicroFlight/weather_request.tmp","sdmc:/3ds/3DMicroFlight/weather_request.txt");
 askedAt=p;askedTime=time(NULL);state=state==2?2:1;
}
static void readAnswer(void){
 FILE *f=fopen("sdmc:/3ds/3DMicroFlight/live_weather.txt","r");if(!f)return;
 char line[512];long stamp=-1;int n=0,failed=0;
 static Station fresh[LW_STATIONS];
 while(fgets(line,sizeof(line),f)){
  if(line[0]=='T'){sscanf(line+1,"%ld",&stamp);}
  else if(line[0]=='E'){failed=1;}
  else if(line[0]=='S'&&n<LW_STATIONS){
   Station *t=&fresh[n];memset(t,0,sizeof(*t));double lat,lon;float wdir,wspd,wgst;int used=0,ncl=0;
   if(sscanf(line+1,"%7s %lf %lf %f %f %f %f %f %f %d %ld %d%n",t->id,&lat,&lon,&t->elev,&wdir,&wspd,&wgst,&t->visM,&t->tempC,&t->wx,&t->obs,&ncl,&used)<12)continue;
   t->north=(float)((lat-LW_LAT0)*LW_M);t->east=(float)((lon-LW_LON0)*LW_M*cos(LW_LAT0*3.14159265358979/180));
   t->windFrom=wdir;t->windKt=wspd<0?0:wspd;t->gustKt=wgst<0?0:wgst;
   const char *rest=line+1+used;
   for(int k=0;k<ncl;k++){int c,len=0;float b;if(sscanf(rest,"%d %f%n",&c,&b,&len)<2)break;rest+=len;
    if(t->layers<LIVE_LAYERS&&c>0){t->cover[t->layers]=c;t->base[t->layers]=t->elev+b;t->layers++;}}
   n++;
  }else if(line[0]=='R'){char id[8];int used=0;if(sscanf(line+1,"%7s %n",id,&used)>=1)for(int k=0;k<n;k++)if(!strcmp(fresh[k].id,id)){
   snprintf(fresh[k].raw,sizeof(fresh[k].raw),"%s",line+1+used);char *e=strchr(fresh[k].raw,'\n');if(e)*e=0;}}
 }
 fclose(f);
 if(stamp==fileStamp||stamp<(long)askedTime-2)return; /* unchanged, or an answer to an older request */
 fileStamp=stamp;
 if(n>0){memcpy(stations,fresh,sizeof(Station)*n);stationCount=n;state=2;}
 else if(failed||stamp>=0)state=stationCount?2:3;
}
void liveWeatherUpdate(const Flight *s){
 if(!weatherLive(s->weather))return;
 time_t now=time(NULL);
 if(state==0||(state!=1&&(now-askedTime>(state==3?60:600)||hypotf(s->pos.x-askedAt.x,s->pos.y-askedAt.y)>60000)))ask(s->pos);
 if(++checkTick>=60){checkTick=0;readAnswer();if(state==1&&now-askedTime>30)state=stationCount?2:3;}
}
static int nearest(Vec p,float *distance){
 int best=-1;float bd=0;for(int i=0;i<stationCount;i++){float d=hypotf(stations[i].east-p.x,stations[i].north-p.y);if(best<0||d<bd){best=i;bd=d;}}
 if(distance)*distance=bd;return best;
}
LiveSample liveWeatherAt(Vec p){
 LiveSample r;memset(&r,0,sizeof(r));r.visM=16093;
 float d;int k=nearest(p,&d);if(k<0)return r;
 const Station *t=&stations[k];
 r.valid=1;r.id=t->id;r.raw=t->raw;r.distanceM=d;r.wx=t->wx;r.visM=t->visM>0?t->visM:16093;r.tempC=t->tempC;r.elevM=t->elev;
 r.layers=t->layers;for(int i=0;i<t->layers;i++){r.cover[i]=t->cover[i];r.baseMSL[i]=t->base[i];}
 /* Wind: inverse-square blend of stations with a reported direction, softened at 10 km. */
 float sum=0,east=0,north=0,kt=0,gust=0;
 for(int i=0;i<stationCount;i++){const Station *q=&stations[i];if(q->windFrom<-1.5f)continue;
  float dx=q->east-p.x,dy=q->north-p.y,w=1/(dx*dx+dy*dy+1e8f),from=q->windFrom*3.14159265f/180,speed=q->windKt*.514444f;
  if(q->windFrom>=0){east+=w*-sinf(from)*speed;north+=w*-cosf(from)*speed;}
  sum+=w;kt+=w*q->windKt;gust+=w*fmaxf(q->gustKt-q->windKt,0);}
 if(sum>0){r.windEast=east/sum;r.windNorth=north/sum;r.windKt=kt/sum;r.gustKt=r.windKt+gust/sum;}
 return r;
}
float liveWeatherLevel(Vec p){
 LiveSample w=liveWeatherAt(p);if(!w.valid)return 0;
 if(w.wx&LIVE_THUNDER)return 2;
 int cover=0;for(int i=0;i<w.layers;i++)if(w.cover[i]>cover)cover=w.cover[i];
 float level=cover/8.f*1.2f;if(w.wx&(LIVE_RAIN|LIVE_SNOW))level=fmaxf(level,(w.wx&LIVE_HEAVY)?1.7f:1.3f);
 return fminf(level,2);
}
int liveWeatherAge(Vec p){int k=nearest(p,NULL);if(k<0||!stations[k].obs)return -1;long age=(long)time(NULL)-stations[k].obs;return age<0?0:(int)age;}
#else
typedef int liveWeatherUnused;
#endif
