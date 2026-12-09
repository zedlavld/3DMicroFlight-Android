#ifndef LIVE_WEATHER_H
#define LIVE_WEATHER_H
#include "flight.h"
/* Thor only: real-time weather from METARs (aviationweather.gov, NOAA, public domain).
   The Java side (LiveWeather.java) fetches the stations within about 110 km of the
   aircraft when asked through files/weather_request.txt and writes
   files/live_weather.txt; this module reads it. Wind blends between stations by
   distance; clouds, visibility and precipitation come from the nearest station. */
#define LIVE_LAYERS 4
/* wx flags */
#define LIVE_RAIN 1
#define LIVE_SNOW 2
#define LIVE_THUNDER 4
#define LIVE_FOG 8
#define LIVE_HEAVY 16
#define LIVE_SHOWERS 32
#define LIVE_CB 64 /* thunderstorm clouds in the area (VCTS, CB/TCU, distant lightning) */
typedef struct {
 int valid,layers,wx;
 float windEast,windNorth,windKt,gustKt,visM,tempC,elevM;
 int cover[LIVE_LAYERS]; /* oktas: FEW 2, SCT 4, BKN 6, OVC 8 */
 float baseMSL[LIVE_LAYERS];
 const char *id,*raw;
 float distanceM;
} LiveSample;
/* 0 none yet, 1 fetching, 2 ready, 3 failed (offline or no stations). */
int liveWeatherState(void);
/* Once per frame while the live preset is in use: asks for new data when there is
   none, every 10 minutes, or after 60 km of travel; reads the answer when it lands. */
void liveWeatherUpdate(const Flight *s);
LiveSample liveWeatherAt(Vec position);
/* Weather level 0 .. 2 like the presets (for the HUD and storm darkening). */
float liveWeatherLevel(Vec position);
/* Seconds since the observation of the nearest station (-1 when unknown). */
int liveWeatherAge(Vec position);
#endif
