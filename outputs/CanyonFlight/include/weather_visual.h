#ifndef WEATHER_VISUAL_H
#define WEATHER_VISUAL_H
#include "flight.h"
#ifdef CF_ANDROID
#define WEATHER_PUFF_CAPACITY 4096 /* Thor: cloud field out to 24 km */
#define WEATHER_PUFF_VERTICES 72 /* flat sheets: solid core and soft rim */
#else
#define WEATHER_PUFF_CAPACITY 27
#define WEATHER_PUFF_VERTICES 24
#endif
/* flat (Thor): a horizontal sheet, width across and height thick, drawn as its
   underside or top (whichever the camera sees): BKN/OVC decks. */
typedef struct {Vec center;float width,height,opacity,shade;int flat;} WeatherPuff;
int weatherPuffs(const Flight *s,WeatherPuff *out,int capacity);
float weatherFlash(const Flight *s);
float weatherThunder(const Flight *s);
float weatherRain(const Flight *s);
/* 0 .. 1: how stormy it is here (1 = the storm preset). */
float weatherStorm(const Flight *s);
/* 0 .. 1 snowfall (live weather on the Thor; 0 elsewhere). */
float weatherSnow(const Flight *s);
/* 0 .. 1: how grey the sky is (overcast, fog, storms; Thor; 0 on 3DS). */
float weatherGrey(const Flight *s);
/* 0 .. 1: how deep inside a cloud the aircraft is (Thor; from the last weatherPuffs). */
float weatherCloudInside(void);
/* Once per frame: live-weather fetches and the visibility haze (Thor; no-op on 3DS). */
void weatherVisualUpdate(const Flight *s);
#endif
