/* 3DMicroFlight Android port: citro2d subset on OpenGL ES (see
   include/citro2d.h). Shapes are batched in 3DS screen pixels and drawn in
   order with citro3d draws (every citro3d state change flushes the batch).
   Text uses the game's own 5x7 pixel-font glyphs (pixel_font_glyphs.h),
   scaled so that scale 0.36 gives the 7 px cap height of the 3DS system
   font at that size. */
#include <citro2d.h>
#include <GLES3/gl32.h>
#include <stdarg.h>
#include "platform.h"
#include "pixel_font_glyphs.h"

void cfApplyDepthState(void);
void cfBindTexture(int unit,C3D_Tex *tex);
void cfBindTarget(C3D_RenderTarget *t);
C3D_RenderTarget *cfCurrentTarget(void);

typedef struct {float x,y,u,v;u8 r,g,b,a;float textured;} Vertex2D;
#define BATCH_VERTICES 24000
static Vertex2D batch[BATCH_VERTICES];static int batchCount;static C3D_Tex *batchTexture;
static GLuint program,vbo,vao;static GLint locScreen,locTex;static float screenW=400,screenH=240,screenLeft;
#ifndef CF_TOP_HALF_WIDTH
#define CF_TOP_HALF_WIDTH 200.f
#endif
static C3D_Tex smoothFont;static int smoothReady;
static C3D_Tex fontTexture;static Tex3DS_SubTexture fontGlyphs[PF_COUNT];static int fontReady;

static const char *vs2d=
"#version 320 es\nprecision highp float;\n"
"uniform vec3 screen;\n"
"layout(location=0) in vec2 pos;layout(location=1) in vec2 uv;layout(location=2) in vec4 color;layout(location=3) in float textured;\n"
"out vec2 vuv;out vec4 vcolor;out float vtex;\n"
"void main(){gl_Position=vec4((pos.x-screen.z)/screen.x*2.0-1.0,1.0-pos.y/screen.y*2.0,0.0,1.0);vuv=uv;vcolor=color;vtex=textured;}\n";
static const char *fs2d=
"#version 320 es\nprecision highp float;\n"
"uniform sampler2D tex;in vec2 vuv;in vec4 vcolor;in float vtex;out vec4 fragColor;\n"
"void main(){vec4 t=texture(tex,vec2(vuv.x,1.0-vuv.y));fragColor=vtex>1.5?t*vcolor:vtex>0.5?vec4(vcolor.rgb,vcolor.a*t.a):vcolor;}\n";

static GLuint compile2d(GLenum type,const char *src){
 GLuint s=glCreateShader(type);glShaderSource(s,1,&src,NULL);glCompileShader(s);GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
 if(!ok){char log[1024];glGetShaderInfoLog(s,sizeof(log),NULL,log);cfLog("2D shader: %s",log);}
 return s;
}
static void setFontTexel(u32 *data,int x,int y){
 unsigned tile=((y>>3)*(128>>3)+(x>>3))*64;unsigned m=(x&1)|((y&1)<<1)|((x&2)<<1)|((y&2)<<2)|((x&4)<<2)|((y&4)<<3);data[tile+m]=0xFFFFFFFFu;
}
bool C2D_Init(size_t maxObjects){
 (void)maxObjects;
 GLuint v=compile2d(GL_VERTEX_SHADER,vs2d),f=compile2d(GL_FRAGMENT_SHADER,fs2d);
 program=glCreateProgram();glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);glDeleteShader(v);glDeleteShader(f);
 GLint ok=0;glGetProgramiv(program,GL_LINK_STATUS,&ok);if(!ok){cfLog("2D program link failed");return false;}
 locScreen=glGetUniformLocation(program,"screen");locTex=glGetUniformLocation(program,"tex");
 glGenVertexArrays(1,&vao);glGenBuffers(1,&vbo);glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);
 glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,sizeof(Vertex2D),(void*)offsetof(Vertex2D,x));
 glEnableVertexAttribArray(1);glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(Vertex2D),(void*)offsetof(Vertex2D,u));
 glEnableVertexAttribArray(2);glVertexAttribPointer(2,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(Vertex2D),(void*)offsetof(Vertex2D,r));
 glEnableVertexAttribArray(3);glVertexAttribPointer(3,1,GL_FLOAT,GL_FALSE,sizeof(Vertex2D),(void*)offsetof(Vertex2D,textured));
 glBindVertexArray(0);
 /* Text atlas: same layout as pixel_font.c (128x64, 6x10 cells). */
 if(C3D_TexInit(&fontTexture,128,64,GPU_RGBA8)){
  for(int i=0;i<PF_COUNT;i++){int cx=(i%21)*6,cy=(i/21)*10,w=pfWidth[i];
   for(int y=0;y<PF_ROWS;y++)for(int x=0;x<w;x++)if(pfRows[i][y]&(1<<x))setFontTexel((u32*)fontTexture.data,cx+x,cy+y);
   fontGlyphs[i]=(Tex3DS_SubTexture){(u16)(w?w:1),PF_ROWS,cx/128.f,1-cy/64.f,(cx+(w?w:1))/128.f,1-(cy+PF_ROWS)/64.f};}
  C3D_TexFlush(&fontTexture);C3D_TexSetFilter(&fontTexture,GPU_NEAREST,GPU_NEAREST);fontReady=1;
 }
 if(cfFontAtlas&&cfFontW>0&&cfFontH>0){
  unsigned char *rgba=malloc((size_t)cfFontW*cfFontH*4);
  if(rgba){for(int i=0;i<cfFontW*cfFontH;i++){rgba[i*4]=rgba[i*4+1]=rgba[i*4+2]=255;rgba[i*4+3]=cfFontAtlas[i];}
   GLuint name;glGenTextures(1,&name);glBindTexture(GL_TEXTURE_2D,name);glPixelStorei(GL_UNPACK_ALIGNMENT,1);
   glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,cfFontW,cfFontH,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba);glGenerateMipmap(GL_TEXTURE_2D);
   glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
   glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
   free(rgba);memset(&smoothFont,0,sizeof(smoothFont));smoothFont.glName=name;smoothFont.width=(u16)cfFontW;smoothFont.height=(u16)cfFontH;smoothReady=1;}
 }
 cfLog("text: %s",smoothReady?"system font atlas":"pixel font");
 return true;
}
void C2D_Fini(void){if(fontReady){C3D_TexDelete(&fontTexture);fontReady=0;}}

