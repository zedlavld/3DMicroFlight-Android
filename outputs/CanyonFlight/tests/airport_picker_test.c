/* v1.1.2 "Choose airport" lists (source/airport_picker.c) with every flyable US airport.
   Build from outputs/CanyonFlight:
     gcc -O2 -Iinclude -Itests/stream_stubs source/airport_picker.c source/{flight,fbw,f16_aero,ground,terrain,terrain_stream,terrain_data,airports,airport_index}.c tests/airport_picker_test.c -lm -o build/airport_picker_test.exe
   Run: build/airport_picker_test.exe <path to airports_fly.bin> */
#include "airport_picker.h"
#include "flight.h"
#include "airport_index.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

int airportsLoad(const char *path);
static int checks,fails;
static void ok(int c,const char *what){checks++;if(!c)fails++;printf("%s %s\n",c?"ok  ":"FAIL",what);}
static const char *first(const AirportPicker *p){return p->count?airports[p->results[0]].id:"-";}
static void typeText(AirportPicker *p,const char *s){pickerClear(p);for(;*s;s++)pickerType(p,*s);}
int main(int argc,char **argv){
 if(argc<2){printf("usage: airport_picker_test airports_fly.bin\n");return 2;}
 int added=airportsLoad(argv[1]);
 char w[200];snprintf(w,sizeof w,"airports loaded: %d start airports",airportStartCount());ok(added>0&&airportStartCount()>3000,w);
 int phx=airportFind("KPHX"),sez=airportFind("KSEZ");
 AirportPicker p;
 remove("build/recent_test.txt");pickerRecentLoad("build/recent_test.txt");
 pickerOpen(&p,phx);
 ok(p.tab==PICK_SEARCH&&p.count==0,"no recent airports yet: opens on Search, empty");
 typeText(&p,"KPHX");ok(!strcmp(first(&p),"KPHX"),"KPHX finds Phoenix first");
 typeText(&p,"phx");ok(!strcmp(first(&p),"KPHX"),"PHX (lower case) finds KPHX first");
 typeText(&p,"DENVER");snprintf(w,sizeof w,"DENVER: Denver International first (got %s, %d matches)",first(&p),p.total);ok(!strcmp(first(&p),"KDEN"),w);
 typeText(&p,"SEDONA");ok(!strcmp(first(&p),"KSEZ"),"SEDONA finds KSEZ");
 typeText(&p,"GRAND CANYON");snprintf(w,sizeof w,"GRAND CANYON: KGCN first (got %s)",first(&p));ok(!strcmp(first(&p),"KGCN"),w);
 typeText(&p,"AZ");{int all=p.count>20;for(int k=0;k<p.count;k++)if(strcmp(airports[p.results[k]].state,"AZ")&&!strstr(airports[p.results[k]].name,"Az")&&strncasecmp(airports[p.results[k]].id,"AZ",2))all=0;
  ok(all,"AZ lists Arizona airports (and AZ ids / names)");}
 typeText(&p,"ZZZZQ");ok(p.count==0&&pickerChoice(&p)==-1,"no match: empty list, no choice");
 typeText(&p,"K");snprintf(w,sizeof w,"K: %d matches, list capped at %d, large airports first",p.total,p.count);
 ok(p.total>p.count&&p.count==PICK_RESULTS&&airports[p.results[0]].cls==0,w);
 pickerClear(&p);pickerType(&p,' ');ok(!p.query[0],"a leading space is ignored");
 typeText(&p,"SAN  DIEGO");ok(!strcmp(p.query,"SAN DIEGO"),"double spaces collapse");
 snprintf(w,sizeof w,"SAN DIEGO: KSAN first (got %s)",first(&p));ok(!strcmp(first(&p),"KSAN"),w);
 pickerBackspace(&p);ok(!strcmp(p.query,"SAN DIEG"),"backspace");
 typeText(&p,"ABCDEFGHIJKLMNOPQRS");ok(strlen(p.query)==PICK_QUERY-1,"query length capped");
 /* Speed: the worst query visits every airport on each key press. */
 {clock_t t0=clock();for(int k=0;k<20;k++){typeText(&p,"A");}double ms=(clock()-t0)*1000.0/CLOCKS_PER_SEC/20;
  snprintf(w,sizeof w,"one-letter search %.2f ms on the PC (the 3DS is ~20x slower)",ms);ok(ms<5,w);}
 /* Nearby */
 pickerSetTab(&p,PICK_NEARBY);
 {int sorted=1,phxOut=1;for(int k=1;k<p.count;k++)if(p.distanceNm[k]<p.distanceNm[k-1]-.01f)sorted=0;for(int k=0;k<p.count;k++)if(p.results[k]==phx)phxOut=0;
  snprintf(w,sizeof w,"Nearby KPHX: %d airports, nearest %s at %.1f NM, sorted, KPHX itself left out",p.count,first(&p),p.count?p.distanceNm[0]:0);
  ok(p.count>=20&&sorted&&phxOut&&p.distanceNm[0]<15,w);}
 /* Major */
 pickerSetTab(&p,PICK_MAJOR);
 {int large=1;for(int k=0;k<p.count;k++)large&=airports[p.results[k]].cls==0;
  snprintf(w,sizeof w,"Major: %d large airports, opens on KPHX (selected %s)",p.count,airports[pickerChoice(&p)].id);
  ok(large&&p.count>50&&pickerChoice(&p)==phx,w);}
 /* Moving and scrolling */
 pickerMove(&p,-1000,9);ok(p.selected==0&&p.scroll==0,"move to the top");
 pickerMove(&p,12,9);ok(p.selected==12&&p.scroll==4,"moving down scrolls to keep the selection on the 9th row");
 pickerMove(&p,100000,9);ok(p.selected==p.count-1&&p.scroll==p.count-9,"move to the end");
 pickerSetTab(&p,-1);ok(p.tab==PICK_MAJOR,"tabs wrap left: before Search is Major");
 pickerSetTab(&p,PICK_TABS);ok(p.tab==PICK_SEARCH,"tabs wrap right");
 pickerSetTab(&p,PICK_RECENT);ok(p.count==0,"Recent is empty at first");
 /* Recent */
 const char *ids[]={"KSEZ","KPHX","KFLG","KLAS","KTUS","KSEZ","KDEN","KORD","KJFK","KLAX","KSFO"};
 for(int k=0;k<11;k++)pickerRecentAdd("build/recent_test.txt",airportFind(ids[k]));
 ok(pickerRecentCount()==PICK_RECENT_MAX,"Recent keeps 8");
 ok(!strcmp(airports[pickerRecentAt(0)].id,"KSFO")&&!strcmp(airports[pickerRecentAt(1)].id,"KLAX"),"most recent first");
 {int sezAt=-1;for(int k=0;k<pickerRecentCount();k++)if(pickerRecentAt(k)==sez)sezAt=k;
  ok(sezAt==5,"KSEZ used twice is listed once, at its last use");}
 pickerRecentLoad("build/recent_test.txt");ok(pickerRecentCount()==8&&!strcmp(airports[pickerRecentAt(0)].id,"KSFO"),"recent.txt reads back");
 {FILE *f=fopen("build/recent_test.txt","w");fputs("KSEZ\nXXXX\nksez\nKPHX\n",f);fclose(f);}
 pickerRecentLoad("build/recent_test.txt");pickerOpen(&p,sez);
 ok(p.tab==PICK_RECENT&&p.count==2&&p.results[0]==sez&&p.results[1]==phx,"Recent: an unknown id is skipped, a repeat (any case) once; opens on Recent");
 remove("build/recent_test.txt");
 printf("%d checks, %d failures\n",checks,fails);
 return fails!=0;
}
