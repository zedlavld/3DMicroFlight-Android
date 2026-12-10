/* 3DMicroFlight Android port: the subset of citro3d the shared renderer
   uses, emulated on OpenGL ES 3.2 by android/shim/c3d.c. Enum values follow
   citro3d/libctru so the shared code's literal 0 sources still mean
   GPU_PRIMARY_COLOR. */
#ifndef CF_SHIM_CITRO3D_H
#define CF_SHIM_CITRO3D_H
#include "3ds.h"

typedef enum {GPU_VERTEX_SHADER=0,GPU_GEOMETRY_SHADER=1} GPU_SHADER_TYPE;
typedef enum {GPU_BYTE=0,GPU_UNSIGNED_BYTE=1,GPU_SHORT=2,GPU_FLOAT=3} GPU_FORMATS;
typedef enum {GPU_TRIANGLES=0,GPU_TRIANGLE_STRIP=0x100,GPU_TRIANGLE_FAN=0x200,GPU_GEOMETRY_PRIM=0x300} GPU_Primitive_t;
typedef enum {GPU_NEVER=0,GPU_ALWAYS,GPU_EQUAL,GPU_NOTEQUAL,GPU_LESS,GPU_LEQUAL,GPU_GREATER,GPU_GEQUAL} GPU_TESTFUNC;
typedef enum {GPU_WRITE_RED=1,GPU_WRITE_GREEN=2,GPU_WRITE_BLUE=4,GPU_WRITE_ALPHA=8,GPU_WRITE_DEPTH=16,GPU_WRITE_COLOR=15,GPU_WRITE_ALL=31} GPU_WRITEMASK;
typedef enum {GPU_CULL_NONE=0,GPU_CULL_FRONT_CCW=1,GPU_CULL_BACK_CCW=2} GPU_CULLMODE;
typedef enum {GPU_NEAREST=0,GPU_LINEAR=1} GPU_TEXTURE_FILTER_PARAM;
typedef enum {GPU_CLAMP_TO_EDGE=0,GPU_CLAMP_TO_BORDER=1,GPU_REPEAT=2,GPU_MIRRORED_REPEAT=3} GPU_TEXTURE_WRAP_PARAM;
typedef enum {GPU_RGBA8=0,GPU_RGB8=1,GPU_RGBA5551=2,GPU_RGB565=3,GPU_RGBA4=4,GPU_LA8=5,GPU_HILO8=6,GPU_L8=7,GPU_A8=8,GPU_LA4=9,GPU_L4=10,GPU_A4=11,GPU_ETC1=12,GPU_ETC1A4=13} GPU_TEXCOLOR;
typedef enum {GPU_RB_RGBA8=0,GPU_RB_RGB8=1,GPU_RB_RGBA5551=2,GPU_RB_RGB565=3,GPU_RB_RGBA4=4} GPU_COLORBUF;
typedef enum {GPU_RB_DEPTH16=0,GPU_RB_DEPTH24=2,GPU_RB_DEPTH24_STENCIL8=3} GPU_DEPTHBUF;
typedef enum {GPU_PRIMARY_COLOR=0x00,GPU_FRAGMENT_PRIMARY_COLOR=0x01,GPU_FRAGMENT_SECONDARY_COLOR=0x02,GPU_TEXTURE0=0x03,GPU_TEXTURE1=0x04,GPU_TEXTURE2=0x05,GPU_TEXTURE3=0x06,
 GPU_PREVIOUS_BUFFER=0x0D,GPU_CONSTANT=0x0E,GPU_PREVIOUS=0x0F} GPU_TEVSRC;
typedef enum {GPU_TEVOP_RGB_SRC_COLOR=0x00,GPU_TEVOP_RGB_ONE_MINUS_SRC_COLOR=0x01,GPU_TEVOP_RGB_SRC_ALPHA=0x02,GPU_TEVOP_RGB_ONE_MINUS_SRC_ALPHA=0x03,
 GPU_TEVOP_RGB_SRC_R=0x04,GPU_TEVOP_RGB_ONE_MINUS_SRC_R=0x05,GPU_TEVOP_RGB_SRC_G=0x08,GPU_TEVOP_RGB_ONE_MINUS_SRC_G=0x09,GPU_TEVOP_RGB_SRC_B=0x0C,GPU_TEVOP_RGB_ONE_MINUS_SRC_B=0x0D} GPU_TEVOP_RGB;