void cfC2DFlush(void){
 if(!batchCount)return;
 C3D_RenderTarget *t=cfCurrentTarget();
 if(!t||!t->fbo){batchCount=0;return;}
 int n=batchCount;batchCount=0; /* before any GL call that could re-enter */
 glUseProgram(program);glUniform3f(locScreen,screenW,screenH,screenLeft);glUniform1i(locTex,0);
 cfBindTexture(0,batchTexture);
 cfApplyDepthState();
 glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);
 glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)n*sizeof(Vertex2D),batch,GL_STREAM_DRAW);
 glDrawArrays(GL_TRIANGLES,0,n);glBindVertexArray(0);
}
void cfC2DTargetChanged(void){
 /* The Thor's top screen is wider than the 3DS one: the 400 px layout stays
    centred and the extra width shows on both sides. */
 C3D_RenderTarget *t=cfCurrentTarget();
 if(t){screenH=(float)t->height;if(t->screen==GFX_TOP){screenW=2*CF_TOP_HALF_WIDTH;screenLeft=200-CF_TOP_HALF_WIDTH;}else{screenW=(float)t->width;screenLeft=0;}}
}
void C2D_Prepare(void){cfC2DFlush();}
void C2D_Flush(void){cfC2DFlush();}
C3D_RenderTarget *C2D_CreateScreenTarget(gfxScreen_t screen,gfx3dSide_t side){
 C3D_RenderTarget *t=C3D_RenderTargetCreate(screen==GFX_TOP?240:CF_BOTTOM_H,screen==GFX_TOP?400:320,GPU_RB_RGBA8,GPU_RB_DEPTH24_STENCIL8);
 if(t)C3D_RenderTargetSetOutput(t,screen,side,0);
 return t;
}
void C2D_SceneBegin(C3D_RenderTarget *target){cfBindTarget(target);cfC2DTargetChanged();}

