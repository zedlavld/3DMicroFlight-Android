/* 3DMicroFlight Android: graphics quality levels (android/shim/quality.c).
   High is the AYN Thor look; Medium, Low and Very low trade detail for frame
   rate on other phones and tablets (Very low: entry tablets, Mali-G57 MC1). The level is picked on first start from the GPU
   name and a short in-flight benchmark, saved in files/quality.txt, changed
   from Audio & controls, and stepped down when the frame rate stays low or
   Android reports thermal throttling. */
#ifndef CF_QUALITY_H
#define CF_QUALITY_H
enum {CF_QUALITY_VERY_LOW,CF_QUALITY_LOW,CF_QUALITY_MEDIUM,CF_QUALITY_HIGH,CF_QUALITY_LEVELS};
typedef struct {
 const char *name;
 float renderScale;   /* top image size (fraction of cfScreenPixels) */
 int msaa;            /* samples on the top image */
 float anisotropy;    /* cap on anisotropic filtering */
 int photoBaseLevel;  /* 4096 px photo tiles: mip levels skipped (1 = 2048 px, a quarter of the memory) */
 float treeFull,treeLast; /* m from the tile: all trees, then thinning out to none */
 float buildingLast;  /* m: buildings and lidar prisms drawn within */
 float landmarkScale; /* landmark draw radius factor */
 float lightScale;    /* city-light detail rings factor */
 float glassScale;    /* cockpit glass (PFD/MFD) image pixels per screen unit (480 units high) */
 int glassSamples;    /* MSAA on the glass images */
 float glassHz;       /* glass redraws per second (0: every frame) */
} CfQualitySettings;
const CfQualitySettings *cfQuality(void);
int cfQualityLevel(void);
const char *cfQualityName(int level);
/* GL thread, context current (C3D_Init): reads files/quality.txt or guesses from the GPU name. */
void cfQualityInit(const char *renderer);
/* User choice from the menu: applies and saves; no further automatic changes up. */
void cfQualitySet(int level);
/* Once per game frame. frameMs: wall time; gpuMs: GPU time (0 if unknown);
   flying: a normal flight frame (no menu, pause, loading hold or autotest). */
void cfQualityFrame(float frameMs,float gpuMs,int flying);
void cfQualityScenery(float ms); /* last frame's scenery stream + build time */
/* Short notice ("Graphics: Medium (auto)") while it should be shown, else NULL. */
const char *cfQualityNotice(void);
/* 1 while files/quality_override.txt pins the settings (measurements). */
int cfQualityPinned(void);
/* c3d.c: GPU time of the last finished frame (ms; 0 without timer queries). */
float cfGpuFrameMs(void);
#endif
