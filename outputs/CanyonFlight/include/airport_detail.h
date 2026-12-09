#ifndef AIRPORT_DETAIL_H
#define AIRPORT_DETAIL_H
/* 3DMicroFlight Thor (Android): real airport layouts from OpenStreetMap
   (c) OpenStreetMap contributors, ODbL. Built by tools/build_thor_airports.py
   into thor_airports.bin (embedded). Coordinates: game east/north metres. */
#include <stdint.h>
typedef struct {int points;float width;float *pts;} TaxiLine;           /* pts: e,n pairs */
typedef struct {float e,n,de,dn,width;} HoldShort;                       /* de,dn: along the taxiway */
typedef struct {float height;int kind,points,triangles;float *pts;uint16_t *tris;} AirportBuilding; /* kind 1 hangar, 2 terminal */
typedef struct {char id[9];int lines,holds,socks,buildings;TaxiLine *line;HoldShort *hold;float *sock;AirportBuilding *building;} AirportDetail;
/* Parses the embedded data once; NULL when the airport has none. */
const AirportDetail *airportDetailFor(const char *id);
int airportDetailCount(void);
const AirportDetail *airportDetailAt(int index);
#endif