static Vertex2D *reserve(int n,C3D_Tex *tex){
 if(tex!=batchTexture||batchCount+n>BATCH_VERTICES){cfC2DFlush();batchTexture=tex;}
 Vertex2D *v=batch+batchCount;batchCount+=n;return v;
}
static Vertex2D vtx(float x,float y,u32 c){Vertex2D v={x,y,0,0,(u8)(c&255),(u8)((c>>8)&255),(u8)((c>>16)&255),(u8)(c>>24),0};return v;}
bool C2D_DrawTriangle(float x0,float y0,u32 c0,float x1,float y1,u32 c1,float x2,float y2,u32 c2,float depth){
 (void)depth;Vertex2D *v=reserve(3,batchTexture);v[0]=vtx(x0,y0,c0);v[1]=vtx(x1,y1,c1);v[2]=vtx(x2,y2,c2);return true;
}
bool C2D_DrawRectSolid(float x,float y,float z,float w,float h,u32 c){
 (void)z;Vertex2D *v=reserve(6,batchTexture);
 v[0]=vtx(x,y,c);v[1]=vtx(x+w,y,c);v[2]=vtx(x+w,y+h,c);v[3]=vtx(x,y,c);v[4]=vtx(x+w,y+h,c);v[5]=vtx(x,y+h,c);return true;
}
bool C2D_DrawLine(float x0,float y0,u32 c0,float x1,float y1,u32 c1,float thickness,float depth){
 (void)depth;float dx=x1-x0,dy=y1-y0,len=sqrtf(dx*dx+dy*dy);if(len<=0)return true;
 float nx=-dy/len*thickness*.5f,ny=dx/len*thickness*.5f;Vertex2D *v=reserve(6,batchTexture);
 v[0]=vtx(x0+nx,y0+ny,c0);v[1]=vtx(x1+nx,y1+ny,c1);v[2]=vtx(x1-nx,y1-ny,c1);v[3]=vtx(x0+nx,y0+ny,c0);v[4]=vtx(x1-nx,y1-ny,c1);v[5]=vtx(x0-nx,y0-ny,c0);return true;
}
bool C2D_DrawEllipseSolid(float x,float y,float z,float w,float h,u32 c){
 (void)z;enum {SEG=40};float cx=x+w*.5f,cy=y+h*.5f;Vertex2D *v=reserve(SEG*3,batchTexture);
 for(int i=0;i<SEG;i++){float a=i*6.2831853f/SEG,b=(i+1)*6.2831853f/SEG;
  v[i*3]=vtx(cx,cy,c);v[i*3+1]=vtx(cx+cosf(a)*w*.5f,cy+sinf(a)*h*.5f,c);v[i*3+2]=vtx(cx+cosf(b)*w*.5f,cy+sinf(b)*h*.5f,c);}
 return true;
}
static void quad(C3D_Tex *tex,float x,float y,float w,float h,float l,float t,float r,float b,u32 c){
 Vertex2D *v=reserve(6,tex);Vertex2D q[4]={vtx(x,y,c),vtx(x+w,y,c),vtx(x+w,y+h,c),vtx(x,y+h,c)};
 q[0].u=l;q[0].v=t;q[1].u=r;q[1].v=t;q[2].u=r;q[2].v=b;q[3].u=l;q[3].v=b;
 for(int i=0;i<4;i++)q[i].textured=1;
 v[0]=q[0];v[1]=q[1];v[2]=q[2];v[3]=q[0];v[4]=q[2];v[5]=q[3];
}
/* Thor: a full-colour texture (cockpit display image) over (x,y,w,h); the
   texture's top row (v = 0 here) at the top. Fonts use alpha-only mode 1. */
void cfC2DDrawTexture(C3D_Tex *tex,float x,float y,float w,float h,u32 tint){
 if(!tex)return;quad(tex,x,y,w,h,0,0,1,1,tint);for(int i=1;i<=6;i++)batch[batchCount-i].textured=2;
}
bool C2D_DrawImageAt(C2D_Image img,float x,float y,float depth,const C2D_ImageTint *tint,float sx,float sy){
 (void)depth;if(!img.tex||!img.subtex)return false;u32 c=tint?tint->corners[0].color:0xFFFFFFFF;
 quad(img.tex,x,y,img.subtex->width*sx,img.subtex->height*sy,img.subtex->left,img.subtex->top,img.subtex->right,img.subtex->bottom,c);return true;
}
/* As citro2d: (x,y) is the image centre, angle in radians (clockwise on screen). */
bool C2D_DrawImageAtRotated(C2D_Image img,float x,float y,float depth,float angle,const C2D_ImageTint *tint,float sx,float sy){
 (void)depth;if(!img.tex||!img.subtex)return false;u32 c=tint?tint->corners[0].color:0xFFFFFFFF;const Tex3DS_SubTexture *t=img.subtex;
 float hw=t->width*sx*.5f,hh=t->height*sy*.5f,ca=cosf(angle),sa=sinf(angle);
 const float px[4]={-hw,hw,hw,-hw},py[4]={-hh,-hh,hh,hh},u[4]={t->left,t->right,t->right,t->left},v[4]={t->top,t->top,t->bottom,t->bottom};Vertex2D q[4];
 for(int i=0;i<4;i++){q[i]=vtx(x+px[i]*ca-py[i]*sa,y+px[i]*sa+py[i]*ca,c);q[i].u=u[i];q[i].v=1-v[i];q[i].textured=2;} /* full colour; 3DS v runs bottom-up */
 Vertex2D *o=reserve(6,img.tex);o[0]=q[0];o[1]=q[1];o[2]=q[2];o[3]=q[0];o[4]=q[2];o[5]=q[3];return true;
}

