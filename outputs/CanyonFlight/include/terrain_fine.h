#ifndef TERRAIN_FINE_H
#define TERRAIN_FINE_H
/* 3DMicroFlight Thor (Android): 8 m elevation tiles (USGS 3DEP 1/3"), one per
   2048 m fine photo tile, built by tools/build_thor_elevation.py into
   scenery/elevfine (h_x_y.bin + h_index.bin). They refine rawElevation()
   near the aircraft and fade into the 100 m / embedded grids over
   FINE_FEATHER metres where the 8 m coverage ends.

   Like terrain_stream: tiles are read on the main thread (at most one per
   frame in the background, all at once under the aircraft) and only become
   visible to terrain() in terrainFinePublish(), called when a scenery rebuild
   starts, so the parts of one build always agree. */
#include "flight.h"
#define FINE_SPAN 2048.f
#define FINE_SAMPLES 257
#define FINE_SPACING (FINE_SPAN/(FINE_SAMPLES-1))
#define FINE_HEADER 32
#define FINE_PAYLOAD (FINE_SAMPLES*FINE_SAMPLES*2)
#define FINE_SLOTS 180
#define FINE_NEED_RADIUS 10000.f /* Chebyshev distance from the aircraft */
#define FINE_KEEP_RADIUS 13000.f
#define FINE_BLOCK_RADIUS 1200.f /* read at once when missing */
#define FINE_FEATHER 256.f

/* root holds h_index.bin and h_x_y.bin; returns 0 (disabled) when absent. */
int initTerrainFine(const char *root);
void freeTerrainFine(void);
/* 1 when (e,n) lies in a published tile: *height in metres and *weight in
   (0,1] (below 1 near the edge of the 8 m coverage). */
int fineElevation(float e,float n,float *height,float *weight);
/* Once per frame before physics. Returns 1 if published terrain changed. */
int terrainFineUpdate(Vec pos);
int terrainFinePublish(Vec pos);
int terrainFinePending(void);
unsigned terrainFineGeneration(void);
int terrainFineResident(void);
#endif