typedef enum {GPU_TEVOP_A_SRC_ALPHA=0x00,GPU_TEVOP_A_ONE_MINUS_SRC_ALPHA=0x01,GPU_TEVOP_A_SRC_R=0x02,GPU_TEVOP_A_ONE_MINUS_SRC_R=0x03,
 GPU_TEVOP_A_SRC_G=0x04,GPU_TEVOP_A_ONE_MINUS_SRC_G=0x05,GPU_TEVOP_A_SRC_B=0x06,GPU_TEVOP_A_ONE_MINUS_SRC_B=0x07} GPU_TEVOP_A;
typedef enum {GPU_REPLACE=0x00,GPU_MODULATE=0x01,GPU_ADD=0x02,GPU_ADD_SIGNED=0x03,GPU_INTERPOLATE=0x04,GPU_SUBTRACT=0x05,GPU_DOT3_RGB=0x06,GPU_DOT3_RGBA=0x07,
 GPU_MULTIPLY_ADD=0x08,GPU_ADD_MULTIPLY=0x09} GPU_COMBINEFUNC;
typedef enum {C3D_RGB=1,C3D_Alpha=2,C3D_Both=3} C3D_TexEnvMode;
#define C3D_UNSIGNED_BYTE 0
#define C3D_UNSIGNED_SHORT 1
#define C3D_DEFAULT_CMDBUF_SIZE 0x40000
#define C3D_AspectRatioTop (400.0f/240.0f)
#define C3D_AspectRatioBot (320.0f/240.0f)
enum {C3D_CLEAR_COLOR=1,C3D_CLEAR_DEPTH=2,C3D_CLEAR_ALL=3};
enum {C3D_FRAME_SYNCDRAW=1,C3D_FRAME_NONBLOCK=2};

/* Vectors and matrices: only named fields are used by the shared code. */
typedef union {struct {float x,y,z,w;};float c[4];} C3D_FVec;
typedef C3D_FVec C3D_FQuat;
typedef union {C3D_FVec r[4];float m[16];} C3D_Mtx;
static inline C3D_FVec FVec4_New(float x,float y,float z,float w){C3D_FVec v;v.x=x;v.y=y;v.z=z;v.w=w;return v;}
void Mtx_PerspTilt(C3D_Mtx *mtx,float fovx,float invaspect,float near,float far,bool isLeftHanded);

/* Shaders: DVLB_ParseFile recognises the two embedded program tags. */
typedef struct {int kind;} DVLE_s;
typedef struct {u32 numDVLE;DVLE_s DVLE[2];int kind;} DVLB_s;
typedef struct {DVLE_s *dvle;} shaderInstance_s;
typedef struct {shaderInstance_s *vertexShader,*geometryShader;shaderInstance_s vsh,gsh;int kind;} shaderProgram_s;
DVLB_s *DVLB_ParseFile(u32 *data,u32 size);
void DVLB_Free(DVLB_s *dvlb);
Result shaderProgramInit(shaderProgram_s *sp);
Result shaderProgramFree(shaderProgram_s *sp);
Result shaderProgramSetVsh(shaderProgram_s *sp,DVLE_s *dvle);
Result shaderProgramSetGsh(shaderProgram_s *sp,DVLE_s *dvle,u8 stride);
s8 shaderInstanceGetUniformLocation(shaderInstance_s *si,const char *name);

typedef struct {int count;struct {int reg,format,n;} loader[8];} C3D_AttrInfo;
void AttrInfo_Init(C3D_AttrInfo *info);
int AttrInfo_AddLoader(C3D_AttrInfo *info,int regId,GPU_FORMATS format,int count);
typedef struct {int count;struct {const void *data;int stride,attribCount;u64 permutation;} buf[4];} C3D_BufInfo;
void BufInfo_Init(C3D_BufInfo *info);
int BufInfo_Add(C3D_BufInfo *info,const void *data,ptrdiff_t stride,int attribCount,u64 permutation);

