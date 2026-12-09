#ifndef SCENERY_H
#define SCENERY_H
#include "flight.h"
#define WORLD_VERTEX_CAPACITY 66000

/* Terrain LOD rings: SCENERY_LEVELS rings of 32 x 32 cells, cell size
   SCENERY_CELL0 << level, four parts per ring, then four object parts.
   The 3DS uses 8 rings from 32 m; the Thor build adds 8 m and 16 m rings
   for its 8 m elevation (include/terrain_fine.h), same outer reach. */
#ifndef SCENERY_CELL0
#define SCENERY_CELL0 32
#define SCENERY_LEVELS 8
#endif
/* Cells per ring side (inner hole = half), split into parts of 8 rows. */
#ifndef SCENERY_RING
#define SCENERY_RING 32
#endif
#define SCENERY_RING_HALF (SCENERY_RING/2)
#define SCENERY_PARTS_PER_RING (SCENERY_RING/8)
#define SCENERY_RING_PARTS (SCENERY_LEVELS*SCENERY_PARTS_PER_RING)
#define SCENERY_PARTS (SCENERY_RING_PARTS+4)
#ifndef SCENERY_PART_CAPACITY
#define SCENERY_PART_CAPACITY 6000
#endif
typedef struct {Vec p;float color[3];} WorldVertex;
int buildSceneryPart(const Flight *s,WorldVertex *vertices,int capacity,int part);
/* v34.04: buildSceneryPart, reusing a terrain part whose ring and elevation
   are unchanged (haze re-applied for the new viewer). */
int buildSceneryPartCached(const Flight *s,WorldVertex *vertices,int capacity,int part);
void sceneryPartCacheStats(int *hits,int *misses);
void freeSceneryPartCache(void);
/* Material for a vertex of the most recently built part: -2 asphalt, -1 color. */
int sceneryVertexMaterial(int index);
/* Unfogged RGB from elevation and east/north height gradients. */
void scenerySurfaceColor(float height,float eastGradient,float northGradient,float rgb[3]);
void sceneryGroundColorAt(float east,float north,float rgb[3]);
int sceneryGroundMapLoaded(void); /* v35.14: 1 when scenery/ground_us4000.bin was read from the card */
/* v1.1p18: ground map colour (0..1) at a point for the moving map; 0 outside the map or without it. */
int sceneryGroundColor(float east,float north,float rgb[3]);
float sceneryHaze(float distance);
/* Thor: meteorological visibility for the haze (16 km or more: clear desert air). */
void scenerySetVisibility(float meters);
/* Thor: 0 clear-sky blue haze .. 1 overcast grey. */
void scenerySetHazeGrey(float grey);
/* Thor: terrain whitens above line (m MSL); cover 0..1 snow on all flat ground. */
void scenerySetSnow(float line,float cover);
float sceneryGroundSnow(void);
/* Rendered ground height: terrain() lowered slightly beneath airport pavement. */
float sceneryGroundHeight(float east,float north);
void scenerySkyColor(float elevationSine,float rgb[3]);
/* World-aligned nested rings; the inner hole follows the finer ring exactly. */
void sceneryLodLayout(Vec position,int level,float *east,float *north,int *innerX,int *innerY);
int buildScenery(const Flight *s,WorldVertex *vertices,int capacity);
/* v1.1p20: per object part (32..35), runways drawn and runways left out for the vertex budget
   in its last build. */
extern int sceneryRunwayStats[4][2];
#endif
