#ifndef THOR_OBJECTS_H
#define THOR_OBJECTS_H
/* 3DMicroFlight Thor (Android): trees (from the 0.5 m photos) and buildings
   (Microsoft US Building Footprints, ODbL) per 2048 m tile, built by
   tools/build_thor_objects.py into scenery/objects (o_x_y.bin). Drawn
   instanced (android/shim/objects.c) after the world pass. */
#include "flight.h"
#include "platform.h"
int thorObjectsInit(const char *root);
/* Render thread, after the terrain: loads at most one tile, then draws. */
void thorObjectsDraw(const CfObjectView *view,Vec eye,Vec forward);
int thorObjectsResident(void);
#endif