/* Textures: data is the PICA200 memory image (8x8 Morton tiles, mip levels
   back to back); GL copies are made when the texture is flushed or when a
   cache flush touches it, and uploaded at the next bind. */
typedef struct C3D_Tex {
 void *data;u32 size;u16 width,height;GPU_TEXCOLOR fmt;int maxLevel;
 unsigned glName;int dirty,minFilter,magFilter,mipFilter,wrapS,wrapT;int hasMip;struct C3D_Tex *nextLive;
 int glBase; /* mip levels not uploaded (Android quality: photo tiles) */
} C3D_Tex;
static inline u32 C3D_TexCalcLevelSize(u32 size,int level){return size>>(2*level);}
static inline u32 C3D_TexCalcTotalSize(u32 size,int maxLevel){return (size-C3D_TexCalcLevelSize(size,maxLevel+1))*4/3;}
bool C3D_TexInit(C3D_Tex *tex,u16 width,u16 height,GPU_TEXCOLOR format);
bool C3D_TexInitMipmap(C3D_Tex *tex,u16 width,u16 height,GPU_TEXCOLOR format);
void C3D_TexDelete(C3D_Tex *tex);
void C3D_TexFlush(C3D_Tex *tex);
void C3D_TexBind(int unit,C3D_Tex *tex);
void C3D_TexSetFilter(C3D_Tex *tex,GPU_TEXTURE_FILTER_PARAM magFilter,GPU_TEXTURE_FILTER_PARAM minFilter);
void C3D_TexSetFilterMipmap(C3D_Tex *tex,GPU_TEXTURE_FILTER_PARAM filter);
void C3D_TexSetWrap(C3D_Tex *tex,GPU_TEXTURE_WRAP_PARAM wrapS,GPU_TEXTURE_WRAP_PARAM wrapT);

typedef struct {u16 srcRgb[3],srcAlpha[3];u16 opRgb[3],opAlpha[3];u16 funcRgb,funcAlpha;u32 color;u16 scaleRgb,scaleAlpha;} C3D_TexEnv;
C3D_TexEnv *C3D_GetTexEnv(int id);
void C3D_TexEnvInit(C3D_TexEnv *env);
void C3D_TexEnvSrc(C3D_TexEnv *env,C3D_TexEnvMode mode,int s1,int s2,int s3);
void C3D_TexEnvOpRgb(C3D_TexEnv *env,int o1,int o2,int o3);
void C3D_TexEnvOpAlpha(C3D_TexEnv *env,int o1,int o2,int o3);
void C3D_TexEnvFunc(C3D_TexEnv *env,C3D_TexEnvMode mode,int func);
static inline void C3D_TexEnvColor(C3D_TexEnv *env,u32 color){env->color=color;}

typedef struct C3D_LightEnv C3D_LightEnv;
static inline void C3D_LightEnvBind(C3D_LightEnv *env){(void)env;}

