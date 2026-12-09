#ifndef COCKPIT_MATERIALS_H
#define COCKPIT_MATERIALS_H
/* Thor (Android) cockpit surface textures: see source/cockpit_materials.c. */
#ifdef CF_ANDROID
#include <citro3d.h>
int cockpitMaterialsInit(void);
void cockpitMaterialsFree(void);
C3D_Tex *cockpitMaterialTexture(int material); /* NULL for COCKPIT_MAT_PLAIN or before init */
float cockpitMaterialRepeat(int material);     /* metres per texture repeat */
#endif
#endif
