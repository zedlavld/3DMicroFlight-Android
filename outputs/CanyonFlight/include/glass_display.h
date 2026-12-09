#ifndef GLASS_DISPLAY_H
#define GLASS_DISPLAY_H
/* 3DMicroFlight Thor (Android): cockpit glass in the style of an integrated
   flight deck (PFD + MFD), drawn with citro2d into offscreen display textures
   and placed on the panel screens. Only simulated data is shown: no radios,
   fuel or engine temperatures are invented. Original artwork. */
#include "flight.h"
#include "autopilot.h"
enum {GLASS_PFD,GLASS_MFD,GLASS_BOTTOM,GLASS_COUNT}; /* GLASS_BOTTOM: PFD for the lower screen */
/* Panel aspect (width / height) of each cockpit style's screens. */
float glassAspect(int cockpitStyle);
/* Main loop: the autopilot panel state the PFD annunciates. */
void glassSetAutopilot(const ApPanel *panel);
/* Draw both displays for this frame (once per frame; restores the current
   render target). Returns 0 if the display targets are unavailable. */
int glassRender(const Flight *s);
/* Lower screen: render the PFD at width/height aspect (once per frame) and
   draw it into the current 2D scene at (x, y, w, h). */
int glassRenderBottom(const Flight *s,float aspect);
void glassDrawBottom(float x,float y,float w,float h);
/* Texture of a finished display (C3D_Tex *), NULL if unavailable. */
void *glassTexture(int which);
#endif