bool C3D_Init(size_t cmdBufSize);
void C3D_Fini(void);
void C3D_BindProgram(shaderProgram_s *program);
void C3D_SetAttrInfo(C3D_AttrInfo *info);
void C3D_SetBufInfo(C3D_BufInfo *info);
void C3D_FVUnifSet(GPU_SHADER_TYPE type,int id,float x,float y,float z,float w);
void C3D_FVUnifMtx4x4(GPU_SHADER_TYPE type,int id,const C3D_Mtx *mtx);
void C3D_DepthTest(bool enable,GPU_TESTFUNC function,GPU_WRITEMASK writemask);
void C3D_CullFace(GPU_CULLMODE mode);
void C3D_AlphaTest(bool enable,GPU_TESTFUNC function,int ref);
/* Stencil (aircraft ground shadow) and blend; the blend is always the standard alpha blend here. */
typedef enum {GPU_STENCIL_KEEP=0,GPU_STENCIL_ZERO,GPU_STENCIL_REPLACE,GPU_STENCIL_INCR,GPU_STENCIL_DECR,GPU_STENCIL_INVERT,GPU_STENCIL_INCR_WRAP,GPU_STENCIL_DECR_WRAP} GPU_STENCILOP;
typedef enum {GPU_BLEND_ADD=0} GPU_BLENDEQUATION;
typedef enum {GPU_ZERO=0,GPU_ONE,GPU_SRC_ALPHA=6,GPU_ONE_MINUS_SRC_ALPHA=7} GPU_BLENDFACTOR;
void C3D_StencilTest(bool enable,GPU_TESTFUNC function,int ref,int inputMask,int writeMask);
void C3D_StencilOp(GPU_STENCILOP sfail,GPU_STENCILOP dfail,GPU_STENCILOP pass);
static inline void C3D_AlphaBlend(GPU_BLENDEQUATION c,GPU_BLENDEQUATION a,GPU_BLENDFACTOR sc,GPU_BLENDFACTOR dc,GPU_BLENDFACTOR sa,GPU_BLENDFACTOR da){(void)c;(void)a;(void)sc;(void)dc;(void)sa;(void)da;}
void C3D_DrawArrays(GPU_Primitive_t primitive,int first,int size);
void C3D_DrawElements(GPU_Primitive_t primitive,int count,int type,const void *indices);

typedef struct {int target;void *colorBuf;} C3D_FrameBuf;
/* fbo is multisampled (4x); resolveFbo holds the finished single-sample image. */
typedef struct C3D_RenderTarget {C3D_FrameBuf frameBuf;int width,height;int screen,side,shown;unsigned fbo,color,depth,resolveFbo,resolveColor;int pixelW,pixelH,resolved;
 unsigned resolveTex;struct C3D_Tex *displayTex;int samples;} C3D_RenderTarget; /* resolveTex/displayTex: Thor display targets only */
C3D_RenderTarget *C3D_RenderTargetCreate(int width,int height,GPU_COLORBUF colorFmt,int depthFmt);
void C3D_RenderTargetSetOutput(C3D_RenderTarget *target,gfxScreen_t screen,gfx3dSide_t side,u32 transferFlags);
void C3D_RenderTargetClear(C3D_RenderTarget *target,int clearBits,u32 clearColor,u32 clearDepth);
C3D_FrameBuf *C3D_GetFrameBuf(void);
void C3D_FrameBufClear(C3D_FrameBuf *fb,int clearBits,u32 clearColor,u32 clearDepth);
bool C3D_FrameBegin(u8 flags);
void C3D_FrameSplit(u8 flags);
void C3D_DepthMap(bool bIsZBuffer,float zScale,float zOffset); /* no-op: the Thor clears depth before the cockpit */
void C3D_FrameEnd(u8 flags);
float C3D_GetProcessingTime(void);
float C3D_GetDrawingTime(void);

/* Display transfer: only the autotest screen capture uses it (RGB8 copy of
   a target, 3DS column-major layout). */
#define GX_BUFFER_DIM(w,h) (((h)<<16)|((w)&0xFFFF))
#define GX_TRANSFER_FLIP_VERT(x) ((x)<<0)
#define GX_TRANSFER_OUT_TILED(x) ((x)<<1)
#define GX_TRANSFER_RAW_COPY(x) ((x)<<3)
#define GX_TRANSFER_IN_FORMAT(x) ((x)<<8)
#define GX_TRANSFER_OUT_FORMAT(x) ((x)<<12)
#define GX_TRANSFER_SCALING(x) ((x)<<24)
enum {GX_TRANSFER_FMT_RGBA8=0,GX_TRANSFER_FMT_RGB8=1};
enum {GX_TRANSFER_SCALE_NO=0};
void C3D_SyncDisplayTransfer(u32 *inadr,u32 indim,u32 *outadr,u32 outdim,u32 flags);
#endif
