// Shared by engine.c and kern.c. kern.c holds the few loops where the time goes; the native build
// compiles it twice (SSE2 and AVX2) and picks one at start. Everything else exists once.
#include <stdint.h>
#include <stddef.h>
#include "img.h"
// Code between SMALL and FAST runs once per design, or less: it is compiled for size only
#define SMALL _Pragma("clang attribute push(__attribute__((minsize)),apply_to=function)")
#define FAST _Pragma("clang attribute pop")
typedef int32_t i32;
#define INL static inline __attribute__((always_inline))
#define cpy __builtin_memcpy
#define zero(p,n) __builtin_memset(p,0,n)
#define MIN(a,b) ((a)<(b)?(a):(b))
#define MAX(a,b) ((a)>(b)?(a):(b))
#define CLAMP(x,a,b) MIN(MAX(x,a),b)
#define HB 12 // log2 of the places where the compressor remembers what it saw
#define SEQS (1<<13)
#define LITS (1<<15)
#define NOI static __attribute__((noinline))
#define LEAN static __attribute__((minsize)) // takes almost no time: made for size only
// Deflate state: Up-filtered rows go in, bits come out at op. What was found waits as sequences: so many plain bytes (kept in lit), then length<<16|distance
typedef struct{u8*op;u64 bb;int bn,nseq,nlit;u32 apos,ad_a,ad_b;u32 lf[288],df[32],ht[1<<HB],crct[8][256];struct{int n;u32 m;}seq[SEQS+64];u8 lit[LITS+64];u8 lsym[259],lext[29],dext[30];u16 lbase[29],dbase[30];u8 ll[288],dl[32];u16 lc[288],dc[32];}Zip;
extern Zip tz_zip;
void tz_head(int last); // writes the block header and leaves the codes in ll, lc, dl, dc
#define KERNELS(F) \
F(void,fill,(u32*d,u32 c,int n)) /* opaque colour */ \
F(void,over,(u32*d,u32 c,int n)) /* translucent colour */ \
F(void,mask,(u32*d,u32 c,const u8*m,int n)) /* colour through coverage; n is rounded up to a whole vector */ \
F(void,masksrc,(u32*d,const u32*c,const u8*m,int n)) \
F(void,oversrc,(u32*d,const u32*c,u32 cov,int n)) \
F(void,scale,(u32*d,const u32*s,u32 a,int n)) /* pixels times opacity */ \
F(void,lin,(u32*d,const u32*lut,float b,float g,int n)) /* linear gradient */ \
F(void,rad,(u32*d,const u32*lut,int a,float cx,float rx,float dy,int n)) \
F(void,proj,(u32*d,const u32*lut,const float*c,int n,int radial)) /* gradient through a matrix; c = u,du,v,dv,w,dw */ \
F(void,warp,(u32*d,const u32*px,int st,int pw,int ph,const float*c,int n)) /* picture through a matrix */ \
F(void,shadow,(float*d,float*c,float p,float cw,float k,float w,int n)) /* one slice of a shadow; c keeps its profile, and k=0 uses the one that is there */ \
F(void,blur,(float*b,float*tmp,float*row,const float*k,int R,int w,int h,int ch)) \
F(void,lerp4,(float*d,const float*a,const float*b,float k,int n)) \
F(void,backrow,(u8*d,const float*t,int gw,int s,int gx0,int x,int x1)) \
F(void,mulm,(u8*d,const u8*a,const u8*b,u32 inv,int n)) \
F(void,meet,(u8*d,const u8*a,const u8*b,int n)) \
F(void,rev,(u8*d,const u8*s,int n)) /* reversed copy */ \
F(void,expand,(u8*o,const float*ln,int s,int tw)) \
F(void,hscale,(u32*d,const u32*s,const int*lo,const int16_t*w,int t,int n)) /* resize one row across; t weights per pixel */ \
F(void,vscale,(u32*d,const u32*s,int st,const int16_t*w,int t,int n)) /* and down */ \
F(void,idct8,(const int16_t*co,const u16*q,u8*o,int st)) \
F(void,up2,(u8*o,const u8*p,const u8*q,int16_t*t,int n)) \
F(void,ycc,(u32*o,const u8*y,const u8*cb,const u8*cr)) \
F(void,filter,(u8*o,const u32*c,const u32*p,int w)) /* PNG Up filter, RGB */ \
F(void,adler,(const u8*p,int n)) \
F(u32,crc,(const u8*p,u32 n,u32 c)) \
F(void,squeeze,(u8*p,int n,u32 hint)) \
F(void,flush,(int last))
#ifdef __wasm__
#define X(r,n,a) r k_##n a;
KERNELS(X)
#undef X
#define KC(n) k_##n
#else
#define X(r,n,a) r(*n)a;
typedef struct{KERNELS(X)}Kern;
#undef X
extern const Kern tz_k_sse2,tz_k_avx2,*tz_k;
#define KC(n) tz_k->n
#endif
