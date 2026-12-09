/* 3DMicroFlight Android port: force-included into every shared source file.
   The game opens files by their 3DS paths (sdmc:/3ds/<folder>/...); these
   wrappers map them into the app's data folder on the device
   (/sdcard/Android/data/com.threedmicroflight.app/files/). */
#ifndef CF_ANDROID_H
#define CF_ANDROID_H
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
FILE *cf_fopen(const char *path,const char *mode);
int cf_mkdir(const char *path,mode_t mode);
int cf_remove(const char *path);
int cf_rename(const char *from,const char *to);
/* Maps a 3DS path into out (size bytes); other paths are copied unchanged. */
const char *cf_map_path(const char *path,char *out,size_t size);
/* Lower screen height in 3DS pixels: the Thor panel is 1240 x 1080, i.e. 320 x 279. */
#define CF_BOTTOM_H 279
#define fopen cf_fopen
#define mkdir cf_mkdir
#define remove cf_remove
#define rename cf_rename
#endif
