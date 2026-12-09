#ifndef CAMERA_H
#define CAMERA_H
#include "flight.h"
/* Half the top screen's width in 3DS pixels at the 220 px focal length
   (400 x 240 screen). The Android build widens it to 16:9 (213.33). */
#ifndef CF_TOP_HALF_WIDTH
#define CF_TOP_HALF_WIDTH 200.f
#endif
typedef struct {int exterior;float insideYaw,insidePitch,orbitYaw,orbitPitch,distance;} View;
typedef struct {Vec eye,right,up,forward;} CameraPose;
void resetView(View *view);
void zoomView(View *view,float dt,float direction);
void moveView(View *view,float dt,float stickX,float stickY);
CameraPose makeCamera(const Flight *flight,const View *view);
Vec pilotEyeWorld(const Flight *flight);
void aircraftViewRows(const Flight *flight,const CameraPose *camera,float rows[4][4]);
void cameraViewRows(const CameraPose *camera,Vec anchor,float rows[4][4]);
Vec projectCamera(const CameraPose *camera,Vec world);
int cameraSphereVisible(const CameraPose *camera,Vec center,float radius,float iod,float convergence);
void stereoProjectionTerms(float signedIod,float convergence,float scale,float *z,float *w);
#endif
