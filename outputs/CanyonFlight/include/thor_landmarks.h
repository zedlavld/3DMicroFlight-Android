#ifndef THOR_LANDMARKS_H
#define THOR_LANDMARKS_H
/* 3DMicroFlight Thor (Android): US landmarks as simple original models built
   from boxes, struts, cylinders and spheres (source/thor_landmarks.c), drawn
   with the instanced object renderer (android/shim/objects.c). Positions,
   outlines and headings from OpenStreetMap (ODbL); sizes from published
   dimensions. */
#include "flight.h"
#include "platform.h"
/* Render thread, after the trees and buildings: builds at most one landmark per frame. */
void thorLandmarksDraw(const CfObjectView *view,Vec eye);
#endif
