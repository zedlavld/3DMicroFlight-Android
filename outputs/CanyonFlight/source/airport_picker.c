/* v1.1.2: what the "Choose airport" screen lists (include/airport_picker.h). */
#include "airport_picker.h"
#include "flight.h"
#include "airport_index.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>

static char recentIds[PICK_RECENT_MAX][8];static int recentCount;

static char up(char c){return (char)toupper((unsigned char)c);}
/* Case-insensitive: does text contain q at a word start (wordStart) or anywhere? */
static int contains(const char *text,const char *q,int wordStart){
 size_t n=strlen(q);if(!text||!n)return 0;
 for(const char *t=text;*t;t++){
  if(wordStart&&t>text&&isalnum((unsigned char)t[-1]))continue;
  size_t k=0;while(k<n&&t[k]&&up(t[k])==q[k])k++;
  if(k==n)return 1;
 }
 return 0;
}
/* Lower is better; -1 = no match. Exact id, id start, a name word starting with it, the
   state, anywhere in the name. Within a score, larger airports first. */
static int score(int i,const char *q){
 const Airport *a=&airports[i];size_t n=strlen(q);
 if(!n)return -1;
 if(!strcasecmp(a->id,q))return 0;
 if(!strncasecmp(a->id,q,n))return 1;
 /* "PHX" finds KPHX: US ICAO codes are K + the three-letter code */
 if(n==3&&a->id[0]=='K'&&!strcasecmp(a->id+1,q))return 0;
 if(contains(a->name,q,1))return 2;
 if(n==2&&a->state&&!strcasecmp(a->state,q))return 3;
 if(n>=3&&contains(a->name,q,0))return 4;
 return -1;
}
typedef struct {int record,key;} Ranked;
static int byRank(const void *x,const void *y){
 const Ranked *a=x,*b=y;
 if(a->key!=b->key)return a->key-b->key;
 if(airports[a->record].cls!=airports[b->record].cls)return airports[a->record].cls-airports[b->record].cls;
 int c=strcasecmp(airports[a->record].name,airports[b->record].name);
 return c?c:a->record-b->record;
}
static void search(AirportPicker *p){
 static int keys[PICK_RESULTS];
 p->count=p->total=0;
 if(!p->query[0])return;
 /* trailing spaces don't count */
 char q[PICK_QUERY];snprintf(q,sizeof q,"%s",p->query);
 for(int n=(int)strlen(q);n>0&&q[n-1]==' ';n--)q[n-1]=0;
 if(!q[0])return;
 int starts=airportStartCount();
 /* Keep the best PICK_RESULTS by (score, class): replace the worst when full. */
 for(int k=0;k<starts;k++){
  int i=airportStartAt(k),s=score(i,q);if(s<0)continue;
  p->total++;
  int rank=s*4+airports[i].cls;
  if(p->count<PICK_RESULTS){keys[p->count]=rank;p->distanceNm[p->count]=0;p->results[p->count++]=i;continue;}
  int worst=0;for(int j=1;j<p->count;j++)if(keys[j]>keys[worst])worst=j;
  if(rank<keys[worst]){keys[worst]=rank;p->results[worst]=i;}
 }
 /* sort by score, then class, then name */
 static Ranked ranked[PICK_RESULTS];
 for(int j=0;j<p->count;j++){ranked[j].record=p->results[j];ranked[j].key=keys[j]/4;}
 qsort(ranked,p->count,sizeof(Ranked),byRank);
 for(int j=0;j<p->count;j++)p->results[j]=ranked[j].record;
}
static void nearby(AirportPicker *p){
 p->count=p->total=0;
 if(p->from<0||p->from>=airportCount)return;
 const Airport *o=&airports[p->from];
 static int near[1024];
 int n=0;
 for(float radius=60000;radius<=1.2e6f;radius*=2){n=airportsNear(o->east,o->north,radius,near,1024);
  int primaries=0;for(int k=0;k<n;k++)primaries+=airports[near[k]].primary;
  if(primaries>=40||n>=1024)break;}
 for(int k=0;k<n&&p->count<40;k++){
  int i=near[k];if(!airports[i].primary||i==p->from)continue;
  p->distanceNm[p->count]=hypotf(airports[i].east-o->east,airports[i].north-o->north)/1852.f;
  p->results[p->count++]=i;
 }
 p->total=p->count;
}
static void recent(AirportPicker *p){
 p->count=0;
 for(int k=0;k<recentCount;k++){int i=pickerRecentAt(k);if(i>=0)p->results[p->count++]=i;}
 p->total=p->count;
}
static void major(AirportPicker *p){
 p->count=p->total=0;int starts=airportStartCount();
 for(int k=0;k<starts;k++){int i=airportStartAt(k);if(airports[i].cls!=0)continue;
  p->total++;if(p->count<PICK_RESULTS){p->distanceNm[p->count]=0;p->results[p->count++]=i;}}
}
static void refresh(AirportPicker *p){
 if(p->tab==PICK_SEARCH)search(p);else if(p->tab==PICK_NEARBY)nearby(p);else if(p->tab==PICK_RECENT)recent(p);else major(p);
 p->selected=0;p->scroll=0;
 /* Major and Recent open on the airport chosen now, if listed */
 for(int k=0;k<p->count;k++)if(p->results[k]==p->from&&p->tab!=PICK_SEARCH){p->selected=k;break;}
}
void pickerOpen(AirportPicker *p,int current){
 memset(p,0,sizeof *p);p->from=current;
 p->tab=recentCount?PICK_RECENT:PICK_SEARCH;refresh(p);
}
void pickerSetTab(AirportPicker *p,int tab){p->tab=(tab%PICK_TABS+PICK_TABS)%PICK_TABS;refresh(p);}
void pickerType(AirportPicker *p,char c){
 c=up(c);if(!((c>='A'&&c<='Z')||(c>='0'&&c<='9')||c==' '))return;
 size_t n=strlen(p->query);if(n+1>=PICK_QUERY||(c==' '&&(n==0||p->query[n-1]==' ')))return;
 p->query[n]=c;p->query[n+1]=0;
 if(p->tab!=PICK_SEARCH)p->tab=PICK_SEARCH;
 refresh(p);
}
void pickerBackspace(AirportPicker *p){size_t n=strlen(p->query);if(n){p->query[n-1]=0;refresh(p);}}
void pickerClear(AirportPicker *p){p->query[0]=0;refresh(p);}
void pickerMove(AirportPicker *p,int d,int rows){
 if(!p->count)return;
 p->selected+=d;if(p->selected<0)p->selected=0;if(p->selected>=p->count)p->selected=p->count-1;
 if(p->selected<p->scroll)p->scroll=p->selected;
 if(rows>0&&p->selected>=p->scroll+rows)p->scroll=p->selected-rows+1;
}
int pickerChoice(const AirportPicker *p){return p->count&&p->selected>=0&&p->selected<p->count?p->results[p->selected]:-1;}

