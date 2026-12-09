/* 3DMicroFlight Android port: the subset of citro2d the shared code uses
   (android/shim/c2d.c). Coordinates stay in 3DS screen pixels (400x240 top,
   320x240 bottom); text is drawn with the game's own pixel-font glyphs. */
#ifndef CF_SHIM_CITRO2D_H
#define CF_SHIM_CITRO2D_H
#include "citro3d.h"

static inline u32 C2D_Color32(u8 r,u8 g,u8 b,u8 a){return r|(g<<8)|(b<<16)|((u32)a<<24);}
static inline u32 C2D_Color32f(float r,float g,float b,float a){return C2D_Color32((u8)(r*255),(u8)(g*255),(u8)(b*255),(u8)(a*255));}

bool C2D_Init(size_t maxObjects);
void C2D_Fini(void);
void C2D_Prepare(void);
void C2D_Flush(void);
C3D_RenderTarget *C2D_CreateScreenTarget(gfxScreen_t screen,gfx3dSide_t side);
void C2D_SceneBegin(C3D_RenderTarget *target);
static inline void C2D_TargetClear(C3D_RenderTarget *target,u32 color){C3D_RenderTargetClear(target,C3D_CLEAR_COLOR,__builtin_bswap32(color),0);}

bool C2D_DrawTriangle(float x0,float y0,u32 clr0,float x1,float y1,u32 clr1,float x2,float y2,u32 clr2,float depth);
bool C2D_DrawRectSolid(float x,float y,float z,float w,float h,u32 clr);
bool C2D_DrawLine(float x0,float y0,u32 clr0,float x1,float y1,u32 clr1,float thickness,float depth);
bool C2D_DrawEllipseSolid(float x,float y,float z,float w,float h,u32 clr);

typedef struct {u16 width,height;float left,top,right,bottom;} Tex3DS_SubTexture;
typedef struct {C3D_Tex *tex;const Tex3DS_SubTexture *subtex;} C2D_Image;
typedef struct {u32 color;float blend;} C2D_Tint;
typedef struct {C2D_Tint corners[4];} C2D_ImageTint;
static inline void C2D_PlainImageTint(C2D_ImageTint *tint,u32 color,float blend){for(int i=0;i<4;i++){tint->corners[i].color=color;tint->corners[i].blend=blend;}}
bool C2D_DrawImageAt(C2D_Image img,float x,float y,float depth,const C2D_ImageTint *tint,float scaleX,float scaleY);
bool C2D_DrawImageAtRotated(C2D_Image img,float x,float y,float depth,float angle,const C2D_ImageTint *tint,float scaleX,float scaleY);

typedef struct C2D_TextBuf_s *C2D_TextBuf;
typedef struct {const char *text;C2D_TextBuf buf;} C2D_Text;
enum {C2D_AtBaseline=1,C2D_WithColor=2,C2D_AlignLeft=0,C2D_AlignRight=4,C2D_AlignCenter=8};
C2D_TextBuf C2D_TextBufNew(size_t maxGlyphs);
void C2D_TextBufDelete(C2D_TextBuf buf);
void C2D_TextBufClear(C2D_TextBuf buf);
const char *C2D_TextParse(C2D_Text *text,C2D_TextBuf buf,const char *str);
static inline void C2D_TextOptimize(const C2D_Text *text){(void)text;}
void C2D_TextGetDimensions(const C2D_Text *text,float scaleX,float scaleY,float *outWidth,float *outHeight);
void C2D_DrawText(const C2D_Text *text,u32 flags,float x,float y,float z,float scaleX,float scaleY,...);
#endif
