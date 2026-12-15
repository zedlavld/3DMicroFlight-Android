#ifndef STREAM_PLAN_H
#define STREAM_PLAN_H
#include "flight.h"
/* v31.13: slots 0..5 hold fine tiles (1024 px), 6..11 coarse (512 px). Each
   slot keeps its texture for the whole session, so tiles of two sizes are
   never freed and reallocated (that fragmented the linear heap on long
   flights until no 2.8 MB block was left). 6x2796160+6x699008 bytes is
   just under STREAM_GPU_BUDGET. */
/* v32: tiles are ETC1 (4 bits/pixel, a quarter of RGB565): fine 699,040
   and coarse 174,752 bytes. 10 fine + 14 coarse slots = 9.4 MB, under half
   the v31 pool, with twice the tiles. Pins are a 32-bit mask (<=32 slots). */
/* Thor: photo windows of IMAGERY_FINE_N x IMAGERY_FINE_N fine tiles (2048 m) and
   IMAGERY_COARSE_N x IMAGERY_COARSE_N coarse tiles (8192 m), set by tools/build_android.py;
   64 slots (36 fine), pins a 64-bit mask. The 3DS keeps 2 x 2 and 2 x 2 in 24 slots.
   IMAGERY_PARTIAL: a window uses the tiles the catalog has (a missing fine tile shows
   its coarse photo, a missing coarse tile the procedural ground) instead of all or none. */
#ifndef IMAGERY_FINE_N
#define IMAGERY_FINE_N 2
#endif
#ifndef IMAGERY_COARSE_N
#define IMAGERY_COARSE_N 2
#endif
#define IMAGERY_FINE_TILES (IMAGERY_FINE_N*IMAGERY_FINE_N)
#define IMAGERY_COARSE_TILES (IMAGERY_COARSE_N*IMAGERY_COARSE_N)
#define STREAM_WINDOW_KEYS (IMAGERY_FINE_TILES+IMAGERY_COARSE_TILES)
/* Thor: slot counts come from tools/build_android.py (up to 128 slots, 128-bit pins;
   window masks 64-bit, so at most 64 tiles per tier). */
#ifdef CF_ANDROID
#ifndef STREAM_SLOTS
#define STREAM_SLOTS 64
#endif
#ifndef STREAM_FINE_SLOTS
#define STREAM_FINE_SLOTS 36
#endif
typedef unsigned __int128 StreamPins;
typedef unsigned long long StreamMask;
#else
#define STREAM_SLOTS 24
#define STREAM_FINE_SLOTS 10
typedef unsigned StreamPins;
typedef unsigned StreamMask;
#endif
#define STREAM_PIN(slot) ((StreamPins)1<<(slot))
#define STREAM_GPU_BUDGET (10u*1024u*1024u)
#ifndef STREAM_UPLOAD_BUDGET
#define STREAM_UPLOAD_BUDGET 65536u
#endif
/* Android (Thor) packs may hold 4096 px fine tiles (CFSTRM17, 0.5 m/px, same
   ground as the 1024 px tile). Slots there hold the largest size and each
   tile's own size comes from its header (streamHeaderPayload/Dimension). */
#ifdef CF_ANDROID
#define STREAM_FINE_MAX_DIMENSION 4096
#define STREAM_FINE_MAX_BYTES 11184800u
#define STREAM_FINE_2048_BYTES 2796192u /* 4096 px chain minus its 8388608-byte top level */
unsigned streamHeaderPayload(const unsigned char *header);
int streamHeaderDimension(const unsigned char *header);
#endif
typedef struct {int tier,x,y;} StreamKey;
/* keys/slots: fine tiles first (row-major from the south-west), then coarse. Masks: tiles in use. */
typedef struct {Vec fine,coarse;StreamKey keys[STREAM_WINDOW_KEYS];int slots[STREAM_WINDOW_KEYS];int detailed;StreamMask fineMask,coarseMask;} StreamWindow;
void streamWindow(Vec pos,StreamWindow *w);
int streamKeyEqual(StreamKey a,StreamKey b);
int streamCatalogHas(const unsigned char *data,unsigned bytes,StreamKey key);
unsigned streamTileBytes(StreamKey key);
int streamHeaderValid(const unsigned char *header,unsigned bytes,StreamKey key);
#endif
