#ifndef COCKPIT_H
#define COCKPIT_H
/* Cockpit surface materials, kept in the top byte of CockpitFace.color (Thor textures). */
enum {COCKPIT_MAT_LEATHER=1,COCKPIT_MAT_PAINT,COCKPIT_MAT_CRINKLE,COCKPIT_MAT_FABRIC,COCKPIT_MAT_GRIP,COCKPIT_MAT_CARPET,COCKPIT_MAT_PLASTIC,COCKPIT_MAT_COUNT,COCKPIT_MAT_PLAIN=0xff};
#include <stdint.h>
#include "flight.h"
#define COCKPIT_CAPACITY 1280 /* v34.03b: 737/A321/F-16 cockpits peak near 1000 */
typedef struct {Vec v[3];uint32_t color;} CockpitFace;
/* Pilot-eye-relative body coordinates, x forward/y right/z down, metres.
   Original simplified geometry; no imported aircraft interior assets. */
int buildCockpitStatic(int type,CockpitFace *faces,int capacity);
int buildCockpitDynamic(const Flight *s,CockpitFace *faces,int capacity);
int buildCockpit(const Flight *s,CockpitFace *faces,int capacity);
/* v34.03: default downward tilt of the cockpit view, radians. */
float cockpitViewTilt(int type);
#ifdef CF_ANDROID
/* Thor: PFD/map screens are glass (include/glass_display.h). Each built
   panel records where its displays sit: corners top-left, top-right,
   bottom-right, bottom-left in eye-relative body metres. */
typedef struct {int which;Vec corner[4];} CockpitDisplay;
extern CockpitDisplay cockpitDisplays[4];extern int cockpitDisplayCount;
#endif
#endif
