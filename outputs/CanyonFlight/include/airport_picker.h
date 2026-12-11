#ifndef AIRPORT_PICKER_H
#define AIRPORT_PICKER_H
/* v1.1.2: the "Choose airport" screen behind the airport row of Plan your flight. Four tabs:
   Search (type an ICAO code, part of the name, or a two-letter state), Nearby (around the
   airport chosen now), Recent (the last start airports, kept in recent.txt) and Major
   (large airports). Results are start airports (primary runway records). Drawing and input
   are in main.c; this file holds what is listed. */
enum {PICK_SEARCH,PICK_NEARBY,PICK_RECENT,PICK_MAJOR,PICK_TABS};
#define PICK_QUERY 16
#define PICK_RESULTS 256
#define PICK_RECENT_MAX 8
typedef struct {
 int tab,from;                 /* from: the airport chosen when the picker opened */
 char query[PICK_QUERY];
 int results[PICK_RESULTS],count,total;   /* total: matches before the PICK_RESULTS cut */
 float distanceNm[PICK_RESULTS];          /* Nearby: from the opening airport */
 int selected,scroll;
} AirportPicker;
void pickerOpen(AirportPicker *p,int currentAirport);
void pickerSetTab(AirportPicker *p,int tab);
void pickerType(AirportPicker *p,char c);    /* A-Z, 0-9, space; lower case is folded */
void pickerBackspace(AirportPicker *p);
void pickerClear(AirportPicker *p);
void pickerMove(AirportPicker *p,int delta,int visibleRows);   /* keeps the selection on screen */
int pickerChoice(const AirportPicker *p);    /* selected start airport, -1 if the list is empty */
/* Recent start airports by id, most recent first. */
int pickerRecentLoad(const char *path);
int pickerRecentAdd(const char *path,int airport);   /* moves it to the front, writes the file */
int pickerRecentCount(void);
int pickerRecentAt(int k);                   /* airport record, -1 if no longer present */
#endif