int pickerRecentLoad(const char *path){
 recentCount=0;FILE *f=fopen(path,"r");if(!f)return 0;
 char line[32];
 while(recentCount<PICK_RECENT_MAX&&fgets(line,sizeof line,f)){
  char id[8]={0};if(sscanf(line,"%7s",id)!=1)continue;
  int dup=0;for(int k=0;k<recentCount;k++)dup|=!strcasecmp(recentIds[k],id);
  if(!dup)snprintf(recentIds[recentCount++],8,"%s",id);
 }
 fclose(f);return recentCount;
}
int pickerRecentAdd(const char *path,int airport){
 if(airport<0||airport>=airportCount||!airports[airport].id)return 0;
 char id[8];snprintf(id,sizeof id,"%s",airports[airport].id);
 int k=0;while(k<recentCount&&strcasecmp(recentIds[k],id))k++;
 if(k==recentCount&&recentCount<PICK_RECENT_MAX)recentCount++;
 if(k>=recentCount)k=recentCount-1;
 for(;k>0;k--)memcpy(recentIds[k],recentIds[k-1],8);
 memcpy(recentIds[0],id,8);
 if(!path)return 1;
 FILE *f=fopen(path,"w");if(!f)return 0;
 for(int i=0;i<recentCount;i++)fprintf(f,"%s\n",recentIds[i]);
 return fclose(f)==0;
}
int pickerRecentCount(void){return recentCount;}
int pickerRecentAt(int k){return k>=0&&k<recentCount?airportFind(recentIds[k]):-1;}
