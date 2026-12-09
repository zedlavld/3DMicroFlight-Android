#ifndef IMAGERY_H
#define IMAGERY_H
#include "scenery.h"
#include "stream_plan.h"
/* Regions: 0..3 outside the coarse window (procedural), four strips per coarse tile around
   the fine window, one per fine tile, and (IMAGERY_PARTIAL) one per fine tile drawn from its
   coarse photo when that fine tile is missing. Materials: fine tiles 0.., then coarse. */
#define IMAGERY_FINE_REGION (4+4*IMAGERY_COARSE_TILES)
#define IMAGERY_FALLBACK_REGION (IMAGERY_FINE_REGION+IMAGERY_FINE_TILES)
#ifdef IMAGERY_PARTIAL
#define IMAGERY_REGIONS_ALL (IMAGERY_FALLBACK_REGION+IMAGERY_FINE_TILES)
#else
#define IMAGERY_REGIONS_ALL IMAGERY_FALLBACK_REGION
#endif
#define IMAGERY_TILES STREAM_WINDOW_KEYS
#define IMAGERY_REGIONS IMAGERY_REGIONS_ALL
#define IMAGERY_FINE_HALF (IMAGERY_FINE_N*1024.f)
#define IMAGERY_COARSE_HALF (IMAGERY_COARSE_N*4096.f)
#define IMAGERY_TEXTURE_SIZE 1024
#define IMAGERY_MAX_LEVEL 7
#define IMAGERY_TILE_SPAN 2048.f
#define IMAGERY_MIN -8192.f
/* Four exterior regions, sixteen coarse-ring rectangles, four detailed tiles. */
Vec imageryRegionOrigin(int region);
const char *imageryRegionName(int region);
int chooseImageryRegion(Vec position,int current,int airport,int previousAirport);
void setImageryOrigin(Vec origin);
void setImageryWindows(Vec fine,Vec coarse);
void setImageryFineEnabled(int enabled);
/* Tiles of the window in use (bit i: fine tile i / coarse tile i); all by default. */
void setImageryMasks(StreamMask fine,StreamMask coarse);
Vec getImageryCoarseOrigin(void);
int imageryCoarseTile(int fineTile);
Vec getImageryOrigin(void);
int imageryMaterial(int region);
void imageryCoarseTransform(int tile,float uv[4]);
typedef struct {Vec p;float uv[2],color[4];} ImageryVertex;
int clipImageryTriangle(const WorldVertex input[3],int region,ImageryVertex *out,int capacity,Vec viewer);
/* v31.15: the rectangle clipImageryTriangle keeps for region: rect = left,
   right, bottom, top. 0 when the region keeps nothing (a triangle outside
   the rectangle also yields nothing). */
int imageryRegionRect(int region,float rect[4]);
#endif