/* ------------------------------------------------------------------ text */
struct C2D_TextBuf_s {size_t size,used;char data[];};
C2D_TextBuf C2D_TextBufNew(size_t maxGlyphs){size_t n=maxGlyphs*8+1024;C2D_TextBuf b=malloc(sizeof(*b)+n);if(b){b->size=n;b->used=0;}return b;}
void C2D_TextBufDelete(C2D_TextBuf buf){free(buf);}
void C2D_TextBufClear(C2D_TextBuf buf){if(buf)buf->used=0;}
const char *C2D_TextParse(C2D_Text *text,C2D_TextBuf buf,const char *str){
 size_t n=strlen(str)+1;text->buf=buf;
 if(buf&&buf->used+n<=buf->size){memcpy(buf->data+buf->used,str,n);text->text=buf->data+buf->used;buf->used+=n;}
 else {static char overflow[8][256];static int k;k=(k+1)&7;snprintf(overflow[k],sizeof(overflow[k]),"%s",str);text->text=overflow[k];}
 return text->text+n-1;
}
#define FONT_PIXELS_PER_SCALE (1.f/.36f)
static int glyphIndex(unsigned char c){return c>=PF_FIRST&&c<PF_FIRST+PF_COUNT&&pfWidth[c-PF_FIRST]?c-PF_FIRST:-1;}
/* Smooth font: atlas pixels -> 3DS pixels, cap height 7 px at scale 0.36. */
static float smoothK(float scale){return scale*FONT_PIXELS_PER_SCALE*7.f/cfFontMeta[3];}
static float lineWidth(const char *s,float scale){
 if(smoothReady){float k=smoothK(scale),w=0;for(;*s&&*s!='\n';s++){unsigned char c=(unsigned char)*s;w+=(c>=32&&c<128?cfFontMeta[6+c-32]:cfFontMeta[6])*k;}return w;}
 float px=scale*FONT_PIXELS_PER_SCALE,w=0;int any=0;
 for(;*s&&*s!='\n';s++){int g=glyphIndex((unsigned char)*s);w+=((g>=0?pfWidth[g]:3)+1)*px;any=1;}
 return any?w-px:0;
}
void C2D_TextGetDimensions(const C2D_Text *text,float scaleX,float scaleY,float *outWidth,float *outHeight){
 float w=0;int lines=1;const char *s=text->text?text->text:"";
 for(const char *p=s;;){float lw=lineWidth(p,scaleX);if(lw>w)w=lw;const char *nl=strchr(p,'\n');if(!nl)break;p=nl+1;lines++;}
 if(outWidth)*outWidth=w;if(outHeight)*outHeight=30.f*scaleY*lines;
}
void C2D_DrawText(const C2D_Text *text,u32 flags,float x,float y,float z,float scaleX,float scaleY,...){
 (void)z;u32 color=0xFF000000;
 if(flags&C2D_WithColor){va_list ap;va_start(ap,scaleY);color=va_arg(ap,u32);va_end(ap);}
 if(!fontReady||!text->text)return;
 float px=scaleX*FONT_PIXELS_PER_SCALE,py=scaleY*FONT_PIXELS_PER_SCALE;
 float cx=x,cy=y+scaleY*5.6f;
 if(flags&C2D_AlignRight)cx=x-lineWidth(text->text,scaleX);else if(flags&C2D_AlignCenter)cx=x-lineWidth(text->text,scaleX)*.5f;
 if(smoothReady){
  float k=smoothK(scaleX),ky=smoothK(scaleY),cw=cfFontMeta[0],ch=cfFontMeta[1],base=cfFontMeta[2],cap=cfFontMeta[3],pad=cfFontMeta[5];int cols=(int)cfFontMeta[4];
  for(const char *s=text->text;*s;s++){
   unsigned char c=(unsigned char)*s;if(c=='\n'){cx=x;cy+=30.f*scaleY;continue;}if(c<32||c>127)c='?';
   int i=c-32,col=i%cols,row=i/cols;
   if(c!=' ')quad(&smoothFont,cx-pad*k,cy-(base-cap)*ky,cw*k,ch*ky,col*cw/cfFontW,1-row*ch/cfFontH,(col+1)*cw/cfFontW,1-(row+1)*ch/cfFontH,color);
   cx+=cfFontMeta[6+i]*k;
  }
  return;
 }
 for(const char *s=text->text;*s;s++){
  if(*s=='\n'){cx=x;cy+=30.f*scaleY;continue;}
  int g=glyphIndex((unsigned char)*s);
  if(g<0){cx+=4*px;continue;}
  if(*s!=' '){const Tex3DS_SubTexture *st=&fontGlyphs[g];quad(&fontTexture,cx,cy,st->width*px,st->height*py,st->left,st->top,st->right,st->bottom,color);}
  cx+=(pfWidth[g]+1)*px;
 }
}
