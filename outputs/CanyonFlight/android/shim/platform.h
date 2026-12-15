/* 3DMicroFlight Android port: state shared between the Android front end
   (android/app/android_main.c) and the libctru/citro shims. */
#ifndef CF_PLATFORM_H
#define CF_PLATFORM_H
#include <stdint.h>
#include <stdbool.h>

/* Input as the 3DS code sees it: key bits (KEY_*), circle pad and C-stick
   in 3DS units (+/-156, y up), touch in 320x240 lower-screen pixels. */
typedef struct {
 uint32_t held;      /* buttons currently down */
 uint32_t pressed;   /* buttons that went down since the last hidScanInput */
 float circleX,circleY,cstickX,cstickY,triggerL,triggerR;
 int touching,touchX,touchY,touchPressed;
 /* single-screen touch controls (touch_controls.c): throttleSet 0..1 while the slider is held, else -1;
    the game writes its throttle and counts flight frames so the slider and layout follow it */
 float throttleSet,throttleNow;int flightFrame;
 /* heads-up readouts for the small-phone layout (main.c): knots CAS, feet, degrees, feet per minute */
 float hudIas,hudAltitude,hudHeading,hudVerticalSpeed;
 /* strip layout buttons above the view (main.c): gear -1 fixed, 0 up, 1 down, 2 moving;
    flap detent selected (name or percent); 1 = outside view, 0 = cockpit */
 int hudGear,hudExterior,hudApOpen,hudApOn;char hudFlaps[12];
 /* look crosshair (touch_controls.c): a quick tap asks the game to centre the view */
 int viewReset;
} CfInput;
extern CfInput cfInput;

/* Smooth text: glyph atlas (alpha, w x h) rasterised by MainActivity with an
   Android system font. meta: cellW, cellH, baseline, capHeight, columns, padX,
   then the advance of ASCII 32..126 (95 values), all in atlas pixels. */
extern unsigned char *cfFontAtlas;extern int cfFontW,cfFontH;extern float cfFontMeta[6+96]; /* glyph 95 (code 127) = degree sign */

/* GLES context minor version (android_main.c initEgl): 2 on GLES 3.2, 0 on a
   GLES 3.0 device (or with the files/gles30 flag file). c3d.c cfShaderSource
   turns the "#version 320 es" shaders into "#version 300 es" when it is 0. */
extern int cfGlesMinor;
void cfShaderSource(unsigned shader,const char *src);

/* App data folder (no trailing slash). */
extern char cfDataPath[512];

/* Processes pending Android events; returns 0 once the app should quit.
   Blocks while the app is in the background. */
int cfPumpEvents(void);
/* Shows the finished top and lower screen images (C3D_FrameEnd). */
void cfPresent(unsigned topFbo,int topW,int topH,unsigned bottomFbo,int bottomW,int bottomH);
/* Pixel size of the offscreen images the screens are drawn into. */
void cfScreenPixels(int screen,int *w,int *h);

/* c3d.c: called by GSPGPU_FlushDataCache so textures written with memcpy
   (the scenery stream) are re-uploaded at their next bind. */
void cfTexCacheFlush(const void *addr,uint32_t size);
/* c3d.c: per-pixel aircraft lighting (Thor). View-space unit vectors; colours
   0..1+; params = {specular, shininess, ambient scale, reflection}. NULL turns
   it off (back to the 3DS baked light and TexEnv). */
typedef struct {float sun[3],sunColor[3],sky[3],ground[3],up[3],params[4];} CfAircraftLight;
void cfSetAircraftLighting(const CfAircraftLight *light);
/* c3d.c: landing/taxi light on world surfaces. View space: pos.xyz + range
   (m) in pos[3], unit dir + cos(beam half-angle) in dir[3], rgb + strength
   in color (strength 0 = off). */
typedef struct {float pos[4],dir[4],color[4];} CfSpotLight;
void cfSetSpotLight(const CfSpotLight *spot);
/* c3d.c: offscreen display canvases (cockpit glass). Draw with citro2d after
   C2D_SceneBegin(target) in logical units; cfDisplayFinish() makes the image
   available as cfDisplayTexture() (bind with C3D_TexBind; v = 0 at the top). */
#define CF_SCREEN_DISPLAY 100
struct C3D_RenderTarget *cfCurrentTarget(void);
struct C3D_RenderTarget;struct C3D_Tex;
struct C3D_RenderTarget *cfDisplayTargetCreate(int logicalW,int logicalH,int pixelW,int pixelH);
struct C3D_Tex *cfDisplayTexture(struct C3D_RenderTarget *target);
void cfDisplayFinish(struct C3D_RenderTarget *target);
/* objects.c: instanced trees (kind 0) and buildings (kind 1) per streamed tile.
   Instance: i0 = tile-relative east, north, absolute height, yaw; i1 = size
   (x, y, z) and a flag (trees: 1 = conifer); c0 crown/roof, c1 trunk/wall. */
#define CF_OBJECT_SLOTS 96
#define PI_F 3.14159265f
typedef struct {float i0[4],i1[4];unsigned char c0[4],c1[4];} CfObjectInstance;
typedef struct {float projection[16],view[16],sun[3],sunColor[3],sky[3],ground[3],tint[3],night;} CfObjectView; /* rows; view maps world - eye */
typedef struct {int slot,trees,buildings;float origin[3];int prisms;} CfObjectDraw; /* origin = tile corner - eye; prisms: indices to draw */
void cfObjectsUpload(int slot,const CfObjectInstance *trees,int treeCount,const CfObjectInstance *buildings,int buildingCount);
/* Buildings of real outline (lidar areas), as indexed triangles: p tile-relative east, north and
   absolute z; part 0 wall, 1 roof; i0 = along the wall (m), height above the building's ground (m),
   its tier's top (m), seed; c0 roof (a < 255: Strip hotel, as CfObjectInstance), c1 wall. */
typedef struct {float p[3],n[3],part,i0[4];unsigned char c0[4],c1[4];} CfPrismVertex;
void cfObjectsUploadPrisms(int slot,const CfPrismVertex *vertices,int vertexCount,const unsigned *indices,int indexCount);
void cfObjectsRelease(int slot);
void cfObjectsDraw(const CfObjectView *view,const CfObjectDraw *draws,int count);
/* Landmarks (source/thor_landmarks.c): primitives of kind 1 box, 2 cylinder, 3 sphere
   (unit size, centred in x/y, z 0..1). i1.w tilts the shape's z axis towards +x (radians,
   before the yaw); c1.a is the top taper (255 = none, else a/100 of the base width).
   stretch scales east to match the scenery frame (cos of the frame latitude / cos lat). */
#define CF_LANDMARK_SLOTS 32
void cfLandmarkUpload(int slot,const CfObjectInstance *const prims[3],const int counts[3]);
typedef struct {int slot;float origin[3],stretch;} CfLandmarkDraw; /* origin = landmark anchor - eye */
void cfLandmarksDraw(const CfObjectView *view,const CfLandmarkDraw *draws,int count);
void cfC2DFlush(void);void cfApplyDepthState(void);
/* c2d.c: draw a full-colour texture (e.g. cfDisplayTexture) into the current 2D scene. */
void cfC2DDrawTexture(struct C3D_Tex *tex,float x,float y,float w,float h,uint32_t tint);
/* c3d.c: linear-memory blocks the game draws from are mirrored in GL buffers;
   flushed ranges are re-uploaded before the next draw that reads them. */
void cfLinearRegister(const void *base,size_t size);
void cfLinearUnregister(const void *base);
void cfLinearFlush(const void *addr,uint32_t size);
void cfLog(const char *fmt,...);
#endif
