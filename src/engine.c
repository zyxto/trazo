// Trazo: 2D design engine. One file, no libc. Same source builds the native binary
//  and the WASM module.
//
//   text -> nodes -> layout -> display list -> 8-row bands (raster + PNG while still in cache)
//
// The pixel, blur and compression loops live in kern.c.
#include "kern.h"
#define PUB(n) n
#ifdef __wasm__
#define EXPORT(n) __attribute__((export_name(#n)))
#define MAXPX (6u<<20)
#define ARENA (24u<<20)
#define GFIRST (8u<<20)
#define OUTMAX (24u<<20)
#else
#define EXPORT(n)
#define MAXPX (32u<<20)
#define ARENA (64u<<20)
#define GFIRST GCACHE
#define OUTMAX (160u<<20)
#endif
#define VPX 8 // slack that the widest kernel may read or write past a row
#ifndef BL
#define BL 3 // log2 of the band height: 8 rows of a 1200 px canvas fit in L1
#endif
#define BH (1<<BL)

typedef u32 vw4 __attribute__((vector_size(16)));
#ifndef __wasm__
const Kern*tz_k=&tz_k_sse2;
void tz_isa(int avx2){tz_k=avx2?&tz_k_avx2:&tz_k_sse2;}
#endif
#define k_fill KC(fill)
#define k_over KC(over)
#define k_mask KC(mask)
#define k_masksrc KC(masksrc)
#define k_oversrc KC(oversrc)
// ---------- small maths (no libm) ----------
#ifdef __wasm__
#define TINY INL
#else
#define TINY static __attribute__((noinline,preserve_all)) // used in hundreds of places; the caller keeps its registers
#endif
TINY int ifl(float x){int i=(int)x;return i-(x<(float)i);}
TINY int icl(float x){int i=(int)x;return i+(x>(float)i);}
INL int rnd(float x){return ifl(x+.5f);}
INL float sq(float x){return __builtin_sqrtf(x);}
#define PI 3.14159265358979f
static float fsin(float x){
  float k=(float)rnd(x*(1/(2*PI)));x-=k*2*PI;
  if(x>PI/2)x=PI-x;else if(x<-PI/2)x=-PI-x;
  float y=x*x;return x*(1+y*(-1.6666654611e-1f+y*(8.3321608736e-3f+y*(-1.9515295891e-4f))));
}
static float fcos(float x){return fsin(x+PI/2);}
static float fatan2(float y,float x){
  float ax=x<0?-x:x,ay=y<0?-y:y,m=MAX(ax,ay);if(m==0)return 0;
  float a=MIN(ax,ay)/m,s=a*a;
  float r=((-0.0464964749f*s+0.15931422f)*s-0.327622764f)*s*a+a;
  if(ay>ax)r=PI/2-r;if(x<0)r=PI-r;return y<0?-r:r;
}
static float fpow24(float b){ // b^2.4, b in 0..1: b^2 * b^(2/5) by Newton on r^5=b^2
  float t=b*b,r=.4f+.6f*b;for(int i=0;i<9;i++){float r4=r*r*r*r;r-=(r*r4-t)/(5*r4);}return t*r;
}

// ---------- state ----------
static u8 arena[ARENA] __attribute__((aligned(64)));
static u32 ap;
// Drawn letters are kept between renders. WASM reserves less and asks for the rest only when it is needed.
#define GCACHE (32u<<20)
static u8 gc_mem[GFIRST] __attribute__((aligned(64)));
static u32 gcp;static int gfull;
static u8*gcget(u32 n){
  #ifdef __wasm__
  static u8*more;if(gcp+n>GFIRST){if(gcp<GFIRST)gcp=GFIRST;if(gcp+n>GCACHE)return 0;if(!more){long p=__builtin_wasm_memory_grow(0,(GCACHE-GFIRST)>>16);if(p<0)return 0;more=(u8*)(p<<16);}gcp+=n;return more+(gcp-n-GFIRST);}
  #else
  if(gcp+n>GCACHE)return 0;
  #endif
  gcp+=n;return gc_mem+gcp-n;
}
static char msg[1<<16];
static u32 msgn;
static int failed;
NOI void *alloc(u32 n){n=(n+63)&~63u;if(ap+n>ARENA){failed=2;ap=0;}void*p=arena+ap;ap+=n;return p;}

NOI void mc(char c){if(msgn<sizeof msg-1)msg[msgn++]=c;}
static void ms(const char*s){while(*s)mc(*s++);}
static void msn(const char*s,int n){while(n-->0)mc(*s++);}
static void mi(int v){char b[12];int n=0;if(v<0){mc('-');v=-v;}do b[n++]='0'+v%10;while(v/=10);while(n)mc(b[--n]);}
static void mf1(float v){int t=rnd(v*10);if(t<0){mc('-');t=-t;}mi(t/10);if(t%10){mc('.');mc('0'+t%10);}}
// Errors in a design are collected, so that they can all be mended in one go. The same one is said once, however many times `each` repeats it.
#define MAXERR 20
static int nerr,errl; // how many, and the line of the last one
// Values given from outside (-v, -D) are data: the signs that mean something in a design travel in them as bytes 1 to 6, and turn back into themselves when shown
static const char marks_[]="\"{}|\\$";
static int unmark(int c){return c>0&&c<7?marks_[c-1]:c;}
LEAN void cut(const char*s,int n,int max){int k=MIN(n,max);while(k<n&&k&&((u8)s[k]&0xc0)==0x80)k--;for(int i=0;i<k;i++)mc(s[i]=='\n'?' ':unmark(s[i]));if(k<n)ms("..");}
LEAN void err_(int line,const char*a,const char*s,int n,const char*pre,const char*hint,int hn,const char*post){
  if(failed)return;errl=line;u32 at=msgn;ms("error L");mi(line);mc(' ');ms(a);if(s){ms(" \"");cut(s,n,60);mc('"');}if(hint){ms(pre);msn(hint,hn);ms(post);}mc('\n');
  for(u32 i=0;i<at;){u32 e=i;while(msg[e]!='\n')e++;if(e-i==msgn-at-1){u32 k=0;while(k<e-i&&msg[i+k]==msg[at+k])k++;if(k==e-i){msgn=at;return;}}i=e+1;}
  if(++nerr==MAXERR){ms("error more than ");mi(MAXERR-1);ms(" errors: the rest was not checked\n");failed=1;}
}
static int slen(const char*s){int n=0;while(s[n])n++;return n;}
static void errf(int line,const char*a,const char*s,int n,const char*form){err_(line,a,s,n," (",form,slen(form),")");} // says how it is written
static void err(int line,const char*a,const char*s,int n){err_(line,a,s,n,0,0,0,0);}
static void fatal(int line,const char*a){err(line,a,0,0);failed=1;} // nothing sensible can follow

typedef struct{u8 kind,n;float ang;u32 c[4];}Paint; // 0 none 1 solid 2 linear 3 radial 4 image (index in c[0])
typedef struct{Paint fill,bg;float k,ls;int bi,di;u8 font,wf,own,deco;const char*s;int sl;}Sty; // part of a text: k = size over that of the whole, own = has its own paint; s: its words, for the report
// deco: 1 underline, 2 strike. bi, di: the style that asked for bg and deco, when it is one around this (-1: this one), so that they run at one height through what is nested
// ---------- fonts (TrueType, embedded) ----------
#include "unpack.h"
#define MAXF 100
typedef struct{const u8*d;u32 n,glyf,loca,hmtx,cmap,colr,cpal;int nhm,ng,longloca;float upem,asc,desc;u8 late;}Font; // late: came from a folder or the system, and serves only who asked for it
static Font fonts[MAXF];static char fname[MAXF][32];static int nfonts;
// Every read of a font goes through these: a broken or hostile file yields zeros, never a wild read.
static const u8*FD;static u32 FN;static Font*CF;
static void use(Font*f){CF=f;FD=f->d;FN=f->n;}
INL u32 g8(u32 o){return o<FN?FD[o]:0;}
INL u32 G16(u32 o){return o<FN&&o+1<FN?(u32)FD[o]<<8|FD[o+1]:0;} // inlined, for the inner loops
static __attribute__((noinline)) u32 g16(u32 o){return G16(o);}
static int gs(u32 o){return (int16_t)g16(o);}
static u32 g32(u32 o){return g16(o)<<16|g16(o+2);}
#define TAG(a,b,c,e) ((u32)a<<24|b<<16|c<<8|e)
SMALL
static u32 fdir(void){return g32(0)==TAG('t','t','c','f')?g32(12):0;}
static u32 table(const u8*d,u32 tag){(void)d;u32 o=fdir();int n=g16(o+4);for(int i=0;i<n;i++)if(g32(o+12+16*i)==tag){u32 t=g32(o+12+16*i+8);return t<FN?t:0;}return 0;}
static int font_open(Font*f,const u8*d,u32 n){ // 0 ok, 1 not a font, 2 no TrueType outlines (CFF, WOFF)
  f->d=d;f->n=n;f->late=0;use(f);u32 v=g32(fdir());if(v==TAG('O','T','T','O')||v==TAG('w','O','F','F')||v==TAG('w','O','F','2'))return 2;if(v!=0x10000&&v!=TAG('t','r','u','e'))return 1;
  u32 h=table(d,TAG('h','e','a','d')),hh=table(d,TAG('h','h','e','a')),mx=table(d,TAG('m','a','x','p')),cm=table(d,TAG('c','m','a','p'));
  f->upem=g16(h+18);f->longloca=g16(h+50);f->asc=gs(hh+4);f->desc=gs(hh+6);f->nhm=g16(hh+34);f->ng=g16(mx+4);
  f->glyf=table(d,TAG('g','l','y','f'));f->loca=table(d,TAG('l','o','c','a'));f->hmtx=table(d,TAG('h','m','t','x'));f->cmap=0;
  if(!h||!hh||!mx||!cm||!f->hmtx||f->upem<16||!f->nhm)return 1;if(!f->glyf||!f->loca)return 2;
  f->colr=table(d,TAG('C','O','L','R'));f->cpal=table(d,TAG('C','P','A','L'));if(!f->cpal)f->colr=0;if(f->colr&&!g16(f->colr+2))return 2; // version 1 paints
  int m=g16(cm+2),best=0;for(int i=0;i<m;i++){u32 o=cm+g32(cm+4+8*i+4);int t=g16(o),q=t==12?2:t==4?1:0;if(q>best){best=q;f->cmap=o;}}
  return best?0:1;
}
FAST
static int gid(u32 c){ // in the current font
  u32 t=CF->cmap;if(G16(t)==12){int lo=0,hi=(int)MIN(g32(t+12),0xffffu)-1;while(lo<=hi){int m=(lo+hi)/2;u32 r=t+16+12*m;if(c<g32(r))hi=m-1;else if(c>g32(r+4))lo=m+1;else return (g32(r+8)+c-g32(r))&0xffff;}return 0;}
  if(c>0xffff)return 0;int sc=G16(t+6)/2,lo=0,hi=sc-1;if(sc<1)return 0;
  while(lo<hi){int m=(lo+hi)/2;if(G16(t+14+2*m)<c)lo=m+1;else hi=m;}
  u32 e=t+14,s=e+2*sc+2,dl=s+2*sc,ro=dl+2*sc,st=G16(s+2*lo);if(c<st||c>G16(e+2*lo))return 0;
  u32 r=G16(ro+2*lo);if(!r)return (c+G16(dl+2*lo))&0xffff;
  u32 g=G16(ro+2*lo+r+2*(c-st));return g?(g+G16(dl+2*lo))&0xffff:0;
}
static int advance(Font*f,int g){return G16(f->hmtx+4*MIN(g,f->nhm-1));}
// Colour letters (emoji): COLR version 0, a pile of plain outlines, each with a colour of the palette
static int tints(Font*f,int g,u32*at){
  if(!f->colr)return 0;use(f);u32 b=f->colr+g32(f->colr+4);int lo=0,hi=(int)G16(f->colr+2)-1;
  while(lo<=hi){int m=(lo+hi)/2;u32 r=b+6*m;int v=G16(r);if(v==g){*at=f->colr+g32(f->colr+8)+4*G16(r+2);return MIN((int)G16(r+4),128);}if(v<g)lo=m+1;else hi=m-1;}return 0;
}
static int tint(Font*f,u32 at,int*g,u32*c){ // 0: this layer takes the colour of the text
  use(f);*g=G16(at);u32 i=G16(at+2),o=f->cpal;if(i==0xffff)return 0;u32 p=o+g32(o+8)+4*(G16(o+12)+i);*c=i<G16(o+2)?g8(p+3)<<24|g8(p)<<16|g8(p+1)<<8|g8(p+2):0;return 1;
}
#include "type.h"
static Font*font(int i){ // the built-in ones are made the first time a text uses them
  Font*f=fonts+i;if(f->d||i>4)return f;int n=open_face(i);static const int16_t M[3][3]={{2048,1984,-494},{1000,1020,-300},{1000,990,-310}};const int16_t*m=M[i<3?0:i-2];
  *f=(Font){.d=face[i],.n=FACE,.glyf=GLYF,.loca=LOCA,.hmtx=HMTX,.cmap=CMAP,.nhm=n,.ng=n,.longloca=1,.upem=m[0],.asc=m[1],.desc=m[2]};return f;
}
#ifndef __wasm__
// The front end can offer more fonts: by name (n>0), or the best with letter c (colour: only a coloured one). It adds them with tz_font
// and answers with the number that tz_lastfont gives, 0 if there is none, or -1 if there is one but it cannot be used.
static int(*ffinder)(const char*name,int n,u32 c,int colour);static int lastfont;
void PUB(tz_fhook)(int(*f)(const char*,int,u32,int)){ffinder=f;}
int PUB(tz_lastfont)(void){fonts[lastfont].late=1;return lastfont;}
int PUB(tz_has)(const u8*d,u32 len,u32 c){ // 0 no such letter, 1 plain, 2 in colour, -1 not a usable font
  Font f;u32 at;if(font_open(&f,d,len))return -1;int g=gid(c);return !g?0:tints(&f,g,&at)?2:1;}
static int offer(const char*s,int n,u32 c,int colour){return ffinder?ffinder(s,n,c,colour):0;}
#else
#define offer(s,n,c,colour) 0
#endif
#include "shape.c"

// ---------- signed-area accumulation (analytic antialiasing, no supersampling) ----------
static __attribute__((noinline)) void aline(float*A,int stride,int H,float xmax,float x0,float y0,float x1,float y1,u64*mk,int mkw){
  if(y0==y1)return;float dir=1;if(y0>y1){float t=x0;x0=x1;x1=t;t=y0;y0=y1;y1=t;dir=-1;}
  if(y1<=0||y0>=H)return;float dxdy=(x1-x0)/(y1-y0),x=x0;if(y0<0){x-=y0*dxdy;y0=0;}
  int ye=MIN(H,icl(y1));
  for(int y=(int)y0;y<ye;y++){
    float dy=MIN((float)(y+1),y1)-MAX((float)y,y0),xn=x+dxdy*dy,d=dy*dir;
    float xa=MIN(x,xn),xb=MAX(x,xn);x=xn;xa=CLAMP(xa,0,xmax);xb=CLAMP(xb,0,xmax);
    int xi=(int)xa,x1i=icl(xb);float xaf=(float)xi,*r=A+(long)y*stride;
    if(x1i<=xi+1){float m=.5f*(xa+xb)-xaf;r[xi]+=d-d*m;r[xi+1]+=d*m;x1i=xi+1;}
    else{float s=1/(xb-xa),f0=xa-xaf,a0=.5f*s*(1-f0)*(1-f0),f1=xb-(float)x1i+1,am=.5f*s*f1*f1;
      r[xi]+=d*a0;
      if(x1i==xi+2)r[xi+1]+=d*(1-a0-am);
      else{float a1=s*(1.5f-f0);r[xi+1]+=d*(a1-a0);for(int k=xi+2;k<x1i-1;k++)r[k]+=d*s;r[x1i-1]+=d*(1-(a1+(x1i-xi-3)*s)-am);}
      r[x1i]+=d*am;}
    if(mk){u64*m=mk+(long)y*mkw;for(int b=xi>>4;b<=x1i>>4;b++)m[b>>6]|=1ull<<(b&63);}
  }
}
typedef struct{float x0,y0,x1,y1;}Seg;
typedef struct Segs{Seg*s;int n,cap;float x,y;}Segs;
static void seg(Segs*p,float x,float y){
  if(p->n==p->cap){int c=p->cap?p->cap*2:64;Seg*s=alloc(c*sizeof(Seg));if(failed)return;cpy(s,p->s,p->n*sizeof(Seg));p->s=s;p->cap=c;}
  p->s[p->n++]=(Seg){p->x,p->y,x,y};p->x=x;p->y=y;
}
#define NEAR .02f // nearest depth that is still drawn
static float fine=1; // enlargement in force: curves get that many more pieces
static void quad(Segs*p,float cx,float cy,float x,float y){
  float x0=p->x,y0=p->y,dx=x0-2*cx+x,dy=y0-2*cy+y,dd=sq(dx*dx+dy*dy);int n=1+(int)sq(dd*2.5f*fine);n=MIN(n,64);
  float s=1.f/n;for(int i=1;i<n;i++){float t=i*s,u=1-t;seg(p,u*u*x0+2*u*t*cx+t*t*x,u*u*y0+2*u*t*cy+t*t*y);}seg(p,x,y);
}
static void cubic(Segs*p,float a,float b,float c,float d,float x,float y){
  float x0=p->x,y0=p->y,d1=(x0-2*a+c)*(x0-2*a+c)+(y0-2*b+d)*(y0-2*b+d),d2=(a-2*c+x)*(a-2*c+x)+(b-2*d+y)*(b-2*d+y);
  int n=1+(int)sq(sq(MAX(d1,d2))*4*fine);n=MIN(n,128);float s=1.f/n;
  for(int i=1;i<n;i++){float t=i*s,u=1-t,q=u*u*u,r=3*u*u*t,v=3*u*t*t,w=t*t*t;seg(p,q*x0+r*a+v*c+w*x,q*y0+r*b+v*d+w*y);}seg(p,x,y);
}
static int gparts; // composite pieces left for this glyph
static void glyph_segs(Font*f,int g,float s,float ox,float oy,Segs*p,int depth){
  if(g>=f->ng||depth>4||--gparts<0)return;u32 a,b;if(f<fonts+5)grow((int)(f-fonts),g);
  if(f->longloca){a=g32(f->loca+4*g);b=g32(f->loca+4*g+4);}else{a=2*G16(f->loca+2*g);b=2*G16(f->loca+2*g+2);}
  if(a>=b)return;u32 q=f->glyf+a;int nc=(int16_t)G16(q);q+=10;
  if(nc<0){for(int k=0;k<64;k++){int fl=G16(q),cg=G16(q+2);q+=4;float dx,dy,m=1;if(fl&1){dx=(int16_t)G16(q);dy=(int16_t)G16(q+2);q+=4;}else{dx=(int8_t)g8(q);dy=(int8_t)g8(q+1);q+=2;}
      if(!(fl&2))dx=dy=0;
      if(fl&8){m=(int16_t)G16(q)/16384.f;q+=2;}else if(fl&0x40)q+=4;else if(fl&0x80)q+=8;
      glyph_segs(f,cg,s*m,ox+dx*s,oy-dy*s,p,depth+1);if(!(fl&0x20))break;}return;}
  if(!nc)return;u32 ends=q;int np=(int)G16(q+2*nc-2)+1;q+=2*nc;q+=2+G16(q);
  #define GP_ 4096
  if(np>GP_)return;static u8 fl[GP_];static float X[GP_],Y[GP_];
  for(int i=0;i<np;){u8 v=g8(q++);fl[i++]=v;if(v&8){int r=g8(q++);while(r--&&i<np)fl[i++]=v;}}
  int v=0;for(int i=0;i<np;i++){if(fl[i]&2){int k=g8(q++);v+=fl[i]&16?k:-k;}else if(!(fl[i]&16)){v+=(int16_t)G16(q);q+=2;}X[i]=ox+v*s;}
  v=0;for(int i=0;i<np;i++){if(fl[i]&4){int k=g8(q++);v+=fl[i]&32?k:-k;}else if(!(fl[i]&32)){v+=(int16_t)G16(q);q+=2;}Y[i]=oy-v*s;}
  int st=0;for(int c=0;c<nc;c++){int en=G16(ends+2*c),n=en-st+1;if(en>=np)return;if(n<2){st=en+1;continue;}
    float sx,sy;int i0=0;if(fl[st]&1){sx=X[st];sy=Y[st];i0=1;}else if(fl[en]&1){sx=X[en];sy=Y[en];}else{sx=(X[st]+X[en])/2;sy=(Y[st]+Y[en])/2;}
    p->x=sx;p->y=sy;int have=0;float cx=0,cy=0;
    for(int k=i0;k<n;k++){int i=st+k;if(fl[i]&1){if(have)quad(p,cx,cy,X[i],Y[i]);else seg(p,X[i],Y[i]);have=0;}
      else{if(have)quad(p,cx,cy,(cx+X[i])/2,(cy+Y[i])/2);cx=X[i];cy=Y[i];have=1;}}
    if(have)quad(p,cx,cy,sx,sy);else if(p->x!=sx||p->y!=sy)seg(p,sx,sy);st=en+1;}
}
// float deltas -> 8-bit coverage, with a vector prefix sum
INL void accum(const float*a,u8*o,int n){
  typedef float f4 __attribute__((vector_size(16)));typedef i32 i4 __attribute__((vector_size(16)));
  float s=0;for(int i=0;i<n;i+=4){f4 v;cpy(&v,a+i,16);f4 z={0};
    v+=__builtin_shufflevector(z,v,0,4,5,6);v+=__builtin_shufflevector(z,v,0,1,4,5);v+=s;s=v[3];
    i4 b=(i4)v&0x7fffffff;f4 c=(f4)b;f4 one=(f4){1,1,1,1};i4 m=c<one;c=(f4)(((i4)c&m)|((i4)one&~m));
    i4 r=__builtin_convertvector(c*255.f+.5f,i4);o[i]=r[0];o[i+1]=r[1];o[i+2]=r[2];o[i+3]=r[3];}
}
typedef struct{u32 key,k2;int x,y,w,h,st;u8*b;}Glyph;
#define GT 8192
static Glyph gt[GT];static u16 gix[GT];static int gtn; // gix: hash -> 1 + place in gt, which fills up in order, so that few pages of memory are touched
static void gclear(void){gcp=0;gtn=0;gfull=0;zero(gix,sizeof gix);}
static Glyph*glyph(int fi,int g,float size,int sub){
  u32 k=((u32)fi<<18|(u32)g<<2|sub)+1,k2=(u32)(size*16+.5f),h=(k*2654435761u^k2*0x9E3779B1u)>>19;
  for(;gix[h];h=(h+1)&(GT-1)){Glyph*q=gt+gix[h]-1;if(q->key==k&&q->k2==k2)return q;}
  static Glyph none;if(gtn>=GT-1){gfull=1;return &none;}
  Glyph*G=gt+gtn++;gix[h]=gtn;G->key=k;G->k2=k2;G->w=0;G->h=0;
  Font*f=fonts+fi;u32 save=ap;Segs p={0};use(f);gparts=64;glyph_segs(f,g,size/f->upem,sub*.25f,0,&p,0);
  if(p.n&&!failed){float a=1e9,b=1e9,c=-1e9,d=-1e9;for(int i=0;i<p.n;i++){Seg*s=p.s+i;a=MIN(a,MIN(s->x0,s->x1));c=MAX(c,MAX(s->x0,s->x1));b=MIN(b,MIN(s->y0,s->y1));d=MAX(d,MAX(s->y0,s->y1));}
    int x0=ifl(a),y0=ifl(b),w=icl(c)-x0,hh=icl(d)-y0,st=((w+15)&~15);
    if(w<4096&&hh<4096){float*A=alloc((st+16)*hh*4);
      if(!failed){zero(A,(st+16)*hh*4);for(int i=0;i<p.n;i++)aline(A,st+16,hh,w,p.s[i].x0-x0,p.s[i].y0-y0,p.s[i].x1-x0,p.s[i].y1-y0,0,0);
        u8*b=gcget(((u32)st*hh+63)&~63);if(!b){gfull=1;ap=save;return G;}G->b=b;G->x=x0;G->y=y0;G->w=w;G->h=hh;G->st=st;
        for(int y=0;y<hh;y++)accum(A+y*(st+16),G->b+y*st,st);}}}
  ap=save;return G;
}

// ---------- pixel kernels ----------
static u32 blend1(u32 d,u32 s,u32 m){ // premultiplied source-over with coverage
  u32 o=0,sa=(s>>24)*m+128;sa=(sa+(sa>>8))>>8;
  for(int i=0;i<32;i+=8){u32 a=((s>>i)&255)*m+128;a=(a+(a>>8))>>8;u32 b=((d>>i)&255)*(255-sa)+128;b=(b+(b>>8))>>8;o|=(a+b)<<i;}return o;
}
#define vcpy __builtin_memcpy
NOI u32 scale8(u32 c,u32 m){u32 o=0;for(int i=0;i<32;i+=8){u32 a=((c>>i)&255)*m+128;o|=((a+(a>>8))>>8)<<i;}return o;}
INL u32 premul(u32 c){u32 a=c>>24;return a==255?c:(scale8(c,a)&0xffffff)|a<<24;}

SMALL
// ---------- document ----------
enum{T_BOX,T_ROW,T_GRID,T_TEXT,T_PATH,T_IMG};
typedef struct{const u8*d;u32 n;int w,h,kind,alpha,gen;}Img;
static Img imgs[64];static char iname[64][32];static int nimg,igen;static u32 iseen[64],design; // iseen: the last design that used it; ~0: it stays
typedef struct{float v;u8 k;}Track; // k: 0 pixels, 1 share of the free space, 2 to content
enum{A_START,A_CENTER,A_END,A_STRETCH,A_BETWEEN,A_LEFT,A_RIGHT};
#define AUTO -1.f
#define FILL -2.f
typedef struct{float dash[8],tap[8];u8 nd,nt,cap,join,side,tip,tail;struct Segs*cut;}Pen; // how a stroke is drawn, when it is not the plain one; 0 = not said. cut: the outline it must stay inside or outside of
enum{CAP_ROUND=1,CAP_BUTT,CAP_SQUARE};enum{JOIN_ROUND=1,JOIN_MITER,JOIN_BEVEL};enum{SIDE_IN=1,SIDE_CENTER,SIDE_OUT};enum{TIP_ARROW=1,TIP_OPEN,TIP_DOT,TIP_BAR};
typedef struct Node{
  struct Node*first,*last,*next,*par;const char*s;GL*gl;Sty*sty;int ns;float tk;u32*lack;
  float dw,dh,pw,ph,gw,gh,pad[4],gap,gx,r,rr[4],smooth,bl,sat,tmin,op,sw,shx,shy,shb,fs,lh,ls,vb,vbh,ax,ay,x,y,w,h,posx,posy,zoom,inner,rot,skx,sky,scx,scy,orx,ory,*mat,sb[4],a0,a1,lo[2],hi[2];
  Paint fill,str,bg;u32 shc;struct Shade*sh;GL*el;Pen*pen;int line,sl,ng,maxl,nl,lines;float efs;
  struct{float mw,fw,w,h;}memo[4];u8 mn,type,align,just,ta,font,abs,axm,aym,bal,miss,rtl,wf,self,wrap,corner,ntc,ntr,im,fitm,clip,sides,out,xf,deco,cutd,lim;int tf;u8 cs,rs;u16 cc,cr;int gc,gr;Track*tc,*tr;
}Node;
typedef struct Shade{struct Shade*next;float y,b;u32 c;int in;}Shade; // the last one written comes first: that is the order to draw them in
static Node*root,*nodes[20000];static int nn;
typedef struct{const char*p;int n,ind,no;}Ln;
static Ln*L;static int nl;
typedef struct{const char*k;int kn;const char*v;int vn;u8 out,warn,used,quoted;}Var; // out: given from outside; quoted: the let that it replaces is a "string"
static Var vars[256+64];static int nv,nout; // the ones from outside go first, and stay from one design to the next
typedef struct{const char*a[9];int n[9],c;}Env;
static struct{const char*k;int kn,li;}defs[64];static int nd,steps; // components, and how many lines were carried out

static int eq(const char*a,int n,const char*b){int i=0;for(;i<n&&b[i];i++)if(a[i]!=b[i])return 0;return i==n&&!b[i];}
static float num(const char**pp,const char*e){const char*p=*pp;float s=1,v=0;if(p<e&&*p=='-'){s=-1;p++;}while(p<e&&*p>='0'&&*p<='9')v=v*10+(*p++-'0');
  if(p<e&&*p=='.'){p++;float f=.1f;while(p<e&&*p>='0'&&*p<='9'){v+=(*p++-'0')*f;f*=.1f;}}
  if(p<e&&(*p=='e'||*p=='E')&&p+1<e&&(p[1]=='-'||(p[1]>='0'&&p[1]<='9'))){p++;int m=0,ng=0;if(*p=='-'){ng=1;p++;}while(p<e&&*p>='0'&&*p<='9')m=m*10+(*p++-'0');m=MIN(m,30);while(m--)v=ng?v/10:v*10;}
  *pp=p;v*=s;return CLAMP(v,-1e6f,1e6f);}
static int hexd(char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;}
#include "names.h"
static int cname(const char*p,const char*e,u32*o){ // length of the colour name at p, or 0
  static u16 at[27],no[27];if(!at[26]){const char*l=cn_;int c=0,i=0;for(;*l;i++){while(c<=*l-'a'){at[c]=l-cn_;no[c++]=i;}while(*l++);}while(c<27){at[c]=l-cn_;no[c++]=i;}} // where each first letter starts
  int n=0;while(p+n<e&&p[n]>='a'&&p[n]<='z')n++;if(n<3)return 0;int c=*p-'a';const char*l=cn_+at[c],*z=cn_+at[c+1];for(int i=no[c];l<z;i++){int k=0;while(l[k])k++;if(k==n&&eq(p,n,l)){*o=cv_[i];return n;}l+=k+1;}return 0;}
static int color(const char**pp,const char*e,u32*o){
  const char*p=*pp;int w=cname(p,e,o);if(w){*pp=p+w;return 1;}
  if(p>=e||*p!='#')return 0;p++;int h[8],n=0;while(p<e&&n<8&&hexd(*p)>=0)h[n++]=hexd(*p++);
  int r,g,b,a=255;if(n==3||n==4){r=h[0]*17;g=h[1]*17;b=h[2]*17;if(n==4)a=h[3]*17;}else if(n==6||n==8){r=h[0]*16+h[1];g=h[2]*16+h[3];b=h[4]*16+h[5];if(n==8)a=h[6]*16+h[7];}else return 0;
  *o=(u32)a<<24|b<<16|g<<8|r;*pp=p;return 1;
}
static int findimg(const char*p,int n);
static int paint(const char*p,const char*e,Paint*o){
  zero(o,sizeof*o);if(eq(p,e-p,"none"))return 1;if(p<e&&*p=='@'){int i=findimg(p+1,e-p-1);if(i<0)return 0;o->kind=4;o->n=1;o->c[0]=i;return 1;}o->ang=180;if(!color(&p,e,&o->c[0]))return 0;o->n=1;
  while(p<e&&*p=='>'){p++;if(o->n>=4||!color(&p,e,&o->c[o->n]))return 0;o->n++;}
  o->kind=o->n>1?2:1;if(p<e&&*p=='@'){p++;if(p<e&&*p=='r'){if(o->n>1)o->kind=3;p++;}else o->ang=num(&p,e);}return p==e;
}
static Node*mk(int type,Node*par,int line){
  if(nn>=20000){fatal(line,"too many nodes");return root;}Node*n=alloc(sizeof(Node));if(failed)return root;zero(n,sizeof*n);nodes[nn++]=n;
  n->type=type;n->line=line;n->gw=n->gh=n->sat=n->zoom=1;n->posx=n->posy=n->orx=n->ory=.5f;n->scx=n->scy=1;if(type==T_GRID)n->just=A_STRETCH;n->dw=n->dh=AUTO;n->op=1;n->align=A_STRETCH;n->lh=1.25f;n->fs=16;n->vb=24;n->a1=360;n->par=par;n->hi[0]=n->hi[1]=1e6f;
  if(type==T_TEXT){n->fill.kind=1;n->fill.n=1;n->fill.c[0]=0xff111111;}
  if(par){if(par->last)par->last->next=n;else par->first=n;par->last=n;}return n;
}
static int dim(const char**pp,const char*e,float*v,float*pc){ // pc: >0 fraction of the parent, <0 minus the weight of a fill
  const char*p=*pp;*pc=0;if(p<e&&*p=='_'){*v=AUTO;p++;}else if(p<e&&*p=='*'){*v=FILL;*pc=-1;p++;}
  else if(p<e&&((*p>='0'&&*p<='9')||*p=='.')){*v=num(&p,e);if(p<e&&*p=='%'){*pc=*v/100;*v=AUTO;p++;}else if(p<e&&*p=='*'){*pc=-MAX(*v,1e-3f);*v=FILL;p++;}}else return 0;*pp=p;return 1;}
static int tracklist(const char*p,const char*e,Track**o,u8*n,float*mn){ // 3 | 200,*,2*,_ | 220+
  Track t[64];int k=0;float v,pc;const char*q=p;float m=num(&q,e);if(q>p&&q+1==e&&*q=='+'&&mn){*mn=MAX(m,1);return 1;}if(q>p&&q==e){k=CLAMP((int)m,1,64);for(int i=0;i<k;i++)t[i]=(Track){1,1};}
  else while(p<e&&k<64){if(!dim(&p,e,&v,&pc)||pc>0)return 0;t[k++]=pc<0?(Track){-pc,1}:v==AUTO?(Track){0,2}:(Track){v,0};if(p<e&&*p==','){p++;continue;}break;}
  if(!k||(p!=e&&q!=e))return 0;*o=alloc(sizeof t[0]*k);if(failed)return 1;cpy(*o,t,sizeof t[0]*k);*n=k;return 1;}
static int word(const char*p,int n,const char*l){ // position in a list of words, each ended by a zero
  for(int i=0;*l;i++){int k=0;while(l[k])k++;if(eq(p,n,l))return i;l+=k+1;}return -1;}
// ---------- hints: what a wrong word was probably meant to be ----------
static const char keys_[]="pad\0gap\0r\0cols\0rows\0span\0cell\0self\0corner\0fit\0pos\0vb\0align\0justify\0fill\0stroke\0shadow\0at\0font\0rot\0scale\0skew\0matrix\0origin\0w\0sides\0bg\0from\0to\0lines\0dash\0cap\0join\0side\0taper\0tip\0tail\0smooth\0blur\0sat\0op\0lh\0ls\0zoom\0inner\0minw\0maxw\0minh\0maxh\0";
static const char forms_[]="pad=8, pad=y,x or pad=t,r,b,l\0gap=8 or gap=y,x\0r=12 or r=tl,tr,br,bl\0cols=3, cols=200,*,_ or cols=220+\0rows=40,*\0span=2x1\0cell=col,row\0self=start, center, end or stretch\0round, squircle, ios, bevel, scoop or notch\0cover, contain, fill, none, down or a number of lines\0pos=.5,0\0vb=24 or vb=w,h\0align=start, center, end or stretch\0justify=start, center, end or between\0fill=#hex\0stroke=1,#hex\0shadow=y,blur,#hex or shadow=inset,y,blur,#hex\0at=x,y, at=r20,b20 or at=c,c\0font=NAME\0rot=15\0scale=1.2 or scale=x,y\0skew=10,0\0matrix= with 6 or 16 numbers\0origin=.5,.5\0w=400, 600 or 800\0sides=8\0bg=#ffe14a\0from=0 or from=25%\0to=270 or to=75%\0lines=2\0dash=12,8 or dash=dots\0cap=round, butt or square\0join=round, miter or bevel\0side=in, center or out\0taper=1,0 or taper=0,1,0\0tip=arrow, open, dot or bar\0tail=arrow, open, dot or bar\0smooth=.6\0blur=20\0sat=1.6\0op=.5\0lh=1.2\0ls=-1\0zoom=1.3\0inner=.45\0minw=200\0maxw=600\0minh=80\0maxh=300\0"; // how each key is written, in the same order
static const char kal_[]="color\0a bare colour, like #ff5a1f\0"
  "colour\0a bare colour, like #ff5a1f\0"
  "background\0a bare colour, like #ff5a1f\0"
  "bg\0a bare colour, like #ff5a1f\0"
  "backgroundcolor\0a bare colour, like #ff5a1f\0"
  "fg\0a bare colour, like #ff5a1f\0"
  "width\0a bare size, like 200x90 or *x_\0"
  "height\0a bare size, like 200x90 or *x_\0"
  "minwidth\0minw=200\0"
  "maxwidth\0maxw=600\0"
  "minheight\0minh=80\0"
  "maxheight\0maxh=300\0"
  "min\0minw=200\0"
  "max\0maxw=600\0"
  "size\0a bare number, like 32\0"
  "fontsize\0a bare number, like 32\0"
  "padding\0pad=8\0"
  "margin\0gap= or pad= on the parent\0"
  "radius\0r=12\0"
  "borderradius\0r=12\0"
  "rounded\0r=12\0"
  "border\0stroke=1,#ccc\0"
  "borderwidth\0stroke=1,#ccc\0"
  "outline\0stroke=1,#ccc\0"
  "strokewidth\0stroke=2,#fff\0"
  "textstroke\0stroke=2,#fff\0"
  "webkittextstroke\0stroke=2,#fff\0"
  "strokedasharray\0dash=12,8\0"
  "dasharray\0dash=12,8\0"
  "dashes\0dash=12,8\0"
  "borderstyle\0dash=12,8\0"
  "strokestyle\0dash=12,8\0"
  "strokelinecap\0cap=round\0"
  "linecap\0cap=round\0"
  "strokelinejoin\0join=miter\0"
  "linejoin\0join=miter\0"
  "strokealign\0side=out\0"
  "strokealignment\0side=out\0"
  "markerend\0tip=arrow\0"
  "markerstart\0tail=arrow\0"
  "arrow\0tip=arrow\0"
  "arrowhead\0tip=arrow\0"
  "opacity\0op=.5\0"
  "alpha\0op=.5\0"
  "weight\0w=800\0"
  "fontweight\0w=800\0"
  "letterspacing\0ls=-1\0"
  "tracking\0ls=-1\0"
  "lineheight\0lh=1.2\0"
  "leading\0lh=1.2\0"
  "fontfamily\0font=NAME\0"
  "family\0font=NAME\0"
  "justifycontent\0justify=between\0"
  "alignitems\0align=center\0"
  "alignself\0self=end\0"
  "textalign\0center\0"
  "rotate\0rot=15\0"
  "rotation\0rot=15\0"
  "columns\0cols=200,*\0"
  "gridtemplatecolumns\0cols=200,*\0"
  "boxshadow\0shadow=4,12,#0004\0"
  "left\0at=x,y\0"
  "top\0at=x,y\0"
  "position\0at=x,y\0"
  "objectfit\0fit=cover\0"
  "objectposition\0pos=.5,0\0"
  "colspan\0span=2x1\0"
  "maxlines\0lines=2\0"
  "lineclamp\0lines=2\0"
  "textdecoration\0a bare word, underline or strike\0"
  "sweep\0to=270\0"
  "viewbox\0vb=24\0"
  "backdropfilter\0blur=20\0"; // names from CSS and other languages -> how it is said here
static const char wal_[]="bold\0w=800\0"
  "semibold\0w=600\0"
  "regular\0w=400\0"
  "middle\0center\0"
  "spacebetween\0justify=between\0"
  "rounded\0r=12\0"
  "truncate\0lines=1\0"
  "ellipsis\0lines=1\0"
  "underlined\0underline\0"
  "dashed\0dash=12,8\0"
  "dotted\0dash=dots\0"
  "arrow\0tip=arrow\0"
  "strikethrough\0strike\0"
  "linethrough\0strike\0"
  "absolute\0at=x,y\0"
  "monospace\0mono\0"
  "hidden\0clip\0"
  "hug\0_x_\0"
  "auto\0_x_\0"
  "balance\0bal\0"
  "transparant\0transparent\0";
static const char eal_[]="rect\0col\0"
  "rectangle\0col\0"
  "div\0col\0"
  "container\0col\0"
  "section\0col\0"
  "frame\0col\0"
  "card\0col\0"
  "panel\0col\0"
  "view\0col\0"
  "vstack\0col\0"
  "stack\0col\0"
  "column\0col\0"
  "hstack\0row\0"
  "flex\0row\0"
  "button\0row\0"
  "image\0img\0"
  "picture\0img\0"
  "photo\0img\0"
  "label\0text\0"
  "title\0text\0"
  "heading\0text\0"
  "paragraph\0text\0"
  "span\0text\0"
  "line\0path\0"
  "arrow\0path\0"
  "icon\0path\0"
  "svg\0path\0"
  "oval\0circle\0"
  "ellipse\0circle\0"
  "polygon\0poly\0"
  "foreach\0each\0"
  "repeat\0each\0"
  "const\0let\0"
  "ring\0arc\0"
  "donut\0arc\0"
  "pie\0arc\0"
  "gauge\0arc\0"
  "component\0def\0"
  "macro\0def\0"
  "define\0def\0";
#define WORDS "left\0center\0right\0start\0end\0bal\0wrap\0clip\0mono\0serif\0none\0underline\0strike\0"
static const char*nth(const char*l,int i){while(i--)l+=slen(l)+1;return l;}
static int dist(const char*a,int n,const char*b,int m){ // letters to change, add, drop or swap
  u8 d[3][28];for(int j=0;j<=m;j++)d[0][j]=j;for(int i=1;i<=n;i++){u8*o=d[i%3],*p=d[(i-1)%3],*q=d[(i+1)%3];o[0]=i;for(int j=1;j<=m;j++){int v=MIN(MIN(p[j],o[j-1])+1,p[j-1]+(a[i-1]!=b[j-1]));if(i>1&&j>1&&a[i-1]==b[j-2]&&a[i-2]==b[j-1])v=MIN(v,q[j-2]+1);o[j]=v;}}return d[n%3][m];}
typedef struct{char w[24];int n,best;const char*s;int sn;}Hint;
static Hint hint(const char*p,int n){Hint h={.best=99};for(int i=0;i<n;i++){char c=p[i];if(c=='-'||c=='_')continue;if(h.n>=24){h.n=0;break;}h.w[h.n++]=c>='A'&&c<='Z'?c+32:c;}return h;}
static void try_(Hint*h,const char*w,int m,const char*to,int tn){
  int k=MIN(h->n,m),ok=k<3?0:k<5?1:2;if(!h->n||m>24||h->n>m+ok||m>h->n+ok)return;int v=dist(h->w,h->n,w,m);if(v<=ok&&v<h->best){h->best=v;h->s=to;h->sn=tn;}}
static void among(Hint*h,const char*l,int pairs){while(*l){int k=slen(l);const char*to=pairs?l+k+1:l;int tn=pairs?slen(to):k;try_(h,l,k,to,tn);l=to+tn+1;}}
static void wrong(int line,const char*a,const char*s,int n,const Hint*h,const char*all){ // with a guess, or else with all there is
  if(h->s)err_(line,a,s,n,", did you mean ",h->s,MIN(h->sn,60),"?");else errf(line,a,s,n,all);}
static int enumv(const char*v,int n){static const signed char m[]={-1,A_START,A_START,A_CENTER,A_END,A_END,A_STRETCH,A_BETWEEN};return m[word(v,n,"start\0left\0center\0end\0right\0stretch\0between\0")+1];}
static int nums(const char*p,const char*e,float*o,int mx){int n=0;while(p<e&&n<mx){const char*q=p;o[n++]=num(&p,e);if(p==q)return -1;if(p<e&&*p==',')p++;else break;}return p==e?n:-1;}
static int wfont(int w){return w<500?0:w<700?1:2;}

static void styled(Node*n,Sty*s,const char*t,int tn);
static int fillwith(Node*n,const char*t,const char*e){ // colours and pictures are separate layers
  Paint p;if(!paint(t,e,&p))return 0;if(p.kind==4)n->im=p.c[0]+1;else n->fill=p;return 1;}
static void badval(int ln,int key,const char*t,int tn){errf(ln,"bad value",t,tn,nth(forms_,key));}
static void badkey(int ln,const char*t,int kn,const char*all){Hint h=hint(t,kn);among(&h,kal_,1);among(&h,keys_,0);wrong(ln,"unknown key",t,kn,&h,all);}
static int hilite(int ln,const char*t,int kn){ // what other languages call bg=, inside a text
  if(!eq(t,kn,"background")&&!eq(t,kn,"background-color")&&!eq(t,kn,"backgroundColor")&&!eq(t,kn,"highlight"))return 0;Hint h={.s="bg=#ffe14a",.sn=10};wrong(ln,"unknown key",t,kn,&h,0);return 1;}
static int angle(const char*p,const char*e,float*o){const char*q=p;float v=num(&p,e);if(p==q)return 0;if(p<e&&*p=='%'){v*=3.6f;p++;}*o=v;return p==e;}
static void unknown(int ln,const char*t,int tn,const char*all){
  if(*t=='$'){Hint h=hint(t+1,tn-1);for(int i=0;i<nv;i++)try_(&h,vars[i].k,vars[i].kn,vars[i].k-1,vars[i].kn+1);if(h.s){static char b[32];*b='$';cpy(b+1,h.s+1,h.sn-1);h.s=b;}wrong(ln,"no such name",t,tn,&h,"define it first: let NAME value");return;}
  if(word(t,tn,WORDS)>=0){errf(ln,"only for text:",t,tn,"for the children of a row or col use align= and justify=");return;}
  Hint h=hint(t,tn);among(&h,wal_,1);among(&h,WORDS,0);if(h.best)among(&h,cn_,0);int k=word(t,tn,keys_);if(k>=0){h.s=nth(forms_,k);h.sn=slen(h.s);}wrong(ln,"unknown word",t,tn,&h,all);}
static int fontby(int ln,const char*q,int n){ // 0 is the plain one, -1 none
  if(eq(q,n,"sans"))return 0;if(eq(q,n,"mono"))return 3;if(eq(q,n,"serif"))return 4;int i=5;while(i<nfonts&&!eq(q,n,fname[i]))i++;if(i<nfonts)return i;
  int r=offer(q,n,0,0);if(r>0)return r;errf(ln,r?"font cannot be used":"font not loaded",q,n,r?"only TrueType outlines work":"add it with -f file.ttf, -f folder/ or -f system");return -1;}
static void attr(Node*n,const char*t,int tn){
  const char*e=t+tn;int ln=n->line;float v[4];
  if(*t=='@'){if(!fillwith(n,t,e))err(ln,"image not loaded (use -i NAME=file or -i folder/)",t,tn);return;}
  u32 cu;int cl=cname(t,e,&cu);if(*t=='#'||(cl&&(cl==tn||t[cl]=='>'||t[cl]=='@'))||eq(t,tn,"none")){if(!fillwith(n,t,e))err(ln,"bad colour",t,tn);return;}
  if((*t>='0'&&*t<='9')||*t=='*'||*t=='_'||*t=='.'){const char*p=t;float a,pa;if(dim(&p,e,&a,&pa)){if(p<e&&*p=='x'){float b,pb;p++;if(dim(&p,e,&b,&pb)&&p==e){n->dw=a;n->dh=b;if(pa<0)n->gw=-pa;else n->pw=pa;if(pb<0)n->gh=-pb;else n->ph=pb;return;}}
      else if(p==e){if(n->type==T_GRID&&a>0){tracklist(t,e,&n->tc,&n->ntc,0);return;}if(n->type==T_TEXT)n->fs=n->efs=CLAMP(a,1,1200);else n->dw=n->dh=a;return;}}errf(ln,"bad size",t,tn,"like 200x90, *x_ or 50%x40");return;}
  const char*q=t;while(q<e&&*q!='=')q++;
  if(q==e){if(n->type==T_TEXT&&(eq(t,tn,"left")||eq(t,tn,"right"))){n->ta=*t=='l'?A_LEFT:A_RIGHT;return;}int a=enumv(t,tn);if(a>=0&&n->type==T_TEXT){n->ta=a;return;}if(a==A_CENTER){n->align=n->just=A_CENTER;return;}switch(word(t,tn,"bal\0wrap\0clip\0mono\0serif\0underline\0strike\0")){case 0:n->bal=1;return;case 1:n->wrap=1;return;case 2:n->clip=1;return;case 3:n->font=3;return;case 4:n->font=4;return;case 5:case 6:if(n->type!=T_TEXT)errf(ln,"only for text:",t,tn,"write it in a text");n->deco|=*t=='u'?1:2;return;}
    unknown(ln,t,tn,"a size, a colour, key=value, or left center right start end bal wrap clip mono serif");return;}
  int kn=q-t;q++;int vn=e-q;
  enum{K_PAD,K_GAP,K_R,K_COLS,K_ROWS,K_SPAN,K_CELL,K_SELF,K_CORNER,K_FIT,K_POS,K_VB,K_ALIGN,K_JUSTIFY,K_FILL,K_STROKE,K_SHADOW,K_AT,K_FONT,K_ROT,K_SCALE,K_SKEW,K_MATRIX,K_ORIGIN,K_W,K_SIDES,K_BG,K_FROM,K_TO,K_LINES,K_DASH,K_CAP,K_JOIN,K_SIDE,K_TAPER,K_TIP,K_TAIL,K_NUM};
  // from K_NUM on: plain numbers, stored as they are between two limits
  static const struct{u16 at;float lo,hi;}F[]={{offsetof(Node,smooth),0,1},{offsetof(Node,bl),0,250},{offsetof(Node,sat),0,8},{offsetof(Node,op),0,1},{offsetof(Node,lh),.5f,4},{offsetof(Node,ls),-__builtin_inff(),__builtin_inff()},{offsetof(Node,zoom),.01f,100},{offsetof(Node,inner),.02f,1},{offsetof(Node,lo),0,1e6f},{offsetof(Node,hi),0,1e6f},{offsetof(Node,lo)+4,0,1e6f},{offsetof(Node,hi)+4,0,1e6f}};
  int key=word(t,kn,keys_);if(key==K_BG&&n->type!=T_TEXT)key=-1;if(key<0&&n->type==T_TEXT&&hilite(ln,t,kn))return;
  #define K(s) (key==s)
  #define BAD {badval(ln,key,t,tn);return;}
  if(K(K_PAD)){int c=nums(q,e,v,4);if(c==1)v[1]=v[2]=v[3]=v[0];else if(c==2){v[2]=v[0];v[3]=v[1];}else if(c!=4)BAD cpy(n->pad,v,16);}
  else if(K(K_GAP)){int c=nums(q,e,v,2);if(c<1)BAD n->gap=v[0];n->gx=c>1?v[1]:v[0];}
  else if(K(K_R)){int c=nums(q,e,v,4);if(c!=1&&c!=4)BAD for(int i=0;i<4;i++){float z=v[c>1?i:0];n->rr[i]=MAX(z,0);}n->r=n->rr[0];}
  else if(K(K_COLS)||K(K_ROWS)){if(K(K_COLS)?!tracklist(q,e,&n->tc,&n->ntc,&n->tmin):!tracklist(q,e,&n->tr,&n->ntr,0))BAD}
  else if(K(K_SPAN)){const char*p=q;float a=num(&p,e),b=1;if(p<e&&*p=='x'){p++;b=num(&p,e);}if(p!=e)BAD n->cs=CLAMP((int)a,1,64);n->rs=CLAMP((int)b,1,64);}
  else if(K(K_CELL)){if(nums(q,e,v,2)!=2)BAD n->cc=CLAMP((int)v[0],1,64);n->cr=CLAMP((int)v[1],1,1000);}
  else if(K(K_SELF)){int a=enumv(q,vn);if(a<0||a>A_STRETCH)BAD n->self=a+1;}
  else if(K(K_CORNER)){int i=word(q,vn,"round\0squircle\0bevel\0scoop\0notch\0ios\0");if(i<0)BAD if(i==5){n->corner=0;n->smooth=.6f;}else n->corner=i;}
  else if(K(K_FIT)&&vn&&!(*q>='0'&&*q<='9')){int i=word(q,vn,"cover\0contain\0fill\0none\0down\0");if(i<0)BAD n->fitm=i;}
  else if(K(K_POS)){if(nums(q,e,v,2)!=2)BAD n->posx=v[0];n->posy=v[1];}
  else if(K(K_VB)){int c=nums(q,e,v,2);if(c<1)BAD n->vb=MAX(v[0],1e-3f);n->vbh=c>1?MAX(v[1],1e-3f):0;}
  else if(K(K_ALIGN)||K(K_JUSTIFY)){int a=enumv(q,vn);if(a<0)BAD if(K(K_ALIGN))n->align=a;else n->just=a;}
  else if(K(K_FILL)){if(!fillwith(n,q,e))BAD}
  else if(K(K_STROKE)){const char*p=q;n->sw=num(&p,e);if(p==e||*p!=','||!paint(p+1,e,&n->str))BAD}
  else if(K(K_SHADOW)){const char*p=q;Shade d={n->sh};if(vn>6&&eq(q,6,"inset,")){d.in=1;p+=6;}d.y=num(&p,e);if(p==e||*p++!=',')BAD d.b=num(&p,e);d.b=CLAMP(d.b,0,400);if(p==e||*p++!=','||!color(&p,e,&d.c)||p!=e)BAD Shade*h=alloc(sizeof d);if(failed)return;*h=d;n->sh=h;}
  else if(K(K_BG)){if(!paint(q,e,&n->bg))BAD}
  else if(K(K_FROM)||K(K_TO)){if(!angle(q,e,K(K_FROM)?&n->a0:&n->a1))BAD}
  else if(K(K_LINES)){if(n->type!=T_TEXT){errf(ln,"only for text:",t,tn,"write it in a text");return;}if(nums(q,e,v,1)!=1)BAD n->lines=CLAMP((int)v[0],1,512);}
  else if(key>=K_DASH&&key<=K_TAIL){Pen*P=n->pen;if(!P){P=n->pen=alloc(sizeof(Pen));if(failed)return;zero(P,sizeof*P);}
    if(K(K_DASH)&&eq(q,vn,"dots")){P->nd=2;P->dash[0]=0;P->dash[1]=-1;} // -1: twice the width
    else if(K(K_DASH)||K(K_TAPER)){float d[8],sum=0;int c=nums(q,e,d,8);if(c<1+K(K_TAPER))BAD for(int i=0;i<c;i++){if(d[i]<0)BAD sum+=d[i];}if(K(K_DASH)){if(sum<=0)BAD cpy(P->dash,d,32);P->nd=c;}else{for(int i=0;i<c;i++)P->tap[i]=MIN(d[i],20);P->nt=c;}}
    else{int i=word(q,vn,K(K_CAP)?"round\0butt\0square\0":K(K_JOIN)?"round\0miter\0bevel\0":K(K_SIDE)?"in\0center\0out\0inside\0middle\0outside\0":"arrow\0open\0dot\0bar\0none\0");if(i<0)BAD
      if(K(K_CAP))P->cap=i+1;else if(K(K_JOIN))P->join=i+1;else if(K(K_SIDE))P->side=i%3+1;else{if(!n->out||(n->sides&&n->sides!=1)){errf(ln,"only for lines:",t,tn,"write it in a path or an arc");return;}i=i==4?0:i+1;if(K(K_TIP))P->tip=i;else P->tail=i;}}}
  else if(K(K_AT)){const char*p=q;n->abs=1;for(int i=0;i<2;i++){u8 m=0;float a=0;if(p<e&&*p=='c'){m=2;p++;}else if(p<e&&(*p=='r'||*p=='b')){m=1;p++;}if(p<e&&*p!=',')a=num(&p,e);if(i){n->ay=a;n->aym=m;}else{n->ax=a;n->axm=m;if(p==e||*p++!=',')BAD}}if(p!=e)BAD}
  else if(K(K_FONT)){int i=fontby(ln,q,vn);if(i>0)n->font=i;}
  else if(K(K_ROT)){if(nums(q,e,v,1)!=1)BAD n->rot=v[0];n->xf=1;}
  else if(K(K_SCALE)||K(K_SKEW)||K(K_ORIGIN)){int c=nums(q,e,v,2);if(c<1||(c<2&&K(K_ORIGIN)))BAD if(c<2)v[1]=K(K_SCALE)?v[0]:0;float*o=K(K_SCALE)?&n->scx:K(K_SKEW)?&n->skx:&n->orx;o[0]=v[0];o[1]=v[1];if(!K(K_ORIGIN))n->xf=1;}
  else if(K(K_MATRIX)){float a[17];int c=nums(q,e,a,17);if(c!=6&&c!=16)BAD float*m=n->mat=alloc(36);if(failed)return;n->xf=1;static const u8 I[2][9]={{0,2,4,1,3,5,6,6,7},{0,4,12,1,5,13,3,7,15}};a[c]=1;if(c==6){a[6]=0;a[7]=1;}for(int i=0;i<9;i++)m[i]=a[I[c==16][i]];}
  else if(key>=0){if(nums(q,e,v,1)!=1)BAD if(key>=K_NUM+8)n->lim=1;if(key>=K_NUM)*(float*)((char*)n+F[key-K_NUM].at)=CLAMP(v[0],F[key-K_NUM].lo,F[key-K_NUM].hi);
    else if(K(K_W)){n->wf=wfont(v[0]);if(n->font<3)n->font=n->wf;}else if(K(K_FIT))n->maxl=MAX(1,(int)v[0]);else n->sides=CLAMP((int)v[0],3,64);}
  else badkey(ln,t,kn,"pad gap r cols rows span cell self corner fit pos vb align justify fill stroke shadow at font rot scale skew matrix origin w sides bg from to lines dash cap join side taper tip tail smooth blur sat op lh ls zoom inner minw maxw minh maxh");
}
// Part of a text with its own look: "plain {bold|w=800 #e4002b} plain". They nest; \{ is a plain brace, and so is one without a |
#define INSIDE "inside {} use a size, a colour, w= ls= font= bg= mono serif underline strike; a plain brace is \\{"
static void wholeonly(int ln,const char*t,int tn){errf(ln,"only for a whole element:",t,tn,INSIDE);}
static void styled(Node*n,Sty*s,const char*t,int tn){
  const char*e=t+tn,*p=t,*q=t;int ln=n->line;u32 cu;while(q<e&&*q!='=')q++;
  if((*t>='0'&&*t<='9')||*t=='.'){float v=num(&p,e);if(p!=e)errf(ln,"bad size",t,tn,"like 32");else s->k=CLAMP(v,1,1200)/n->fs;return;}
  if(*t=='#'||*t=='@'||eq(t,tn,"none")||cname(t,e,&cu)){if(paint(t,e,&s->fill)){s->own=1;return;}if(*t=='@'||*t=='#'){err(ln,*t=='@'?"image not loaded (use -i NAME=file or -i folder/)":"bad colour",t,tn);return;}}
  if(q==e){if(eq(t,tn,"mono"))s->font=3;else if(eq(t,tn,"serif"))s->font=4;else if(eq(t,tn,"underline")||eq(t,tn,"strike")){s->deco|=*t=='u'?1:2;s->di=-1;}else if(word(t,tn,WORDS)>=0)wholeonly(ln,t,tn);else unknown(ln,t,tn,INSIDE);return;}
  float v;int k=word(t,q-t,"w\0ls\0font\0bg\0");q++;
  if(k==2){int i=fontby(ln,q,e-q);if(i>=0)s->font=i?i:s->wf;return;}
  if(k==3){if(!paint(q,e,&s->bg))badval(ln,word(t,2,keys_),t,tn);s->bi=s->bg.kind?-1:0;return;}
  if(k<0){if(hilite(ln,t,q-1-t))return;if(word(t,q-1-t,keys_)>=0)wholeonly(ln,t,tn);else badkey(ln,t,q-1-t,INSIDE);return;}
  if(nums(q,e,&v,1)!=1){badval(ln,word(t,q-1-t,keys_),t,tn);return;}
  if(k)s->ls=v;else{s->wf=wfont(v);if(s->font<3)s->font=s->wf;}
}
static int*braces(const char*s,int n){ // for each { that has a | and its }: where the | is; for that |, where the } is; else 0
  int*m=alloc(4*n+4),*up=alloc(4*n+4),cur=0;if(failed)return m;zero(m,4*n+4);
  for(int i=0;i<n;i++){char c=s[i];if(c=='\\'&&i+1<n&&(s[i+1]=='{'||s[i+1]=='}'))i++;else if(c=='{'){up[i]=cur;cur=i+1;}else if(!cur)continue;else if(c=='|')m[cur-1]=i;else if(c=='}'){int o=cur-1,b=m[o];cur=up[o];if(b&&b+1<i)m[b]=i;else m[o]=0;}}
  while(cur){m[cur-1]=0;cur=up[cur-1];}return m;
}
static int differ(const void*a,const void*b,int n){for(int i=0;i<n;i++)if(((const u8*)a)[i]!=((const u8*)b)[i])return 1;return 0;}
static int named(const Var*v,const char*s){ // does s start with this name? Capitals count, but not for a name from outside
  for(int i=0;i<v->kn;i++){int a=s[i],b=v->k[i];if(a!=b&&!(v->out&&(a|32)==(b|32)&&(a|32)>='a'&&(a|32)<='z'))return 0;}return 1;}
static int mark(int c){for(int i=0;i<6;i++)if(c==marks_[i])return i+1;return c>=0&&c<32&&c!='\n'?' ':c;}
static int hasbrace(const char*s,int n){for(int i=0;i<n;i++)if(s[i]=='{')return 1;return 0;}
static void shape(Node*n){ // utf-8 -> positioned glyphs, one paragraph at a time
  int sl=n->sl,cap=sl*3+16;n->gl=alloc(cap*sizeof(GL));u32*cp=alloc(sl*4+4);u8*t=alloc(sl*4+8),*st=t+3*sl;if(failed)return;const u8*p=(const u8*)n->s,*e=p+sl;int k=0,c=0,fl=0;
  static Sty S[256];struct{int bar;u8 was;}up[16];int ns=1,cur=0,d=0,*m=hasbrace(n->s,sl)?braces(n->s,sl):0;if(failed)return;zero(S,sizeof*S);S->k=1;S->ls=n->ls;S->font=n->font;S->wf=n->wf;S->bg=n->bg;S->bi=-(n->bg.kind>0);S->deco=n->deco;S->di=-(n->deco>0);nlack=0;*st=0;
  for(;;){u32 u=0;int end=p>=e;
    if(m&&!end){int i=p-(const u8*)n->s;if(d&&i==up[d-1].bar){p=e-sl+m[i]+1;cur=up[--d].was;continue;}
      if(*p=='{'&&m[i]){if(d==16||ns==256){err(n->line,d==16?"styles nested too deep":"too many styles in one text",0,0);break;}
        Sty*s=S+ns;*s=S[cur];if(s->bi<0)s->bi=cur;if(s->di<0)s->di=cur;s->s=n->s+i+1;s->sl=m[i]-i-1;const char*a=n->s+m[i]+1,*b=n->s+m[m[i]];while(a<b){while(a<b&&*a==' ')a++;const char*w=a;while(a<b&&*a!=' ')a++;if(a>w)styled(n,s,w,a-w);}if(failed)return;
        int j=0;while(j<ns&&differ(S+j,s,offsetof(Sty,deco)+1))j++;ns+=j==ns;up[d].bar=m[i];up[d++].was=cur;cur=j;p++;continue;}}
    if(!end){u=*p++;int x=u<0x80?0:u<0xc0?0:u<0xe0?1:u<0xf0?2:3;if(u>=0x80&&!x)u=0xfffd;else if(x){u&=0x3f>>x;while(x--&&p<e&&(*p&0xc0)==0x80)u=u<<6|(*p++&63);if(u>0x10ffff)u=0xfffd;}if(u<7)u=unmark(u);else if(u=='\\'&&p<e){if(*p=='n'){p++;u='\n';}else if(*p=='{'||*p=='}')u=*p++;}}
    if(end||u=='\n'){if(c)k+=para(S,st,cp,c,n->gl+k,cap-k-1,&fl,t,t+sl,t+2*sl);if(end)break;if(k<cap)n->gl[k++]=(GL){.fl=2};c=0;}else{st[c]=cur;cp[c++]=u;}}
  n->miss=fl;n->ng=k;for(int i=0;i<k&&!n->rtl;i++)n->rtl=n->gl[i].fl>>5&1;
  n->ns=ns;n->sty=alloc(ns*sizeof(Sty));if(nlack)n->lack=alloc(4*nlack+4);if(failed)return;cpy(n->sty,S,ns*sizeof(Sty));if(nlack){cpy(n->lack,lack,4*nlack);n->lack[nlack]=0;}
  if(n->lines){n->el=alloc(ns*sizeof(GL));if(failed)return;zero(n->el,ns*sizeof(GL));for(int i=0;i<ns;i++){static const u32 dots=0x2026;u8 w=i,b[3];int no;para(S,&w,&dots,1,n->el+i,1,&no,b,b+1,b+2);n->el[i].st=i;}} // the sign that ends a text cut short, in every style
}
static int block(int li,int mini,Node*par,Env*env,int depth);
static float lim(Node*n,int down,float v){return n->lim?MAX(n->lo[down],MIN(n->hi[down],v)):v;} // minw= maxw= minh= maxh=; the least wins, as in CSS
static const char el_[]="canvas\0row\0grid\0col\0box\0circle\0spacer\0text\0img\0path\0poly\0triangle\0hexagon\0star\0arc\0each\0let\0def\0";
static const char*item(const char*p,const char*e,Env*v){ // reads "A|B" or A|B, and adds its fields
  const char*q;char stop=' ';int*m=0;if(*p=='"'){p++;stop='"';int k=0;while(p+k<e&&p[k]!='"')k++;if(hasbrace(p,k))m=braces(p,k);if(failed)return e;}q=p;
  for(const char*b=p;;){if(m&&p<e&&*p=='{'&&m[p-b]){p=b+m[m[p-b]]+1;continue;} // the bars inside {} belong to the text
    if(p>=e||*p==stop||*p=='|'){if(v->c<9){v->a[v->c]=q;v->n[v->c++]=p-q;}if(p<e&&*p=='|'){p++;q=p;continue;}break;}p++;}
  return p<e?p+1:p;
}
static int stmt(int li,Node*par,Env*env,int depth){
  Ln*ln=L+li;int no=ln->no,ind=ln->ind;if(++steps>400000){fatal(no,"repeated too many times");return nl;}int end=li+1;while(end<nl&&L[end].ind>ind)end++;
  // substitute $1..$9 and $name
  const char*p=ln->p,*e=p+ln->n;int has=0;for(const char*q=p;q<e;q++)has|=*q=='$';
  if(has){char*b=alloc(ln->n+4096);if(failed)return nl;char*o=b,*oe=b+ln->n+4000;int in=0;while(p<e){if(*p=='$'&&p+1<e){const char*v=0;int vn=0,sk=0;
        if(p[1]>='1'&&p[1]<='9'){int i=p[1]-'1';sk=2;if(env&&i<env->c){v=env->a[i];vn=env->n[i];}else v="";}
        else{int best=-1;for(int i=0;i<nv;i++)if(vars[i].kn<e-p&&named(vars+i,p+1)&&(best<0||vars[i].kn>=vars[best].kn))best=i;if(best>=0){v=vars[best].v;vn=vars[best].vn;sk=1+vars[best].kn;vars[best].used=1;
          if(vars[best].out){int w=!in&&vars[best].quoted;if(o+vn+2>oe){err(no,"line too long",0,0);return end;}if(w)*o++='"';for(int i=0;i<vn;i++)*o++=mark(v[i]);if(w)*o++='"';p+=sk;continue;}
          if(in&&vn>1&&*v=='"'){int k=1;while(v[k]!='"'&&k<vn-1)k++;if(k==vn-1&&v[k]=='"'){v++;vn-=2;}}}} // let NAME "words", used inside other quotes
        if(v){if(o+vn>oe){err(no,"line too long",0,0);return end;}cpy(o,v,vn);o+=vn;p+=sk;continue;}}
      if(o>=oe)break;in^=*p=='"';*o++=*p++;}p=b;e=o;ap=((u32)((u8*)o-arena)+63)&~63u;}
  const char*w=p;while(p<e&&*p!=' ')p++;int wn=p-w;
  if(eq(w,wn,"let")){while(p<e&&*p==' ')p++;const char*k=p;while(p<e&&*p!=' ')p++;int kn=p-k;while(p<e&&*p==' ')p++;int i=0;while(i<nv&&(vars[i].kn!=kn||!named(vars+i,k)))i++;if(i==nout+64)err(no,"too many names",0,0);else if(i<nout){vars[i].used=1;int q=0;for(const char*c=p;c<e;c++)q+=*c=='"';vars[i].quoted=q==2&&*p=='"'&&e[-1]=='"';}else if(kn){vars[i]=(Var){k,kn,p,(int)(e-p)};nv=MAX(nv,i+1);}return li+1;}
  if(eq(w,wn,"def"))return end;
  if(eq(w,wn,"each")){if(depth>24){fatal(no,"nested too deep");return nl;}
    while(p<e){while(p<e&&*p==' ')p++;if(p>=e)break;Env v={0};p=item(p,e,&v);if(failed)return nl;block(li+1,ind+1,par,&v,depth+1);if(failed)return nl;}
    return end;}
  int k=word(w,wn,el_);errl=0;
  if(k<0)for(int i=0;i<nd;i++)if(defs[i].kn==wn&&!differ(defs[i].k,w,wn)){ // a component: its lines, with this data
    if(depth>24){fatal(no,"nested too deep");return nl;}if(end>li+1)err(no,"a component cannot have children",w,wn);
    Env v={0};while(p<e){while(p<e&&*p==' ')p++;if(p<e)p=item(p,e,&v);}if(!failed)block(defs[i].li+1,L[defs[i].li].ind+1,par,&v,depth+1);return failed?nl:end;}
  if(k<0){Hint h=hint(w,wn);for(int i=0;i<nd;i++)try_(&h,defs[i].k,defs[i].kn,defs[i].k,defs[i].kn);among(&h,eal_,1);among(&h,el_,0);wrong(no,"unknown element",w,wn,&h,"canvas row col grid text img circle triangle hexagon star poly arc path spacer each let def");
    if(h.s){k=word(h.s,h.sn,el_);if(k<0||k>14)return end;}else{k=3;p=e;}} // go on as if it were the likeliest one, to find what else is wrong
  Node*n;
  if(!k)n=root,n->line=no;else n=mk(k==1?T_ROW:k==2?T_GRID:k==7?T_TEXT:k==8?T_IMG:k>8?T_PATH:T_BOX,par,no);
  if(k==5){for(int i=0;i<4;i++)n->rr[i]=1e5f;n->r=1e5f;n->align=n->just=A_CENTER;}
  n->out=k>8;if(k==6)n->dw=n->dh=FILL;if(k==9)n->dw=n->dh=24;
  if(k>9){n->dw=n->dh=100;n->sides=*w=='t'?3:*w=='s'?5:6;n->inner=*w=='s'?.45f:0;}if(k==14){n->sides=1;n->align=n->just=A_CENTER;}
  while(p<e&&!failed){while(p<e&&*p==' ')p++;if(p>=e)break;
    if(*p=='"'){const char*q=++p;while(p<e&&*p!='"')p++;n->s=q;n->sl=p-q;if(p>=e)err(no,"unclosed quote",0,0);else p++;}
    else{const char*q=p;while(p<e&&*p!=' ')p++;attr(n,q,p-q);}}
  if(failed)return nl;
  if(n->dw>=0)n->dw=lim(n,0,n->dw);if(n->dh>=0)n->dh=lim(n,1,n->dh);
  if(n->pen&&!n->str.kind&&n->sw==0&&errl!=no)err(no,"dash= cap= join= side= taper= tip= tail= need a line: add stroke=2,#hex",0,0);
  n->efs=n->fs;if(n->type==T_TEXT){if(n->s)shape(n);else if(errl!=no)err(no,"text needs a \"string\"",0,0);}
  if(n==root)return li+1;
  if(n->type==T_IMG&&!n->im&&errl!=no)err(no,"img needs a picture: img @NAME",0,0);
  if(end>li+1){if(n->out)n->type=T_BOX;if(n->type>=T_TEXT){err(no,"this element cannot have children",0,0);n->type=T_BOX;}if(depth>24){fatal(no,"nested too deep");return nl;}block(li+1,ind+1,n,env,depth+1);}
  return end;
}
static int block(int li,int mini,Node*par,Env*env,int depth){
  if(li>=nl||L[li].ind<mini)return li;int ind=L[li].ind;
  while(li<nl&&!failed&&L[li].ind>=mini){if(L[li].ind!=ind){err(L[li].no,"inconsistent indentation",0,0);ind=L[li].ind;}li=stmt(li,par,env,depth);}
  return li;
}
static void parse(const char*s,int n){
  int c=1;for(int i=0;i<n;i++)c+=s[i]=='\n';L=alloc(c*sizeof(Ln));if(failed)return;nl=0;nv=nout;for(int i=0;i<nv;i++)vars[i].used=vars[i].quoted=0;nn=0;root=0;root=mk(T_BOX,0,1);if(failed)return;
  root->dw=1200;root->dh=630;root->fill.kind=1;root->fill.n=1;root->fill.c[0]=0xffffffff;
  int no=0;for(int i=0;i<n;){int b=i;while(i<n&&s[i]!='\n')i++;int e=i++;no++;while(e>b&&(s[e-1]==' '||s[e-1]=='\r'||s[e-1]=='\t'))e--;int in=0;while(b<e&&(s[b]==' '||s[b]=='\t')){in+=s[b]=='\t'?2:1;b++;}
    if(b==e||(s[b]=='/'&&b+1<e&&s[b+1]=='/'))continue;L[nl++]=(Ln){s+b,e-b,in,no};}
  nd=steps=0;for(int i=0;i<nl;i++){const char*p=L[i].p,*e=p+L[i].n;if(L[i].n<3||!eq(p,3,"def")||(p+3<e&&p[3]!=' '))continue;p+=3;while(p<e&&*p==' ')p++;const char*k=p;while(p<e&&*p!=' ')p++;int kn=p-k,no=L[i].no,j=0;while(j<nd&&(defs[j].kn!=kn||differ(defs[j].k,k,kn)))j++;
    if(!kn)err(no,"def needs a name: def NAME",0,0);else if(p<e)err(no,"def takes only a name; its data are $1, $2...",p+1,e-p-1);else if(word(k,kn,el_)>=0)err(no,"already an element",k,kn);else if(j<nd)err(no,"defined twice",k,kn);else if(i+1>=nl||L[i+1].ind<=L[i].ind)err(no,"def needs its elements below, indented",k,kn);else if(nd==64)err(no,"too many components",0,0);
    else{defs[nd].k=k;defs[nd].kn=kn;defs[nd++].li=i;}}
  block(0,0,root,0,0);
}

FAST
// ---------- layout ----------
typedef struct{int a,b;float w,k;int el;}TL; // letters a..b; k: height over that of a plain line; el: 1 + style of the … that ends it
static TL tl[512];
#define EM(g) (size*S[(g)->st].k/fonts[(g)->f].upem)
static int wrap(Node*n,float size,float maxw){ // greedy, in reading order; fills tl[]
  const Sty*S=n->sty;float x=0,lx=0;int a=0,e=-1,nx=0,c=0;GL*g=n->gl; // e: where the line may end, nx: where the next one starts
  for(int i=0;i<=n->ng;i++){
    if(i==n->ng||g[i].fl&2){if(c<512)tl[c++]=(TL){a,i,x,1};a=i+1;x=0;e=-1;continue;}
    float ls=g[i].fl&4?0:S[g[i].st].ls,ad=g[i].adv*EM(g+i)+ls;int space=g[i].fl&1;
    if(space){e=i;nx=i+1;lx=x;}else if(g[i].fl&8&&i>a){e=nx=i;lx=x;}
    if(!space&&x+ad-MAX(ls,0)>maxw+.01f&&e>=0){if(c<512)tl[c++]=(TL){a,e,lx,1};a=nx;x=0;for(int j=a;j<i;j++)x+=g[j].adv*EM(g+j)+(g[j].fl&4?0:S[g[j].st].ls);e=-1;}
    x+=ad;}
  return c;
}
static float tall(Node*n,int c){ // height of the first c lines, in plain ones: each is as tall as its largest letter asks
  if(n->ns<2)return c;float s=0;for(int i=0;i<c;i++){TL*t=tl+i;t->k=1;for(int j=t->a;j<t->b;j++)t->k=MAX(t->k,n->sty[n->gl[j].st].k);s+=t->k;}return s;}
static float widest(int c){float m=0;for(int i=0;i<c;i++)m=MAX(m,tl[i].w);return m;}
static int cuts(Node*n,float size,float maxw,int c){ // lines=: drops the lines that are too many, and ends with … whatever is cut
  const Sty*S=n->sty;GL*g=n->gl;int more=c>n->lines;c=MIN(c,n->lines);n->cutd=0;
  for(int i=0;i<c;i++){TL*t=tl+i;if(!(more&&i==c-1)&&t->w<=maxw+.5f)continue;int e=t->b,st;float w=t->w,d;
    #define DROP {e--;w-=g[e].adv*EM(g+e)+(g[e].fl&4?0:S[g[e].st].ls);}
    for(;;){while(e>t->a&&g[e-1].fl&1)DROP st=g[e>t->a?e-1:e].st;d=n->el[st].adv*EM(n->el+st);if(e<=t->a||w+d<=maxw+.01f)break;do DROP while(e>t->a&&g[e].adv==0);} // a mark goes with its letter
    t->b=e;t->w=w+d;t->el=st+1;n->cutd=1;}
  return c;
}
LEAN int fit(Node*n,float maxw,float*mw){
  float s=n->fs;int c;for(;;){c=wrap(n,s,maxw);*mw=widest(c);if(!n->maxl||(c<=n->maxl&&*mw<=maxw+.5f)||s<=8)break;s=MAX(8,s*.96f);}
  n->efs=s;if(n->lines){c=cuts(n,s,maxw,c);*mw=widest(c);if(n->cutd)return c;}if(n->bal&&c>1&&c<9){float lo=*mw/2,hi=*mw;for(int i=0;i<8;i++){float m=(lo+hi)/2;int k=wrap(n,s,m);if(k<=c&&widest(k)<=m+.5f)hi=m;else lo=m;}wrap(n,s,hi+.5f);}
  return c;
}
#define INFW 1e7f
#define ALN(n,c) ((c)->self?(c)->self-1:(n)->align)
#define EACH(n,c) for(Node*c=(n)->first;c;c=c->next)if(!c->abs)
static void measure(Node*n,float mw,float fw,float*ow,float*oh);
static int kids(Node*n){int k=0;EACH(n,c)k++;return k;}
static Node*flow(Node*c){while(c&&c->abs)c=c->next;return c;}
static float rowbase(Node*c,float iw,int def,int*kind){ // starting width of a row child; kind: 1 takes free space, 2 may shrink
  float w,h;*kind=0;if(c->pw&&def)return lim(c,0,c->pw*iw);if(c->dw>=0)return c->dw;if(c->dw==FILL&&def){*kind=1;return lim(c,0,0);}measure(c,INFW,-1,&w,&h);*kind=c->type!=T_PATH?c->dw==AUTO&&!c->pw?2:3:0;return w;
}
static int row_line(Node*n,Node*f,int left,float iw,int def){ // how many children share this line
  if(!n->wrap)return left;float x=0;int k=0,kd;for(Node*c=flow(f);c&&k<left;c=flow(c->next),k++){float w=rowbase(c,iw,def,&kd);if(k&&x+w>iw+.01f)break;x+=w+n->gx;}return k;
}
#define PADX(c) ((c)->type<T_TEXT?(c)->pad[1]+(c)->pad[3]:0)
LEAN void share(int k,float room,float*o){ // o: k sizes, then a base, a weight, a least and a most for each. By weight, as in CSS: whoever hits a limit stays there and the rest share again
  float*b=o+k,*wt=b+k,*lo=wt+k,*hi=lo+k;for(int it=0;it<=k;it++){float left=room,s=0,v=0;for(int i=0;i<k;i++){left-=wt[i]>0?b[i]:o[i];s+=wt[i];}if(s<=0)return;left=MAX(left,-s)/s;
    for(int i=0;i<k;i++)if(wt[i]>0){float t=b[i]+left*wt[i];o[i]=MAX(lo[i],MIN(hi[i],t));v+=o[i]-t;}
    for(int i=0;i<k;i++)if(wt[i]>0&&((v<1e-3f&&v>-1e-3f)||v*(o[i]-b[i]-left*wt[i])>0))wt[i]=0;}
}
LEAN void row_sizes(Node*n,Node*f,int k,float iw,int def,float*cw){ // main-axis widths of one line
  float tot=n->gx*MAX(0,k-1),fr=0,shr=0;int i=0,kd,ls=0;Node*c=flow(f);for(;i<k;c=flow(c->next),i++){cw[i]=rowbase(c,iw,def,&kd);ls|=c->lim;tot+=cw[i];if(kd==1)fr+=c->gw;if(kd>=2)shr+=MAX(0,cw[i]-PADX(c));}
  i=0;c=flow(f);if(ls){float*o=alloc(20*k),w,h;if(failed)return;for(;i<k;c=flow(c->next),i++){o[i]=cw[i];rowbase(c,iw,def,&kd);float b=kd==1?0:cw[i];if(kd>1&&c->lim){c->lim=0;measure(c,INFW,-1,&b,&h);c->lim=1;}
      w=tot<iw?kd==1?c->gw:0:kd>1&&b>=cw[i]?MAX(0,b-PADX(c)):0;o[k+i]=b;o[2*k+i]=w;o[3*k+i]=c->lo[0];o[4*k+i]=c->hi[0];}
    share(k,iw-n->gx*MAX(0,k-1),o);i=0;for(c=flow(f);i<k;c=flow(c->next),i++)if(def||c->dw!=FILL)cw[i]=o[i];return;}
  if(fr>0){if(tot<iw)for(;i<k;c=flow(c->next),i++)if(c->dw==FILL)cw[i]=(iw-tot)*c->gw/fr;if(tot<=iw)return;i=0;c=flow(f);}
  if(tot>iw&&shr>0){float over=MIN(tot-iw,shr);for(;i<k;c=flow(c->next),i++)if(c->dw==AUTO&&!c->pw&&c->type!=T_PATH)cw[i]-=over*MAX(0,cw[i]-PADX(c))/shr;} // padding does not shrink
}
SMALL
// ---------- grid ----------
typedef struct{int nc,nr;float*cw,*rh;}Grid;
static int grid_cells(Node*n,int nc){ // puts every child in a cell, row by row, like CSS auto-placement
  int cap=2;EACH(n,c)cap+=MAX(c->rs,1)+c->cr;u64*occ=alloc(cap*8);if(failed)return 0;zero(occ,cap*8);int nr=0,r=0,x=0;
  for(int pass=0;pass<2;pass++)EACH(n,c){int cs=CLAMP(c->cs,1,nc),rs=MAX(c->rs,1);u64 m=cs==64?~0ull:(1ull<<cs)-1;
    if(!pass){if(!c->cr)continue;c->gc=MIN(c->cc,nc-cs+1)-1;c->gr=c->cr-1;}
    else{if(c->cr)continue;for(;;){if(x+cs>nc){r++;x=0;}int hit=0;for(int i=0;i<rs&&r+i<cap;i++)hit|=(occ[r+i]>>x&m)!=0;if(!hit)break;x++;}c->gc=x;c->gr=r;}
    for(int i=0;i<rs&&c->gr+i<cap;i++)occ[c->gr+i]|=m<<c->gc;nr=MAX(nr,c->gr+rs);}
  return nr;
}
// Sizes one axis. need(i) of single-cell and spanning children is in the arrays below; avail<0 = size to content.
typedef struct{int at,span;float need,min;}Need;
static void tracks(const Track*t,int nt,int n,float gap,Need*q,int nq,float avail,float*o,int cols){
  #define TK(i) ((i)<nt?t[i].k:2)
  float fr=0,fu=0;int na=0;for(int i=0;i<n;i++){o[i]=TK(i)?0:t[i].v;if(TK(i)==1)fr+=t[i].v;na+=TK(i)==2;}
  for(int i=0;i<nq;i++)if(q[i].span==1&&TK(q[i].at)==2)o[q[i].at]=MAX(o[q[i].at],q[i].need);
  u8*own=alloc(n+4);if(failed)return;zero(own,n);for(int i=0;i<nq;i++)if(q[i].span==1)own[q[i].at]=1;
  for(int s=2;s<=64;s++){int more=0;for(int i=0;i<nq;i++){if(q[i].span>s){more=1;continue;}if(q[i].span!=s)continue;float have=gap*(s-1);int a=0,f=0,emp=0;for(int j=q[i].at;j<q[i].at+s&&j<n;j++){have+=o[j];a+=TK(j)==2;emp+=TK(j)==2&&!own[j];f+=TK(j)==1;}
      if(!f&&a&&q[i].need>have)for(int j=q[i].at;j<q[i].at+s&&j<n;j++)if(TK(j)==2&&!(emp&&own[j]))o[j]+=(q[i].need-have)/(emp?emp:a);}if(!more)break;} // tracks with no child of their own grow first
  float used=gap*MAX(0,n-1),au=0;for(int i=0;i<n;i++){used+=o[i];if(TK(i)==2)au+=o[i];}
  if(avail<0){for(int i=0;i<nq;i++){float have=gap*(q[i].span-1),f=0;for(int j=q[i].at;j<q[i].at+q[i].span&&j<n;j++){have+=o[j];if(TK(j)==1)f+=t[j].v;}if(f>0)fu=MAX(fu,(q[i].need-have)/MAX(f,1));}}
  else if(fr>0)fu=MAX(0,avail-used)/MAX(fr,1);
  else if(avail>used&&na){for(int i=0;i<n;i++)if(TK(i)==2)o[i]+=(avail-used)/na;}
  if(cols&&avail>=0&&used>avail&&au>0){ // columns give way down to the widest thing that cannot shrink
    float*lo=alloc(4*n+4);if(failed)return;zero(lo,4*n);for(int i=0;i<nq;i++)if(q[i].span==1)lo[q[i].at]=MAX(lo[q[i].at],q[i].min);
    for(int i=0;i<nq;i++){if(q[i].span<2)continue;float have=gap*(q[i].span-1);int a=0,f=0;for(int j=q[i].at;j<q[i].at+q[i].span&&j<n;j++){have+=TK(j)==2?lo[j]:o[j];a+=TK(j)==2;f+=TK(j)==1;}if(!f&&a&&q[i].min>have)for(int j=q[i].at;j<q[i].at+q[i].span&&j<n;j++)if(TK(j)==2)lo[j]+=(q[i].min-have)/a;}
    float left=0;for(int i=0;i<n;i++)if(TK(i)==2){lo[i]=MIN(lo[i],o[i]);left+=o[i]-lo[i];}
    float room=left-(used-avail);room=MAX(room,0);int m=na;u8*fz=alloc(n+4);if(failed)return;zero(fz,n);
    for(int it=0;it<=n&&m>0&&room>1e-3f;it++){float each=room/m;for(int i=0;i<n;i++)if(TK(i)==2&&!fz[i]){float g=MIN(each,o[i]-lo[i]);lo[i]+=g;room-=g;if(o[i]-lo[i]<1e-3f){fz[i]=1;m--;}}}
    for(int i=0;i<n;i++)if(TK(i)==2)o[i]=lo[i];}
  for(int i=0;i<n;i++)if(TK(i)==1)o[i]=fu*t[i].v;
}
static float run(const float*o,int a,int s,float gap){float w=gap*(s-1);for(int i=0;i<s;i++)w+=o[a+i];return w;}
static void cellsize(Node*n,Node*c,float w,float*a,float*b){int st=c->pw||c->dw==FILL||(c->type<T_PATH&&n->just==A_STRETCH&&c->dw==AUTO);measure(c,w+.02f,st?(c->pw?c->pw*w:w):-1,a,b);if(c->dh>=0)*b=c->dh;}
static Grid grid(Node*n,float iw,int def,float ih){
  Grid G={0};int k=kids(n);const Track*tc=n->tc;int ntc=n->ntc;Track one[64];
  if(n->tmin>0){int m=iw<INFW/2?ifl((iw+n->gx+.01f)/(n->tmin+n->gx)):k;ntc=CLAMP(m,1,64);for(int i=0;i<ntc;i++)one[i]=(Track){1,1};tc=one;}
  G.nc=MAX(ntc,1);G.nr=grid_cells(n,G.nc);G.nr=MAX(G.nr,n->ntr);G.cw=alloc(4*G.nc+4);G.rh=alloc(4*G.nr+4);Need*q=alloc(sizeof(Need)*k+4);if(failed)return G;
  int i=0;float a,b;EACH(n,c){int cs=CLAMP(c->cs,1,G.nc);float w,h;int fx=0;for(int j=0;j<cs;j++)fx|=!(c->gc+j<ntc)||tc[c->gc+j].k||cs>1;w=0;if(fx&&!(def&&cs==1&&c->gc<ntc&&tc[c->gc].k==1))measure(c,INFW,-1,&w,&h);float lo=0;if(w>0){if(c->dw>=0)lo=w;else if(def||iw<INFW/2)measure(c,0,-1,&lo,&h);}q[i++]=(Need){c->gc,cs,w,lo};}
  tracks(tc,ntc,G.nc,n->gx,q,i,def?iw:-1,G.cw,1);if(!def&&run(G.cw,0,G.nc,n->gx)>iw)tracks(tc,ntc,G.nc,n->gx,q,i,iw,G.cw,1);
  i=0;EACH(n,c){cellsize(n,c,run(G.cw,c->gc,CLAMP(c->cs,1,G.nc),n->gx),&a,&b);q[i++]=(Need){c->gr,MAX(c->rs,1),b,b};}
  tracks(n->tr,n->ntr,G.nr,n->gap,q,i,ih,G.rh,0);return G;
}
FAST
LEAN void measure(Node*n,float mw,float fw,float*ow,float*oh){
  if(fw<0&&n->dw>=0)fw=n->dw;
  if(n->lim){float a,b,c;n->lim=0;measure(n,MIN(mw,n->hi[0]),fw<0?fw:MAX(n->lo[0],MIN(n->hi[0],fw)),&a,&b);n->lim=1;
    if(fw<0&&(c=lim(n,0,a))!=a){n->lim=0;measure(n,c,c,&a,&b);n->lim=1;}
    c=lim(n,1,b);if(n->type==T_IMG&&c!=b&&b>0&&fw<0)a=lim(n,0,a*c/b);*ow=a;*oh=c;return;}
  for(int i=0;i<n->mn;i++)if(n->memo[i].mw==mw&&n->memo[i].fw==fw){*ow=n->memo[i].w;*oh=n->memo[i].h;return;}
  float w=0,h=0,av=fw>=0?fw:mw;
  if(n->type==T_TEXT){int c=fit(n,av,&w);w=fw>=0?fw:MIN(icl(w),MAX(av,w));h=tall(n,c)*n->efs*n->lh;}
  else if(n->type==T_PATH){w=fw>=0?fw:MAX(n->dw,0);h=MAX(n->dh,0);}
  else if(n->type==T_IMG){float as=imgs[n->im-1].w/(float)imgs[n->im-1].h;w=fw>=0?fw:n->dh>=0?n->dh*as:MIN((float)imgs[n->im-1].w,av);h=n->dh>=0?n->dh:w/as;}
  else{float px=n->pad[1]+n->pad[3],py=n->pad[0]+n->pad[2],iw=MAX(0,av-px);int k=kids(n);u32 save=ap;
    if(n->type==T_ROW){float*cw=alloc(4*k+4);if(failed)return;int ln=0;Node*c=flow(n->first);for(int left=k;left>0;ln++){int m=row_line(n,c,left,iw,fw>=0);row_sizes(n,c,m,iw,fw>=0,cw);float lw=n->gx*MAX(0,m-1),lh=0;
        for(int i=0;i<m;i++,c=flow(c->next)){float a,b;measure(c,cw[i]+.02f,cw[i],&a,&b);lw+=cw[i];lh=MAX(lh,c->dh>=0?c->dh:b);}w=MAX(w,lw);h+=lh+(ln?n->gap:0);left-=m;}if(ln>1&&iw<INFW/2)w=MAX(w,iw);}
    else if(n->type==T_GRID){Grid G=grid(n,iw,fw>=0,n->dh>=0?MAX(0,n->dh-py):-1);if(failed)return;w=run(G.cw,0,G.nc,n->gx);h=G.nr?run(G.rh,0,G.nr,n->gap):0;}
    else{EACH(n,c){float a,b;int st=fw>=0&&((c->type<T_PATH&&ALN(n,c)==A_STRETCH&&c->dw==AUTO)||c->dw==FILL||c->pw);measure(c,iw,st?(c->pw?c->pw*iw:iw):-1,&a,&b);w=MAX(w,a);h+=c->dh>=0?c->dh:b;}h+=n->gap*MAX(0,k-1);
      if(fw<0&&w<iw){h=0;EACH(n,c){float a,b;measure(c,w+.02f,-1,&a,&b);h+=c->dh>=0?c->dh:b;}h+=n->gap*MAX(0,k-1);}}
    ap=save;w+=px;h+=py;if(fw>=0)w=fw;if(n->dh>=0)h=n->dh;}
  int i=n->mn<4?n->mn++:3;n->memo[i].mw=mw;n->memo[i].fw=fw;n->memo[i].w=w;n->memo[i].h=h;*ow=w;*oh=h;
}
static void spread(int just,float left,int k,float*pos,float*gap){if(just==A_CENTER)*pos=left/2;else if(just==A_END)*pos=left;else if(just==A_BETWEEN&&k>1&&left>0)*gap+=left/(k-1);}
INL float shift(int al,float room){return al==A_CENTER?room/2:al==A_END?room:0;}
LEAN void place(Node*n,float x,float y,float w,float h){ // child arrays stay in the arena; it is reset per render
  x=CLAMP(x,-1e6f,1e6f);y=CLAMP(y,-1e6f,1e6f);w=CLAMP(w,0,1e6f);h=CLAMP(h,0,1e6f);
  n->x=x;n->y=y;n->w=w;n->h=h;if(n->type>=T_TEXT||!n->first||failed)return;
  float ix=x+n->pad[3],iy=y+n->pad[0],iw=MAX(0,w-n->pad[1]-n->pad[3]),ih=MAX(0,h-n->pad[0]-n->pad[2]),a,b;int k=kids(n);
  for(Node*c=n->first;c;c=c->next)if(c->abs){measure(c,w,c->dw==FILL?w:c->pw?c->pw*w:-1,&a,&b);if(c->dh>=0)b=c->dh;else if(c->dh==FILL)b=lim(c,1,h);else if(c->ph)b=lim(c,1,c->ph*h);
    float cx=c->axm==1?w-a-c->ax:c->axm==2?(w-a)/2+c->ax:c->ax,cy=c->aym==1?h-b-c->ay:c->aym==2?(h-b)/2+c->ay:c->ay;place(c,x+cx,y+cy,a,b);}
  if(n->type==T_GRID){Grid G=grid(n,iw,1,ih);if(failed)return;float*px=alloc(4*G.nc+4),*py=alloc(4*G.nr+4);if(failed)return;for(int i=0;i<G.nc;i++)px[i]=i?px[i-1]+G.cw[i-1]+n->gx:0;for(int i=0;i<G.nr;i++)py[i]=i?py[i-1]+G.rh[i-1]+n->gap:0;
    EACH(n,c){int gc=c->gc,gr=c->gr;float cw=run(G.cw,gc,CLAMP(c->cs,1,G.nc),n->gx),ch=run(G.rh,gr,MAX(c->rs,1),n->gap);cellsize(n,c,cw,&a,&b);int al=ALN(n,c);
      if(c->dh<0){if(c->ph)b=c->ph*ch;else if((c->dh==FILL&&c->type!=T_TEXT)||(al==A_STRETCH&&c->type<T_TEXT))b=ch;b=lim(c,1,b);}place(c,ix+px[gc]+shift(n->just,cw-a),iy+py[gr]+shift(al,ch-b),a,b);}
    return;}
  float*cw=alloc(4*k+4),*ch=alloc(4*k+4),*lh=alloc(4*k+4);int*lm=alloc(4*k+4);if(failed)return;
  if(n->type==T_ROW){int nl_=0,i=0;float tot=0;Node*c=flow(n->first);
    for(int left=k;left>0;nl_++){int m=lm[nl_]=row_line(n,c,left,iw,1);row_sizes(n,c,m,iw,1,cw+i);lh[nl_]=0;for(int j=0;j<m;j++,i++,c=flow(c->next)){measure(c,cw[i]+.02f,cw[i],&a,&b);ch[i]=c->dh>=0?c->dh:b;lh[nl_]=MAX(lh[nl_],ch[i]);}tot+=lh[nl_]+(nl_?n->gap:0);left-=m;}
    if(!n->wrap)lh[0]=ih;else if(ih>tot)for(int j=0;j<nl_;j++)lh[j]+=(ih-tot)/nl_;
    c=flow(n->first);i=0;for(int l=0;l<nl_;l++){float used=n->gx*(lm[l]-1),pos=0,gap=n->gx;for(int j=0;j<lm[l];j++)used+=cw[i+j];spread(n->just,iw-used,lm[l],&pos,&gap);
      for(int j=0;j<lm[l];j++,i++){Node*nx=flow(c->next);int al=ALN(n,c);if(c->dh<0){if(c->ph)ch[i]=c->ph*ih;else if((c->dh==FILL&&c->type!=T_TEXT)||(al==A_STRETCH&&c->type<T_TEXT))ch[i]=lh[l];ch[i]=lim(c,1,ch[i]);}place(c,ix+pos,iy+shift(al,lh[l]-ch[i]),cw[i],ch[i]);pos+=cw[i]+gap;c=nx;}iy+=lh[l]+n->gap;}
    return;}
  int i=0,ls=0;float used=n->gap*MAX(0,k-1),fr=0;EACH(n,c){ls|=c->lim;int st=(c->type<T_PATH&&ALN(n,c)==A_STRETCH&&c->dw==AUTO)||c->dw==FILL||c->pw;measure(c,iw,st?(c->pw?c->pw*iw:iw):-1,&a,&b);cw[i]=a;if(c->dh==FILL){ch[i]=0;fr+=c->gh;}else ch[i]=c->dh>=0?c->dh:c->ph?lim(c,1,c->ph*ih):b;used+=ch[i++];}
  float left=ih-used,pos=0,gap=n->gap;if(ls&&fr>0){float*o=alloc(20*k);if(failed)return;i=0;EACH(n,c){o[i]=ch[i];o[k+i]=0;o[2*k+i]=c->dh==FILL?c->gh:0;o[3*k+i]=c->lo[1];o[4*k+i]=c->hi[1];i++;}
    share(k,left+used-n->gap*MAX(0,k-1),o);left=ih-n->gap*MAX(0,k-1);for(i=0;i<k;i++)left-=ch[i]=o[i];}
  else if(fr>0){i=0;EACH(n,c){if(c->dh==FILL)ch[i]=MAX(0,left)*c->gh/fr;i++;}left=MIN(left,0);}spread(n->just,left,k,&pos,&gap);
  i=0;EACH(n,c){place(c,ix+shift(ALN(n,c),iw-cw[i]),iy+pos,cw[i],ch[i]);pos+=ch[i++]+gap;}
}

// ---------- display list ----------
enum{O_RECT,O_RING,O_SHADOW,O_GLYPHS,O_PATH,O_BLUR,O_SOFT};
struct Corner;struct Im;struct Clip;
typedef struct{Glyph*g;int x,y;u32 c;u8 own,st;}GP; // own: painted in c, whatever the text is
typedef struct Op{u8 t,opaque,yinv,xinv,st;int x0,y0,x1,y1;int bx0,by0,bx1,by1;float r,sw;Paint*p;float op;u32 solid;u32*lut;float gx,gy,gc;float rx,ry,cx,cy;
  GP*gp;int ngp;u8*tab;int tw,th;Seg*sg;int nsg;int*bk;int*bi;u32*hrow;int sx0;float sk;Node*n;u32*hist;struct Corner*ct;float*sm;int ss,gx0,gy0,gw,gh,from;float*pj;struct Im*im;struct Clip*cl;}Op;
static Op ops[60000];static int nop;static u8 curst; // style being drawn
static int W,H,S;static int want_check;
static struct Clip*curclip_(void);
NOI Op*newop(int t,Node*n){if(nop>=60000){failed=2;return ops;}Op*o=ops+nop++;zero(o,sizeof*o);o->t=t;o->n=n;o->st=curst;o->cl=curclip_();return o;}
// ---------- transforms ----------
// A transformed element is not drawn and then warped: its outlines are mapped to the canvas and filled there,
// so text and edges stay sharp. Its paints are looked up through the inverse matrix.
typedef struct Xf{float m[9],i[9];int id;}Xf; // element -> canvas and back, row by row; the last row is the perspective
static Xf*CT;static int xfn; // the one in force, or 0
static void mul3(const float*a,const float*b,float*o){for(int r=0;r<3;r++)for(int c=0;c<3;c++){double s=0;for(int k=0;k<3;k++)s+=(double)a[r*3+k]*b[k*3+c];o[r*3+c]=(float)s;}}
static int inv3(const float*f,float*o){ // 0 if it flattens everything to a line
  double m[9],c[9],d=0;for(int i=0;i<9;i++)m[i]=f[i];for(int i=0;i<9;i++){int r=i%3,k=i/3,a=(r+1)%3,b=(r+2)%3,e=(k+1)%3,g=(k+2)%3;c[i]=m[a*3+e]*m[b*3+g]-m[a*3+g]*m[b*3+e];}
  for(int k=0;k<3;k++)d+=m[k]*c[k*3];if(d<1e-7&&d>-1e-7)return 0;for(int i=0;i<9;i++)o[i]=(float)(c[i]/d);return 1;
}
static void mapto(const float*m,float x,float y,float*X,float*Y){float w=m[6]*x+m[7]*y+m[8],u=m[0]*x+m[1]*y+m[2],v=m[3]*x+m[4]*y+m[5];w=MAX(w,NEAR);x=CLAMP(u/w,-1e6f,1e6f);y=CLAMP(v/w,-1e6f,1e6f);*X=x;*Y=y;}
static void jac(const float*m,float x,float y,float*j){float w=MAX(m[6]*x+m[7]*y+m[8],NEAR),X,Y;mapto(m,x,y,&X,&Y);j[0]=(m[0]-X*m[6])/w;j[1]=(m[1]-X*m[7])/w;j[2]=(m[3]-Y*m[6])/w;j[3]=(m[4]-Y*m[7])/w;} // how a small step moves on the canvas
static void zooms(Node*n,float*sx,float*sy){ // largest enlargement across and down the element
  *sx=*sy=0;for(int k=0;k<5;k++){float j[4];jac(CT->m,n->x+(k==4?.5f:k&1)*n->w,n->y+(k==4?.5f:k>>1)*n->h,j);*sx=MAX(*sx,sq(j[0]*j[0]+j[2]*j[2]));*sy=MAX(*sy,sq(j[1]*j[1]+j[3]*j[3]));}
  *sx=CLAMP(*sx,.01f,64);*sy=CLAMP(*sy,.01f,64);}
static int xenter(Node*n,Xf*x){ // 0: nothing can be seen
  float a=n->rot*PI/180,c=fcos(a),s=fsin(a),R[9]={c,-s,0,s,c,0,0,0,1},t[9],u[9];float tx=fsin(n->skx*PI/180)/fcos(n->skx*PI/180),ty=fsin(n->sky*PI/180)/fcos(n->sky*PI/180);
  if(n->rot==0){R[0]=R[4]=1;R[1]=R[3]=0;}float K[9]={n->scx,tx*n->scy,0,ty*n->scx,n->scy,0,0,0,1};mul3(R,K,t);if(n->mat){mul3(n->mat,t,u);cpy(t,u,36);}
  float ox=n->x+n->w*n->orx,oy=n->y+n->h*n->ory,A[9]={1,0,ox,0,1,oy,0,0,1},B[9]={1,0,-ox,0,1,-oy,0,0,1};mul3(t,B,u);mul3(A,u,t);if(CT){mul3(CT->m,t,u);cpy(t,u,36);}
  if(t[6]==0&&t[7]==0){if(t[8]<=0)return 0;for(int i=0;i<9;i++)t[i]/=t[8];}
  cpy(x->m,t,36);if(!inv3(t,x->i))return 0;for(int k=0;k<9;k++)if(!(t[k]<1e9f&&t[k]>-1e9f&&x->i[k]<1e9f&&x->i[k]>-1e9f))return 0;if(t[6]==0&&t[7]==0){x->i[6]=x->i[7]=0;x->i[8]=1;}x->id=++xfn;return 1;
}
static int same_xf(const Xf*x){static const float I[9]={1,0,0,0,1,0,0,0,1};for(int i=0;i<9;i++){float d=x->m[i]-I[i];if(d>1e-5f||d<-1e-5f)return 0;}return 1;}
static void mapsegs(Segs*g){ // what lies behind the viewer is cut away
  const float*m=CT->m;if(m[6]==0&&m[7]==0){for(int i=0;i<g->n;i++){Seg*s=g->s+i;Seg r;mapto(m,s->x0,s->y0,&r.x0,&r.y0);mapto(m,s->x1,s->y1,&r.x1,&r.y1);*s=r;}return;}
  Segs o={0};float sx=0,sy=0,X,Y;int pen=0;
  #define GO(x_,y_) {mapto(m,x_,y_,&X,&Y);if(!pen){o.x=sx=X;o.y=sy=Y;pen=1;}else if(X!=o.x||Y!=o.y)seg(&o,X,Y);}
  for(int i=0;i<g->n&&!failed;i++){Seg s=g->s[i];float a=m[6]*s.x0+m[7]*s.y0+m[8]-NEAR,b=m[6]*s.x1+m[7]*s.y1+m[8]-NEAR;if(a>=0)GO(s.x0,s.y0)if((a>=0)!=(b>=0)){float t=a/(a-b);GO(s.x0+(s.x1-s.x0)*t,s.y0+(s.y1-s.y0)*t)}
    if(i+1==g->n||g->s[i+1].x0!=s.x1||g->s[i+1].y0!=s.y1){if(b>=0)GO(s.x1,s.y1)if(pen&&(o.x!=sx||o.y!=sy))seg(&o,sx,sy);pen=0;}}
  *g=o;
}
// ---------- images ----------
// @name can fill any shape. A picture is decoded once, scaled once to the exact pixels it covers, and the
// scaled copy is kept between renders. JPEGs are decoded already reduced when they are drawn small.
typedef struct Im{int idx;float ox,oy,kx,ky,up;int x0,y0,x1,y1,st;u32 a;u32*px;struct Op*pre;}Im; // ox..ky: canvas -> picture
#ifdef __wasm__
#define DECMAX (88u<<20)
#define RESMAX (48u<<20)
#define NOPOOL !dec_
static u8*dec_,*res_;
static void pools(void){if(dec_)return;long p=__builtin_wasm_memory_grow(0,(DECMAX+RESMAX)>>16);if(p<0)return;dec_=(u8*)(p<<16);res_=dec_+DECMAX;}
#else
#define DECMAX (256u<<20)
#define RESMAX (96u<<20)
static u8 dec_[DECMAX] __attribute__((aligned(64))),res_[RESMAX] __attribute__((aligned(64)));
#define NOPOOL 0
static void pools(void){}
static int(*finder)(const char*,int);
void PUB(tz_hook)(int(*f)(const char*,int)){finder=f;}
#endif
static u32 resn;typedef struct{Im k;int b[4];int opq;u32*px;int st;}ResC;static ResC resc[128];static int rescn;
static struct{int gen,sh,w,h;u32*px;}lastd;
typedef u8 S16 __attribute__((vector_size(16)));
typedef struct{int*lo;int16_t*w;int t;}Taps;
static float cubicw(float x){x=x<0?-x:x;return x<1?(1.5f*x-2.5f)*x*x+1:x<2?((-.5f*x+2.5f)*x-4)*x+2:0;}
LEAN Taps taps(int a,int b,float o,float k,int n){ // weights for canvas pixels a..b over n picture pixels; Catmull-Rom, widened when shrinking
  Taps T={0};float s=MAX(k,1),sup=2*s;T.t=((int)icl(sup)*2+2)&~1;T.lo=alloc((b-a)*4+4);T.w=alloc((b-a)*T.t*2+16);if(failed)return T;
  float*f=alloc(T.t*4+16);if(failed)return T;for(int i=a;i<b;i++){float c=(i+.5f-o)*k;int lo=(int)MAX(c-sup+.5f,0),hi=(int)MIN(c+sup+.5f,(float)n);lo=MIN(lo,n-1);hi=CLAMP(hi,lo+1,MIN(n,lo+T.t));int16_t*w=T.w+(i-a)*T.t;zero(w,T.t*2);T.lo[i-a]=lo;float sum=0;
    for(int j=lo;j<hi;j++){f[j-lo]=cubicw((j+.5f-c)/s);sum+=f[j-lo];}if(sum<1e-3f&&sum>-1e-3f){w[0]=16384;continue;}int tot=0,best=0;for(int j=0;j<hi-lo;j++){w[j]=rnd(f[j]/sum*16384);tot+=w[j];if(w[j]>w[best])best=j;}w[best]+=16384-tot;}
  return T;
}
static void imgprep(Op*o){
  Im*m=o->im;Img*g=imgs+m->idx;int bw=o->bx1-o->bx0,bh=o->by1-o->by0,x0=MAX(m->x0,o->bx0),x1=MIN(m->x1,o->bx1),y0=MAX(m->y0,o->by0),y1=MIN(m->y1,o->by1),full=x0==o->bx0&&x1==o->bx1&&y0==o->by0&&y1==o->by1;
  for(int i=0;i<rescn;i++){ResC*c=resc+i;if(c->k.idx==g->gen&&c->k.ox==m->ox&&c->k.oy==m->oy&&c->k.kx==m->kx&&c->k.ky==m->ky&&c->b[0]==o->bx0&&c->b[1]==o->by0&&c->b[2]==o->bx1&&c->b[3]==o->by1&&c->k.x0==m->x0&&c->k.x1==m->x1&&c->k.y0==m->y0&&c->k.y1==m->y1){m->px=c->px;m->st=c->st;o->opaque=c->opq&&m->a==255;return;}}
  int st=(bw+VPX+15)&~15;u64 sz=(u64)st*bh*4+64;if(resn+sz>RESMAX||NOPOOL){failed=3;return;}u32*px=(u32*)(res_+resn);resn+=(sz+63)&~63u;zero(px,sz);
  if(x0<x1&&y0<y1){u32 save=ap;int sh=0;float k=MIN(m->kx,m->ky);if(g->kind==2)while(sh<3&&(2<<sh)<=k*1.001f)sh++;
    if(lastd.gen!=g->gen||lastd.sh!=sh||!lastd.px){int r=3;lastd.px=0;for(int s=sh;s<4;s++){r=img_decode(g->d,g->n,s,dec_,DECMAX-(8u<<20),&lastd.px,&lastd.w,&lastd.h);if(r!=3||g->kind!=2)break;}if(r){lastd.px=0;failed=r==3?3:4;return;}lastd.gen=g->gen;lastd.sh=sh;}
    int sw=lastd.w,sh_=lastd.h;float fx=(float)sw/g->w,fy=(float)sh_/g->h;Taps X=taps(x0,x1,m->ox,m->kx*fx,sw),Y=taps(y0,y1,m->oy,m->ky*fy,sh_);if(failed)return;
    int r0=Y.lo[0],r1=MIN(sh_,Y.lo[y1-y0-1]+Y.t),w=x1-x0,ts=(w+3)&~3;u32*mid=(u32*)(lastd.px+(u64)sw*sh_+16);mid=(u32*)(((uintptr_t)mid+63)&~63ull);if((u8*)mid+(u64)ts*(r1-r0)*4+64>dec_+DECMAX){failed=3;return;}
    for(int y=r0;y<r1;y++)KC(hscale)(mid+(u64)(y-r0)*ts,lastd.px+(u64)y*sw,X.lo,X.w,X.t,w);
    for(int y=0;y<y1-y0;y++){u32*d=px+(u64)(y0-o->by0+y)*st+(x0-o->bx0);int lo=Y.lo[y]-r0;KC(vscale)(d,mid+(u64)lo*ts,ts,Y.w+y*Y.t,MIN(Y.t,r1-r0-lo),w);
      if(g->alpha)for(int x=0;x<w;x++){u32 v=d[x],al=v>>24;d[x]=MIN(v&255,al)|MIN(v>>8&255,al)<<8|MIN(v>>16&255,al)<<16|al<<24;}}
    ap=save;}
  m->px=px;m->st=st;int opq=full&&!g->alpha;o->opaque=opq&&m->a==255;if(rescn<128){ResC*c=resc+rescn++;c->k=*m;c->k.idx=g->gen;c->b[0]=o->bx0;c->b[1]=o->by0;c->b[2]=o->bx1;c->b[3]=o->by1;c->opq=opq;c->px=px;c->st=st;}
}
static float qstep(float s){float q=1.f/64;while(q<s)q*=1.18920712f;return q;} // so that a turning picture is not scaled again for every frame
static void xpicture(Op*o,Node*n,float x,float y,float w,float h){ // scales the picture flat, at the size it is seen; rows then sample that copy
  Im*m=o->im;float sx,sy;zooms(n,&sx,&sy);m->up*=MAX(sx,sy);sx=qstep(MIN(sx*1.1f,2*m->kx));sy=qstep(MIN(sy*1.1f,2*m->ky));float big=w*sx*h*sy/1.5e6f;if(big>1){big=sq(big);sx/=big;sy/=big;} // no finer than twice the picture itself, nor than 1.5 Mpx
  int pw=CLAMP(icl(w*sx),1,4096),ph=CLAMP(icl(h*sy),1,4096);float fx=pw/w,fy=ph/h;const float*i=CT->i;
  Op*p=alloc(sizeof(Op));Im*k=alloc(sizeof(Im));float*j=alloc(36);if(failed)return;zero(p,sizeof*p);p->bx1=pw;p->by1=ph;p->im=k;*k=*m;k->a=255;Img*g=imgs+m->idx;
  k->ox=(m->ox-x)*fx;k->oy=(m->oy-y)*fy;k->kx=m->kx/fx;k->ky=m->ky/fy;k->x0=rnd(k->ox);k->y0=rnd(k->oy);k->x1=rnd(k->ox+g->w/k->kx);k->y1=rnd(k->oy+g->h/k->ky);
  for(int c=0;c<3;c++){j[c]=i[c]*fx-i[6+c]*(x*fx+.5f);j[3+c]=i[3+c]*fy-i[6+c]*(y*fy+.5f);j[6+c]=i[6+c];}m->pre=p;o->pj=j;
}
static void pjrow(const float*p,int x,int y,float*c){for(int k=0;k<3;k++){c[2*k]=p[3*k]*(x+.5f)+p[3*k+1]*(y+.5f)+p[3*k+2];c[2*k+1]=p[3*k];}}
enum{FT_COVER,FT_CONTAIN,FT_FILL,FT_NONE,FT_DOWN};
static void setimg(Op*o,int idx,Node*n,float op,float x,float y,float w,float h){ // where the picture falls; the pixels come later, in imgprep
  Im*m=o->im=alloc(sizeof(Im));if(failed)return;Img*g=imgs+idx;m->idx=idx;m->a=(u32)rnd(op*255);w=MAX(w,1);h=MAX(h,1);
  float a=w/g->w,b=h/g->h,sx=n->fitm==FT_COVER?MAX(a,b):n->fitm==FT_NONE?1:n->fitm==FT_DOWN?MIN(1,MIN(a,b)):MIN(a,b),sy=sx;if(n->fitm==FT_FILL){sx=a;sy=b;}sx*=n->zoom;sy*=n->zoom;
  float dw=MIN(g->w*sx,1e6f),dh=MIN(g->h*sy,1e6f);m->ox=x+(w-dw)*n->posx;m->oy=y+(h-dh)*n->posy;m->up=MAX(sx,sy);
  if(n->fitm!=FT_COVER&&n->fitm!=FT_FILL){m->ox=rnd(m->ox);m->oy=rnd(m->oy);dw=MAX(1,rnd(dw));dh=MAX(1,rnd(dh));} // edges that show land on whole pixels
  m->kx=g->w/dw;m->ky=g->h/dh;m->x0=rnd(m->ox);m->y0=rnd(m->oy);m->x1=rnd(m->ox+dw);m->y1=rnd(m->oy+dh);o->yinv=o->xinv=0;m->pre=0;if(CT)xpicture(o,n,x,y,w,h);
}
// ---------- clipping children to their container ----------
typedef struct Clip{Op q;struct Clip*up;int x0,y0,x1,y1,y,r,inv,mst;u8*row,*m;}Clip;
static Clip*curclip;static Clip*curclip_(void){return curclip;}static const u8*cm; // coverage of the current row, or 0
static int whole(Op*o,int y,int lw,int rw);static int edge(Op*o,int y,int right,u8*m);
static void xpaint(Op*o){ // gradient set up in element coordinates -> canvas coordinates
  const float*i=CT->i;o->yinv=o->xinv=0;
  if(o->p->kind==2){float A=o->gx,B=o->gy,C=o->gc-.5f*(A+B),u[3];for(int k=0;k<3;k++)u[k]=A*i[k]+B*i[3+k]+C*i[6+k];
    if(i[6]==0&&i[7]==0){o->gx=u[0];o->gy=u[1];o->gc=u[2]+.5f*(u[0]+u[1]);o->yinv=u[1]==0;o->xinv=u[0]==0;return;}
    o->pj=alloc(36);if(failed)return;zero(o->pj,36);cpy(o->pj,u,12);cpy(o->pj+6,i+6,12);return;}
  float*p=o->pj=alloc(36);if(failed)return;for(int k=0;k<3;k++){p[k]=(i[k]-(o->cx+.5f)*i[6+k])*o->rx;p[3+k]=(i[3+k]-(o->cy+.5f)*i[6+k])*o->ry;p[6+k]=i[6+k];}
}
static void setpaint(Op*o,Paint*p,float op,float x,float y,float w,float h){
  if(p->kind==4){setimg(o,p->c[0],o->n,op,x,y,w,h);return;}
  o->p=p;u32 m=(u32)rnd(op*255);u32 a=255;for(int i=0;i<p->n;i++)a&=p->c[i]>>24;o->opaque=a==255&&m==255;
  if(p->kind==1){o->solid=scale8(premul(p->c[0]),m);o->yinv=o->xinv=1;return;}
  u32*l=o->lut=alloc(1024*4);if(failed)return;u32 c[4];for(int i=0;i<p->n;i++)c[i]=scale8(premul(p->c[i]),m);
  typedef float F4 __attribute__((vector_size(16)));typedef i32 I4 __attribute__((vector_size(16)));F4 f[4];for(int i=0;i<p->n;i++)for(int j=0;j<4;j++)f[i][j]=(float)(c[i]>>8*j&255);
  for(int i=0;i<1024;i++){float t=i*(p->n-1)/1023.f;int k=MIN((int)t,p->n-2);t-=k;I4 v=__builtin_convertvector(f[k]+(f[k+1]-f[k])*t+.5f,I4);S16 b=(S16)v;b=__builtin_shufflevector(b,b,0,4,8,12,0,4,8,12,0,4,8,12,0,4,8,12);l[i]=((vw4)b)[0];}
  if(p->kind==2){float a0=p->ang*PI/180,dx=fsin(a0),dy=-fcos(a0);if(dx<1e-4f&&dx>-1e-4f)dx=0;if(dy<1e-4f&&dy>-1e-4f)dy=0;float len=(dx<0?-dx:dx)*w+(dy<0?-dy:dy)*h;len=MAX(len,1e-3f);
    o->gx=dx/len*1023;o->gy=dy/len*1023;o->gc=(.5f-((x+w/2-.5f)*dx+(y+h/2-.5f)*dy)/len)*1023+.5f;o->yinv=dy==0;o->xinv=dx==0;}
  else{o->cx=x+w/2-.5f;o->cy=y+h/2-.5f;o->rx=2/MAX(w,1);o->ry=2/MAX(h,1);}
  if(CT)xpaint(o);
}
static void bounds(Op*o,int a,int b,int c,int d){o->bx0=MAX(a,0);o->by0=MAX(b,0);o->bx1=MIN(c,W);o->by1=MIN(d,H);if(curclip){Clip*k=curclip;o->bx0=MAX(o->bx0,k->x0);o->by0=MAX(o->by0,k->y0);o->bx1=MIN(o->bx1,k->x1);o->by1=MIN(o->by1,k->y1);}if(o->bx0>=o->bx1||o->by0>=o->by1)nop--;}
static void path_op(Node*n,float op);static void layer(Node*n,Segs*o,Paint*pt,int im,float op,float h,u32*hist);static void boxed(Node*n,float op);
static struct Corner*corners(Node*n,int w,int h,float sw,float*ext);
static void odd_shadow(Op*o,int bw,int bh,int E,float sg);
static int lvls(GL*g,int n){int m=0;for(int i=0;i<n;i++)m=MAX(m,g[i].lv);return m;}
LEAN int*visual(GL*g,int n,int base){ // reading order -> left-to-right drawing order (rule L2)
  int*o=alloc(4*n+4);if(failed)return o;for(int i=0;i<n;i++)o[i]=i;int e=n;while(e>0&&g[e-1].fl&1)g[--e].lv=base;
  for(int l=2;l>=1;l--)for(int i=0;i<n;){if(g[i].lv<l){i++;continue;}int j=i;while(j<n&&g[j].lv>=l)j++;for(int a=i,b=j-1;a<b;a++,b--){int t=o[a];o[a]=o[b];o[b]=t;}i=j;}
  return o;
}
static void emit(Node*n,float op);
typedef struct Ink{struct Ink*next;Segs s;Paint p;}Ink; // one layer of a colour letter under a transform
static float startx(Node*n,const TL*t,int rt){int al=n->ta;if(al==A_START)al=rt?A_RIGHT:A_LEFT;else if(al==A_END)al=rt?A_LEFT:A_RIGHT;return n->x+(al==A_CENTER?(n->w-t->w)/2:al==A_RIGHT?n->w-t->w:0);}
SMALL
static void bar(Node*n,Paint*p,int im,float op,float hh,float a,float b,float c,float d){ // a rectangle in the paint of the text
  if(CT){Segs g={0};g.x=a;g.y=b;seg(&g,c,b);seg(&g,c,d);seg(&g,a,d);seg(&g,a,b);if(failed)return;mapsegs(&g);layer(n,&g,p,im,op,im?hh:n->h,0);return;}
  Op*o=newop(O_RECT,n);o->x0=rnd(a);o->y0=rnd(b);o->x1=MAX(rnd(c),o->x0+1);o->y1=o->y0+MAX(rnd(d-b),1);if(im)setimg(o,im-1,n,op,n->x,n->y,n->w,hh);else setpaint(o,p,op,n->x,n->y,n->w,n->h);if(!failed)bounds(o,o->x0,o->y0,o->x1,o->y1);
}
static void bars(Node*n,const TL*l,int c,float lh,float base,float op,int over){ // behind the letters what bg= asks for; over them, the lines
  const Sty*S=n->sty;GL*gl=n->gl;float size=n->efs,top=0,hh=n->tk*lh;
  for(int i=0;i<c;i++){const TL*t=l+i;float ly=n->y+top*lh+base*t->k;top+=t->k;if(t->b<=t->a)continue;int rt=gl[t->a].fl>>5&1,m=t->b-t->a,cur=-1,*vo=0;float x=startx(n,t,rt),x0=0,sp=0;if(n->rtl||lvls(gl+t->a,m)){vo=visual(gl+t->a,m,rt);if(failed)return;}
    for(int z=0;z<=m;z++){int id=-1;GL*q=0;if(z<m){q=gl+t->a+(vo?vo[z]:z);const Sty*s=S+q->st;if(over?s->deco:s->bg.kind){id=over?s->di:s->bi;if(id<0)id=q->st;}}
      if(id!=cur){if(cur>=0){const Sty*s=S+cur;float e=x-sp,z=size*s->k;
            if(!over){Font*F=font(s->font);float v=z/F->upem;bar(n,(Paint*)&s->bg,0,op,hh,x0-z*.1f,ly-F->asc*v,e+z*.1f,ly-F->desc*v);}
            else{float w=z*(s->wf==2?.09f:s->wf?.075f:.06f);w=MAX(w,1);Paint*p=s->own?(Paint*)&s->fill:&n->fill;int im=s->own?0:n->im;if(s->deco&1)bar(n,p,im,op,hh,x0,ly+z*.11f,e,ly+z*.11f+w);if(s->deco&2)bar(n,p,im,op,hh,x0,ly-z*.28f-w/2,e,ly-z*.28f+w/2);}
            if(failed)return;}
        cur=id;x0=x;}
      if(q){sp=q->fl&4?0:S[q->st].ls;x+=q->adv*EM(q)+sp;}}}
}
FAST
static void lettered(Node*n,const TL*l,int c,float lh,float base,float op,int under);
static void text_op(Node*n,float op){
  float mw;Font*f=font(n->font);int c=fit(n,n->w+.05f,&mw),ns=n->ns;float size=n->efs,u=size/f->upem,lh=n->efs*n->lh,base=(lh-(f->asc-f->desc)*u)/2+f->asc*u,top=0;const Sty*S=n->sty;GL*gl=n->gl;
  n->nl=c;n->tk=tall(n,c);n->shx=mw;float hh=n->tk*lh;u32*hist=0;int pen=n->sw>0&&n->str.kind;if(want_check&&!(pen&&!n->im&&n->fill.kind==1&&!(n->fill.c[0]>>24))){hist=alloc(65*4*ns);if(failed)return;zero(hist,65*4*ns);}
  TL tmp[512];cpy(tmp,tl,c*sizeof(TL));
  if(n->cutd)for(int i=0;i<c;i++){TL*t=tmp+i;if(!t->el)continue;int r=gl[t->a].fl&32;GL*q=gl+t->b++;*q=n->el[t->el-1];q->fl=r;q->lv=r>>5;} // it takes the place of the first letter left out
  int bg=0,dc=0;for(int i=0;i<ns;i++){bg|=S[i].bg.kind;dc|=S[i].deco;}if(bg)bars(n,tmp,c,lh,base,op,0);if(pen&&!failed)lettered(n,tmp,c,lh,base,op,1);if(failed)return;
  Segs*ts=0;Ink*ink=0,**last=&ink;if(CT){ts=alloc(ns*sizeof(Segs));if(failed)return;zero(ts,ns*sizeof(Segs));}
  for(int i=0;i<c;i++){TL t=tmp[i];float ly=n->y+top*lh+base*t.k;top+=t.k;if(t.b<=t.a)continue;int rt=gl[t.a].fl>>5&1;float x=startx(n,&t,rt);int y=rnd(ly);
    if(!CT&&(y+n->efs*t.k<0||y-n->efs*t.k*1.5f>H))continue;
    int k=0,m=t.b-t.a,*vo=0,room=m,g;u32 at,tc;u64 seen[4]={0};if(!CT)for(int z=t.a;z<t.b;z++)if(fonts[gl[z].f].colr)room+=tints(fonts+gl[z].f,gl[z].g,&at);
    GP*gp=alloc(room*sizeof(GP));if(failed)return;if(n->rtl||lvls(gl+t.a,m)){vo=visual(gl+t.a,m,rt);if(failed)return;}
    for(int z=0;z<m;z++){GL*q=gl+t.a+(vo?vo[z]:z);const Sty*s=S+q->st;Font*F=fonts+q->f;float sz=size*s->k,v=sz/F->upem;int lay=q->g&&!(q->fl&1)?tints(F,q->g,&at):0;
      if(!q->g||q->fl&1);
      else if(CT)for(int l=0;l<MAX(lay,1);l++){Segs*to=ts+q->st;g=q->g;if(lay&&tint(F,at+4*l,&g,&tc)){Ink*w=alloc(sizeof(Ink));if(failed)return;zero(w,sizeof*w);w->p.kind=w->p.n=1;w->p.c[0]=tc;*last=w;last=&w->next;to=&w->s;}
          use(F);gparts=64;glyph_segs(F,g,v,x+q->dx*v,ly-q->dy*v,to,0);if(failed)return;}
      else if(x>-2000&&x<W+10){float px=x+q->dx*v;int s4=ifl(px*4+.5f),ix=s4>>2,yy=y-rnd(q->dy*v);
        for(int l=0;l<MAX(lay,1);l++){int own=0;g=q->g;if(lay)own=tint(F,at+4*l,&g,&tc);Glyph*G=glyph(q->f,g,sz,s4&3);if(!G->w||(own&&!(tc>>24)))continue;gp[k++]=(GP){G,ix+G->x,yy+G->y,own?scale8(premul(tc),(u32)rnd(op*255)):0,own,q->st};seen[q->st>>6]|=1ull<<(q->st&63);}}
      x+=q->adv*v+(q->fl&4?0:s->ls);}
    for(int s=0;s<ns&&k;s++){if(!(seen[s>>6]>>(s&63)&1))continue;int h=0;GP*p=gp;for(int z=0;z<k;z++)h+=gp[z].st==s;if(h<k){p=alloc(h*sizeof(GP));if(failed)return;h=0;for(int z=0;z<k;z++)if(gp[z].st==s)p[h++]=gp[z];}
      int a=1<<30,b=1<<30,cc=-(1<<30),d=-(1<<30);for(int z=0;z<h;z++){GP*q=p+z;a=MIN(a,q->x);b=MIN(b,q->y);cc=MAX(cc,q->x+q->g->w);d=MAX(d,q->y+q->g->h);}
      curst=s;Op*o=newop(O_GLYPHS,n);curst=0;o->gp=p;o->ngp=h;int im=S[s].own?S[s].fill.kind==4:n->im;
      if(im)setimg(o,S[s].own?(int)S[s].fill.c[0]:n->im-1,n,op,n->x,n->y,n->w,hh);else{setpaint(o,S[s].own?(Paint*)&S[s].fill:&n->fill,op,n->x,n->y,n->w,n->h);if(hist)o->hist=hist+65*s;}if(failed)return;bounds(o,a,b,cc,d);}}
  if(CT)for(int s=0;s<ns;s++)if(ts[s].n){int own=S[s].own,im=own?S[s].fill.kind==4?(int)S[s].fill.c[0]+1:0:n->im;mapsegs(ts+s);curst=s;layer(n,ts+s,own?(Paint*)&S[s].fill:&n->fill,im,op,im?hh:n->h,im||!hist?0:hist+65*s);curst=0;}
  for(Ink*w=ink;w&&!failed;w=w->next)if(w->s.n){mapsegs(&w->s);layer(n,&w->s,&w->p,0,op,n->h,0);}
  if(pen&&!failed)lettered(n,tmp,c,lh,base,op,0);if(dc&&!failed)bars(n,tmp,c,lh,base,op,1);
}
static float inner_(Node*n,float room);static void boxpen(Node*n,Segs*k);static void outline(Node*n,float in,Segs*g);static void insets(Node*n,Segs*h,float op,float z);
static void emit_(Node*n,float op){
  int x0=rnd(n->x),y0=rnd(n->y),x1=rnd(n->x+n->w),y1=rnd(n->y+n->h);
  if(n->type==T_TEXT)for(int i=0;i<n->ns;i++){Paint*p=i?&n->sty[i].fill:&n->fill;if(!p->kind){p->kind=p->n=1;p->c[0]=0;}}
  if(n->type==T_TEXT){text_op(n,op);return;}
  if(n->out)path_op(n,op);else if(CT)boxed(n,op);if(n->out||CT){if(!n->clip)for(Node*c=n->first;c;c=c->next)emit(c,op);return;}
  float r=MIN(n->r,MIN(x1-x0,y1-y0)/2.f),E=0;if(x1>x0&&y1>y0){int bw=x1-x0,bh=y1-y0,from=nop;struct Corner*ct=0;
    if(bw<=8192&&bh<=8192&&(n->corner||n->smooth>0||n->rr[0]!=n->rr[1]||n->rr[0]!=n->rr[2]||n->rr[0]!=n->rr[3])&&n->rr[0]+n->rr[1]+n->rr[2]+n->rr[3]>0){ct=corners(n,bw,bh,0,&E);r=E;}if(failed)return;
    int ins=0;for(Shade*q=n->sh;q;q=q->next){if(q->in){ins=1;continue;}n->shy=q->y;n->shb=q->b;n->shc=q->c;
    if(n->shc>>24&&ct){Op*o=newop(O_SHADOW,n);float sg=MAX(n->shb/2,.5f);int z=icl(sg*2.6f),g=rnd(n->shy);o->x0=x0-z;o->y0=y0-z+g;o->x1=x1+z;o->y1=y1+z+g;o->solid=scale8(premul(n->shc),(u32)rnd(op*255));o->yinv=o->xinv=1;o->ct=ct;o->r=E;o->sw=z;o->gy=g;odd_shadow(o,bw,bh,(int)E,sg);if(failed)return;bounds(o,o->x0,o->y0,o->x1,o->y1);}
    else if(n->shc>>24){Op*o=newop(O_SHADOW,n);float sg=MAX(n->shb/2,.5f);int z=icl(sg*2.6f);int a=x0-z,b=y0-z+rnd(n->shy),c=x1+z,d=y1+z+rnd(n->shy);
      o->x0=a;o->y0=b;o->x1=c;o->y1=d;o->solid=scale8(premul(n->shc),(u32)rnd(op*255));o->yinv=o->xinv=1;
      int zw=MIN(2*z+icl(r),(c-a+1)/2),zh=MIN(2*z+icl(r),(d-b+1)/2);o->tw=zw;o->th=zh;int st=(zw+VPX+15)&~15;o->gx=st;o->r=r;o->sw=z;o->gy=rnd(n->shy);bounds(o,a,b,c,d);
      float hw=o->cx=(x1-x0)/2.f,hh=o->cy=(y1-y0)/2.f;o->rx=sg;for(Op*q=MAX(ops,o-64);q<o&&!o->tab;q++)if(q->t==O_SHADOW&&!q->ct&&q->cx==hw&&q->cy==hh&&q->r==r&&q->rx==sg)o->tab=q->tab; // twin boxes share it
      if(o->tab||o>=ops+nop)continue;u8*t=o->tab=alloc(st*zh+64);if(failed)return;zero(t,st*zh);
      float k=.70710678f/sg,*row=alloc(12*(zw+32)),*flat=row+zw+32,*bent=flat+zw+32;int have=0;if(failed)return;
      for(int y=0;y<zh;y++){float py=y+.5f-z-hh;zero(row,4*zw);float lo=MAX(-hh,py-3*sg),hi=MIN(hh,py+3*sg);if(hi>lo){int ns=8;float dy=(hi-lo)/ns;
          for(int s=0;s<ns;s++){float yy=lo+(s+.5f)*dy,t2=(yy-py)/sg;float g2=0;{float v=-.5f*t2*t2;float q=1+v/256;q*=q;q*=q;q*=q;q*=q;q*=q;q*=q;q*=q;q*=q;g2=q;}
            float wt=g2*dy*.39894228f/sg,ay=yy<0?-yy:yy,in=ay-(hh-r),cw=hw;if(in>0)cw=hw-r+sq(MAX(0,r*r-in*in));
            KC(shadow)(row,cw==hw?flat:bent,.5f-z-hw,cw,cw==hw&&have?0:k,wt*.5f,zw);have|=cw==hw;}}
        for(int x=0;x<zw;x++)t[y*st+x]=(u8)(MIN(row[x],1.f)*255+.5f);}}}
    if(n->bl>0){Op*o=newop(O_BLUR,n);o->x0=x0;o->y0=y0;o->x1=x1;o->y1=y1;float e=r;o->ct=ct?ct:r>0&&bw<=8192&&bh<=8192?corners(n,bw,bh,0,&e):0;o->r=e;o->rx=n->bl;o->ry=n->sat;o->from=from;o->solid=(u32)rnd(op*255);if(failed)return;bounds(o,x0,y0,x1,y1);}
    if(n->fill.kind){Op*o=newop(O_RECT,n);o->x0=x0;o->y0=y0;o->x1=x1;o->y1=y1;o->r=r;o->ct=ct;setpaint(o,&n->fill,op,x0,y0,x1-x0,y1-y0);bounds(o,x0,y0,x1,y1);}
    if(n->im){Op*o=newop(O_RECT,n);o->x0=x0;o->y0=y0;o->x1=x1;o->y1=y1;o->r=r;o->ct=ct;setimg(o,n->im-1,n,op,x0,y0,x1-x0,y1-y0);if(failed)return;bounds(o,x0,y0,x1,y1);}
    if(ins){Node t=*n;t.x=x0;t.y=y0;t.w=bw;t.h=bh;Segs h={0};outline(&t,inner_(n,MIN(bw,bh)/2.f),&h);insets(n,&h,op,1);if(failed)return;}
    if(n->clip&&n->first){Clip*k=alloc(sizeof(Clip)),*up=curclip;if(failed)return;zero(k,sizeof*k);k->row=alloc(W+128);if(failed)return;k->q.t=O_RECT;k->q.x0=x0;k->q.y0=y0;k->q.x1=x1;k->q.y1=y1;float e;k->q.ct=ct?ct:r>0&&bw<=8192&&bh<=8192?corners(n,bw,bh,0,&e):0;if(failed)return;
      k->up=up;k->y=-1;for(int i=0;i<4;i++)k->r=MAX(k->r,(int)MIN(n->rr[i]*1.6f+2,(float)bh));k->x0=MAX(x0,up?up->x0:0);k->y0=MAX(y0,up?up->y0:0);k->x1=MIN(x1,up?up->x1:W);k->y1=MIN(y1,up?up->y1:H);curclip=k;for(Node*c=n->first;c&&!failed;c=c->next)emit(c,op);curclip=up;if(failed)return;} // the border goes on top of clipped children
    if(n->sw>0&&n->str.kind&&n->pen){Node t=*n;t.x=x0;t.y=y0;t.w=bw;t.h=bh;Segs k={0};boxpen(&t,&k);if(!failed)layer(n,&k,&n->str,0,op,n->h,0);if(failed)return;}
    else if(n->sw>0&&n->str.kind){Op*o=newop(O_RING,n);o->x0=x0;o->y0=y0;o->x1=x1;o->y1=y1;o->r=r;o->sw=MIN(n->sw,MIN(x1-x0,y1-y0)/2.f);setpaint(o,&n->str,op,x0,y0,x1-x0,y1-y0);o->opaque=0;if(ct){float e;o->ct=corners(n,bw,bh,o->sw,&e);o->r=e;if(failed)return;}bounds(o,x0,y0,x1,y1);}}
  if(n->clip)return;
  for(Node*c=n->first;c;c=c->next)emit(c,op);
}
static void hide(Node*n,int id){n->tf=id;for(Node*c=n->first;c;c=c->next)hide(c,id);}
static void emit(Node*n,float op){
  op*=n->op;if(failed||op<=0)return;if(!n->xf&&!CT){emit_(n,op);return;}
  Xf x,*up=CT;float was=fine;if(n->xf){if(!xenter(n,&x)){hide(n,++xfn);return;}if(!up&&same_xf(&x)){emit_(n,op);return;}CT=&x;float a,b;zooms(n,&a,&b);fine=CLAMP(MAX(a,b),.05f,64);}
  emit_(n,op);float w=n->type==T_TEXT?MAX(n->w,n->shx):n->w,*b=n->sb;b[0]=b[1]=1e9f;b[2]=b[3]=-1e9f;for(int k=0;k<4;k++){float X,Y;mapto(CT->m,n->x+(k&1)*w,n->y+(k>>1)*n->h,&X,&Y);b[0]=MIN(b[0],X);b[1]=MIN(b[1],Y);b[2]=MAX(b[2],X);b[3]=MAX(b[3],Y);}n->tf=CT->id;CT=up;fine=was;
}
// SVG path data -> segments; strokes become same-orientation quads and discs, merged by the winding sum
static void disc(Segs*o,float x,float y,float r){int n=CLAMP((int)(4+r*2.5f*fine),8,48);for(int i=0;i<=n;i++){float a=2*PI*i/n,X=x+r*fcos(a),Y=y+r*fsin(a);if(i)seg(o,X,Y);else{o->x=X;o->y=Y;}}}
static void polygon(Node*n,Segs*g){ // stretched to its box; r rounds the points
  int m=n->sides*(n->inner>0?2:1);float X[128],Y[128],a=1e9,b=1e9,c=-1e9,d=-1e9;for(int i=0;i<m;i++){float t=2*PI*i/m,r=n->inner>0&&i&1?n->inner:1;X[i]=r*fsin(t);Y[i]=-r*fcos(t);a=MIN(a,X[i]);c=MAX(c,X[i]);b=MIN(b,Y[i]);d=MAX(d,Y[i]);}
  for(int i=0;i<m;i++){X[i]=n->x+(X[i]-a)/(c-a)*n->w;Y[i]=n->y+(Y[i]-b)/(d-b)*n->h;}
  float fx=0,fy=0;for(int i=0;i<m;i++){int p=(i+m-1)%m,q=(i+1)%m;float ux=X[p]-X[i],uy=Y[p]-Y[i],vx=X[q]-X[i],vy=Y[q]-Y[i],lu=sq(ux*ux+uy*uy),lv=sq(vx*vx+vy*vy);if(lu<1e-3f||lv<1e-3f)return;ux/=lu;uy/=lu;vx/=lv;vy/=lv;
    float co=CLAMP(ux*vx+uy*vy,-.9999f,.9999f),th=sq((1+co)/(1-co)),t=MIN(n->rr[0]*th,MIN(lu,lv)/2),R=t/th;float sx=X[i]+ux*t,sy=Y[i]+uy*t,ex=X[i]+vx*t,ey=Y[i]+vy*t; // tangent points; th = 1/tan(half angle)
    if(i)seg(g,sx,sy);else{g->x=fx=sx;g->y=fy=sy;}
    if(t>.01f){float ph=PI/4-.25f*fatan2(sq(1-co*co),co),k=4.f/3*R*fsin(ph)/fcos(ph);cubic(g,sx-ux*k,sy-uy*k,ex-vx*k,ey-vy*k,ex,ey);}}
  seg(g,fx,fy);
}
static void soft_shadow(Node*n,Segs*g,float op,float a,float b,float c,float d,float sg,int dy,int inv);
static void radii(Node*n,float w,float h,float*r,float*room);
enum{C_ROUND,C_SQUIRCLE,C_BEVEL,C_SCOOP,C_NOTCH};static void contour(Segs*g,int kind,float r,float sm,float room);
SMALL
static void outline(Node*n,float in,Segs*g){ // the box as one closed line, clockwise, moved inwards by `in` (or outwards, below 0)
  float r[4],room[4];radii(n,n->w,n->h,r,room);float x=n->x,y=n->y,w=n->w,h=n->h;int par=n->corner<=C_SQUIRCLE,first=1;if(par){x+=in;y+=in;w-=2*in;h-=2*in;}if(w<=0||h<=0)return;
  Segs o={0};for(int i=0;i<4&&!failed;i++){float R=par&&r[i]>0?MAX(r[i]-in,0):r[i];Segs c={0};if(R>0)contour(&c,n->corner,R,n->smooth,par?MAX(room[i]-in,R):MAX(room[i],R));int k=R>0?c.n:0;
    for(int j=0;j<=k;j++){int q=i&1?k-j:j;float u=q?c.s[q-1].x1:k?c.s[0].x0:0,v=q?c.s[q-1].y1:k?c.s[0].y0:0,X=i==1||i==2?x+w-u:x+u,Y=i>1?y+h-v:y+v;if(first){o.x=X;o.y=Y;first=0;}else if(X!=o.x||Y!=o.y)seg(&o,X,Y);}}
  if(failed||!o.n)return;if(o.x!=o.s[0].x0||o.y!=o.s[0].y0)seg(&o,o.s[0].x0,o.s[0].y0);if(failed)return;
  if(in!=0&&!par){Seg*q=alloc(o.n*sizeof(Seg));if(failed)return;for(int i=0;i<o.n;i++){Seg a=o.s[i?i-1:o.n-1],b=o.s[i];float ax=a.x1-a.x0,ay=a.y1-a.y0,bx=b.x1-b.x0,by=b.y1-b.y0,l=sq(ax*ax+ay*ay),m=sq(bx*bx+by*by);float nx=-ay/l,ny=ax/l,mx=-by/m,my=bx/m,k=in/MAX(1+nx*mx+ny*my,.2f);q[i].x0=b.x0+(nx+mx)*k;q[i].y0=b.y0+(ny+my)*k;}
    for(int i=0;i<o.n;i++){q[i].x1=q[(i+1)%o.n].x0;q[i].y1=q[(i+1)%o.n].y0;}o.s=q;}
  if(in>0){g->x=o.s[0].x0;g->y=o.s[0].y0;for(int i=o.n-1;i>=0;i--)seg(g,o.s[i].x0,o.s[i].y0);}else*g=o; // backwards: a hole
}
static void extent(const Segs*o,float*b){b[0]=b[1]=1e9f;b[2]=b[3]=-1e9f;for(int i=0;i<o->n;i++){Seg*s=o->s+i;b[0]=MIN(b[0],MIN(s->x0,s->x1));b[2]=MAX(b[2],MAX(s->x0,s->x1));b[1]=MIN(b[1],MIN(s->y0,s->y1));b[3]=MAX(b[3],MAX(s->y0,s->y1));}}
static void ibounds(Op*q,const float*b){bounds(q,ifl(MAX(b[0],-1e6f)),ifl(MAX(b[1],-1e6f)),icl(MIN(b[2],1e6f))+1,icl(MIN(b[3],1e6f))+1);}
static Clip*mask(Segs*o,int inv){ // clips to any outline, or (inv) to everything outside it
  Clip*k=alloc(sizeof(Clip)),*up=curclip;if(failed)return up;zero(k,sizeof*k);k->row=alloc(W+128);float b[4];extent(o,b);if(failed)return up;k->up=up;k->y=-1;k->inv=inv;
  int x0=CLAMP(ifl(MAX(b[0],-1e6f)),0,W),y0=CLAMP(ifl(MAX(b[1],-1e6f)),0,H),x1=CLAMP(icl(MIN(b[2],1e6f)),x0,W),y1=CLAMP(icl(MIN(b[3],1e6f)),y0,H);if(up&&!inv){x0=MAX(x0,up->x0);y0=MAX(y0,up->y0);x1=MAX(MIN(x1,up->x1),x0);y1=MAX(MIN(y1,up->y1),y0);}
  int w=x1-x0,h=y1-y0,st=(w+15)&~15;k->q.x0=x0;k->q.y0=y0;k->q.x1=x1;k->q.y1=y1;k->mst=st;k->m=alloc((u32)st*h+64);u32 save=ap;float*A=alloc((st+16)*32*4);if(failed)return up;
  for(int y=0;y<h&&w;y+=32){int e=MIN(32,h-y);zero(A,(st+16)*e*4);for(int i=0;i<o->n;i++){Seg s=o->s[i];aline(A,st+16,e,w,s.x0-x0,s.y0-y0-y,s.x1-x0,s.y1-y0-y,0,0);}for(int r=0;r<e;r++)accum(A+r*(st+16),k->m+(long)(y+r)*st,st);}
  ap=save;if(inv){k->x0=up?up->x0:0;k->y0=up?up->y0:0;k->x1=up?up->x1:W;k->y1=up?up->y1:H;}else{k->x0=x0;k->y0=y0;k->x1=x1;k->y1=y1;}return k;
}
static void layer(Node*n,Segs*o,Paint*pt,int im,float op,float h,u32*hist){ // one outline filled with one paint
  if(!o->n||failed)return;float b[4];extent(o,b);
  Op*q=newop(O_PATH,n);q->sg=o->s;q->nsg=o->n;if(im)setimg(q,im-1,n,op,n->x,n->y,n->w,h);else setpaint(q,pt,op,n->x,n->y,n->w,h);if(failed)return;q->opaque=0;q->hist=hist;int was=nop;ibounds(q,b);if(nop<was)return;
  // bucket segments per band
  int nb=(H+BH-1)>>BL;q->bk=alloc((nb+1)*4);if(failed)return;zero(q->bk,(nb+1)*4);
  #define BR int b0=MAX(0,ifl(MIN(MIN(s->y0,s->y1),1e6f)))>>BL,b1=MIN(H-1,ifl(CLAMP(MAX(s->y0,s->y1),-1e6f,1e6f)))>>BL;if(MAX(s->y0,s->y1)<0||MIN(s->y0,s->y1)>=H)continue;
  for(int i=0;i<o->n;i++){Seg*s=o->s+i;BR for(int z=b0;z<=b1;z++)q->bk[z+1]++;}
  for(int i=0;i<nb;i++)q->bk[i+1]+=q->bk[i];q->bi=alloc(q->bk[nb]*4+4);int*at=alloc(nb*4+4);if(failed)return;cpy(at,q->bk,nb*4);
  for(int i=0;i<o->n;i++){Seg*s=o->s+i;BR for(int z=b0;z<=b1;z++)q->bi[at[z]++]=i;}
}
// ---------- pens: dashes, ends, corners, tips and a width that changes. Every piece is an outline that turns clockwise, so that they merge ----------
typedef struct{Seg*s;float*at;int m,shut,cap,join,nt;const float*tap;float len,r;Segs*o;}Nib; // a line of m pieces; at: how far along each one starts
static int shut(const Seg*s,int m){float dx=s[m-1].x1-s[0].x0,dy=s[m-1].y1-s[0].y0;return dx*dx+dy*dy<1e-4f;}
static float half(Nib*b,float t){ // half of the width at that length
  if(!b->nt)return b->r;while(t>b->len)t-=b->len;t=CLAMP(t/b->len,0,1)*(b->nt-1);int i=MIN((int)t,b->nt-2);t-=i;if(b->nt>2)t=t*t*(3-2*t);return b->r*(b->tap[i]+(b->tap[i+1]-b->tap[i])*t);
}
static void quill(Segs*o,float x0,float y0,float x1,float y1,float dx,float dy,float r0,float r1){ // a straight piece; dx,dy: its direction
  o->x=x0+dy*r0;o->y=y0-dx*r0;seg(o,x1+dy*r1,y1-dx*r1);seg(o,x1-dy*r1,y1+dx*r1);seg(o,x0-dy*r0,y0+dx*r0);seg(o,x0+dy*r0,y0-dx*r0);
}
static void fan(Segs*o,float x,float y,float r,float a,float sw){ // a slice of a disc, from angle a, sw radians on
  int n=1+(int)(CLAMP(4+r*2.5f*fine,12,64)*sw/(2*PI));o->x=x;o->y=y;for(int i=0;i<=n;i++){float t=a+sw*i/n;seg(o,x+r*fcos(t),y+r*fsin(t));}seg(o,x,y);
}
static void cap_(Nib*b,float x,float y,float dx,float dy,float r){ // the end of a line that was going towards dx,dy
  if(r<=0)return;if(b->cap==CAP_ROUND)fan(b->o,x,y,r,fatan2(dy,dx)-PI/2,PI);else if(b->cap==CAP_SQUARE)quill(b->o,x,y,x+dx*r,y+dy*r,dx,dy,r,r);
}
static void dir(const Seg*s,float*x,float*y){float dx=s->x1-s->x0,dy=s->y1-s->y0,l=sq(dx*dx+dy*dy);*x=dx/l;*y=dy/l;}
static void turn(Nib*b,const Seg*p,const Seg*q,float r){ // fills the outer side of the corner between two pieces
  float ux,uy,vx,vy;dir(p,&ux,&uy);dir(q,&vx,&vy);float cr=ux*vy-uy*vx,co=ux*vx+uy*vy,x=p->x1,y=p->y1;if(r<=0||(co>0&&cr<1e-5f&&cr>-1e-5f))return;
  float z=cr>0?r:-r,ax=uy*z,ay=-ux*z,bx=vy*z,by=-vx*z;if(z<0){float t=ax;ax=bx;bx=t;t=ay;ay=by;by=t;}
  if(b->join==JOIN_ROUND&&co<.985f){float s=fatan2(ay,ax),e=fatan2(by,bx);if(e<s)e+=2*PI;fan(b->o,x,y,r,s,e-s);return;}
  Segs*o=b->o;o->x=x;o->y=y;seg(o,x+ax,y+ay);if(b->join==JOIN_MITER&&co>-.875f)seg(o,x+(ax+bx)/(1+co),y+(ay+by)/(1+co));seg(o,x+bx,y+by);seg(o,x,y); // up to 4 widths long, as in SVG
}
static int place_at(Nib*b,float t){int lo=0,hi=b->m-1;while(lo<hi){int m=(lo+hi+1)/2;if(b->at[m]<=t)lo=m;else hi=m-1;}return lo;}
static void piece(Nib*b,float f,float t,int caps){ // the line from f to t; caps: 1 at its start, 2 at its end. In a closed one t may go past the end
  if(failed)return;if(b->shut&&f>=b->len){f-=b->len;t-=b->len;}float base=0,dx,dy;int i=place_at(b,f);const Seg*s=b->s+i;dir(s,&dx,&dy);float x=s->x0+dx*(f-b->at[i]),y=s->y0+dy*(f-b->at[i]),r=half(b,f);
  if(t-f<1e-3f){if(caps){cap_(b,x,y,-dx,-dy,r);cap_(b,x,y,dx,dy,r);}return;}
  if(caps&1)cap_(b,x,y,-dx,-dy,r);
  for(int k=0;k<2*b->m+2&&!failed;k++){float e=MIN(t,base+b->at[i+1]);int n=1;if(b->nt)n+=(int)((e-f)/b->len*32*(b->nt-1));
    for(int j=1;j<=n;j++){float q=f+(e-f)*j/n,X=s->x0+dx*(q-base-b->at[i]),Y=s->y0+dy*(q-base-b->at[i]),z=half(b,q);quill(b->o,x,y,X,Y,dx,dy,r,z);x=X;y=Y;r=z;}
    int last=e>=t;if(!last&&++i==b->m){if(b->shut){i=0;base+=b->len;}else last=1;}
    if(last){if(caps&2)cap_(b,x,y,dx,dy,r);return;}
    turn(b,s,b->s+i,r);s=b->s+i;dir(s,&dx,&dy);x=s->x0;y=s->y0;f=e;}
}
static float tip(Nib*b,int kind,int back,float w,float u,float room){ // draws what ends a line, and says how much of the line it replaces
  if(!kind)return 0;int e=back?0:b->m-1;float x=back?b->s[0].x0:b->s[e].x1,y=back?b->s[0].y0:b->s[e].y1,A=2.5f*w+5*u,to=MIN(A*.8f,b->len),z=back?to:b->len-to;int i=place_at(b,z);
  float dx,dy;dir(b->s+i,&dx,&dy);dx=x-(b->s[i].x0+dx*(z-b->at[i]));dy=y-(b->s[i].y0+dy*(z-b->at[i]));float l=sq(dx*dx+dy*dy);if(l<1e-3f)return 0;dx/=l;dy/=l;Segs*o=b->o;
  if(kind==TIP_ARROW){float h=A*.48f;o->x=x-dx*A+dy*h;o->y=y-dy*A-dx*h;float sx=o->x,sy=o->y;seg(o,x,y);seg(o,x-dx*A-dy*h,y-dy*A+dx*h);seg(o,x-dx*A*.8f,y-dy*A*.8f);seg(o,sx,sy);return MIN(A*.7f,room);}
  if(kind==TIP_OPEN){float g=A*.8f,h=A*.6f;Seg q[2]={{x-dx*g+dy*h,y-dy*g-dx*h,x,y},{x,y,x-dx*g-dy*h,y-dy*g+dx*h}};l=sq(g*g+h*h);float at[3]={0,l,2*l};Nib c={q,at,2,0,b->cap,b->join,0,0,2*l,w/2,o};piece(&c,0,2*l,3);return 0;}
  if(kind==TIP_DOT)disc(o,x,y,w+2.5f*u);else{float h=1.5f*w+3*u,k=w/2;quill(o,x-dx*k,y-dy*k,x+dx*k,y+dy*k,dx,dy,h,h);}return 0;
}
static void pen(Node*n,const Seg*s,int m,float w,float u,int join,Segs*o){ // strokes one line, w wide; u: how much one unit of dash= measures
  static const Pen plain;const Pen*P=n->pen?n->pen:&plain;Nib b={.m=0,.nt=P->nt,.tap=P->tap,.r=w/2,.o=o,.cap=P->cap,.join=P->join?P->join:join,.shut=shut(s,m)};b.s=alloc(m*sizeof(Seg));b.at=alloc(m*4+4);if(failed)return;
  float x=s->x0,y=s->y0;for(int i=0;i<m;i++){float dx=s[i].x1-x,dy=s[i].y1-y,l=sq(dx*dx+dy*dy);if(!(l>2e-3f))continue;b.at[b.m]=b.len;b.s[b.m++]=(Seg){x,y,s[i].x1,s[i].y1};b.len+=l;x=s[i].x1;y=s[i].y1;}
  if(!b.m)return;b.at[b.m]=b.len;
  float d[8],per=0;int nd=P->nd,all=nd&1?2*nd:nd,zero_=0;for(int i=0;i<nd;i++){d[i]=P->dash[i]<0?2*w:P->dash[i]*u;zero_|=d[i]<=0;}for(int i=0;i<all;i++)per+=d[i%nd];if(!(per>.05f)||!(b.len/per<5000))nd=0;
  if(!b.cap)b.cap=nd&&!zero_?CAP_BUTT:CAP_ROUND; // a dash is as long as it says; a dot needs its round ends
  if(b.shut){if(!nd){piece(&b,0,b.len,0);turn(&b,b.s+b.m-1,b.s,half(&b,0));return;}
    // Dashes fit a whole number of times between one corner and the next, and every corner falls in the middle of one
    float from=0,st=-1,first=0;for(int i=1;i<=b.m&&!failed;i++){float to=b.at[i];if(i<b.m){float ux,uy,vx,vy;dir(b.s+i-1,&ux,&uy);dir(b.s+i,&vx,&vy);if(ux*vx+uy*vy>.87f||to-from<per||b.len-to<per)continue;}
      int N=MAX(1,rnd((to-from)/per));float k=(to-from)/(N*per);for(int j=0;j<N&&!failed;j++){float p=from+(to-from)*j/N,e=p+d[0]*k/2;if(st<0)first=e;else piece(&b,st,e,3);p=e;for(int q=1;q<all;q++){float v=d[q%nd]*k;if(!(q&1))piece(&b,p,p+v,3);p+=v;}st=p;}from=to;}
    piece(&b,st,b.len+first,3);return;}
  float z=b.len,a=0;if(P->tail)a=tip(&b,P->tail,1,w,u,z);if(P->tip)z-=tip(&b,P->tip,0,w,u,z);if(z<=a)return;int ca=P->tail==TIP_ARROW?0:1,cz=P->tip==TIP_ARROW?0:2;
  if(!nd){piece(&b,a,z,ca|cz);return;}
  int N=rnd((z-a-d[0])/per);float k=N>0?(z-a)/(N*per+d[0]):1,p=a;if(N<1)N=0; // it starts and ends with a whole dash
  for(int j=0;j<=N&&!failed;j++){int last=N&&j==N;for(int q=0;q<(last?1:all);q++){float v=d[q%nd]*k,e=MIN(p+v,z);if(!(q&1)&&(last||p<z))piece(&b,MIN(p,z),e,(p<=a?ca:1)|(e>=z-.01f?cz:2));p+=v;}}
}
static void pens(Node*n,const Segs*g,const int*st,int ns,float w,float u,int join,Segs*o){ // every line of an outline; st: where each starts, or 0: each ends where it comes back to its start
  if(st){for(int i=0;i<ns&&!failed;i++){int a=st[i],e=i+1<ns?st[i+1]:g->n;if(a<e)pen(n,g->s+a,e-a,w,u,join,o);}return;}
  for(int a=0;a<g->n&&!failed;){int e=a+1;while(e<g->n&&(g->s[e-1].x1!=g->s[a].x0||g->s[e-1].y1!=g->s[a].y0)&&g->s[e].x0==g->s[e-1].x1&&g->s[e].y0==g->s[e-1].y1)e++;pen(n,g->s+a,e-a,w,u,join,o);a=e;}
}
static float inner_(Node*n,float room){int s=n->pen?n->pen->side:0;return n->sw<=0||!n->str.kind||s==SIDE_OUT?0:MIN(s==SIDE_CENTER?n->sw/2:n->sw,room);} // how far into its box a border goes
static void boxpen(Node*n,Segs*k){ // the border of a box, when it is not the plain one
  if(n->sw<=0||!n->str.kind)return;int s=n->pen->side,st=0;float w=n->sw;if(s<SIDE_CENTER)w=MIN(w,MIN(n->w,n->h)/2);Segs c={0};outline(n,s==SIDE_OUT?-w/2:s==SIDE_CENTER?0:w/2,&c);if(!failed&&c.n)pens(n,&c,&st,1,w,1,JOIN_MITER,k);
}
static void lettered(Node*n,const TL*l,int c,float lh,float base,float op,int under){ // the line around letters: outside goes under them, the other two over
  int sd=n->pen&&n->pen->side?n->pen->side:SIDE_OUT;if(under?sd==SIDE_IN:sd==SIDE_OUT)return;const Sty*S=n->sty;GL*gl=n->gl;float size=n->efs,top=0;Segs g={0},k={0};u32 at;
  int solid=op>=1;for(int s=0;s<n->ns;s++){const Paint*p=S[s].own?&S[s].fill:&n->fill;if(p->kind<4&&(S[s].own||!n->im))for(int i=0;i<p->n;i++)solid&=p->c[i]>>24==255;}
  for(int i=0;i<c;i++){const TL*t=l+i;float ly=n->y+top*lh+base*t->k;top+=t->k;if(t->b<=t->a)continue;int rt=gl[t->a].fl>>5&1,m=t->b-t->a,*vo=0;float x=startx(n,t,rt);if(n->rtl||lvls(gl+t->a,m))vo=visual(gl+t->a,m,rt);
    for(int z=0;z<m;z++){if(failed)return;GL*q=gl+t->a+(vo?vo[z]:z);Font*F=fonts+q->f;float v=EM(q),px=x+q->dx*v,py=ly-q->dy*v;if(!CT){px=ifl(px*4+.5f)/4.f;py=rnd(ly)-rnd(q->dy*v);} // where the drawn letter really is
      if(q->g&&!(q->fl&1)&&!tints(F,q->g,&at)){use(F);gparts=64;glyph_segs(F,q->g,v,px,py,&g,0);}x+=q->adv*v+(q->fl&4?0:S[q->st].ls);}}
  if(!g.n||failed)return;int body=under&&solid&&!(n->pen&&n->pen->nd);if(under&&sd==SIDE_CENTER&&!body)return;
  if(body){float A=0;for(int i=0;i<g.n;i++){Seg*q=g.s+i;A+=(q->x0-n->x)*(q->y1-n->y)-(q->x1-n->x)*(q->y0-n->y);}for(int i=0;i<g.n;i++){Seg q=g.s[i];if(A<0)q=(Seg){q.x1,q.y1,q.x0,q.y0};k.x=q.x0;k.y=q.y0;seg(&k,q.x1,q.y1);}} // the whole letter in the colour of the line, below: contrast is then measured against it
  if(!(under&&sd==SIDE_CENTER))pens(n,&g,0,0,sd==SIDE_CENTER?n->sw:2*n->sw,1,JOIN_ROUND,&k);if(CT&&!failed){mapsegs(&g);mapsegs(&k);}if(failed||!g.n)return;
  Clip*up=curclip;if(sd==SIDE_IN||(under&&!solid))curclip=mask(&g,under);if(!failed)layer(n,&k,&n->str,0,op,n->tk*lh,0);curclip=up;
}
static Segs moved(Node*n,Segs*s,float*U,float*V){ // the outline of a shadow
  *U=0;*V=n->shy;if(CT){float cx=n->x+n->w/2,cy=n->y+n->h/2,X,Y;mapto(CT->m,cx,cy,&X,&Y);mapto(CT->m,cx,cy+n->shy,U,V);*U-=X;*V-=Y;}
  Segs m={0};m.n=s->n;m.s=alloc(s->n*sizeof(Seg));if(failed)return m;for(int i=0;i<s->n;i++){Seg t=s->s[i];m.s[i]=(Seg){t.x0+*U,t.y0+*V,t.x1+*U,t.y1+*V};}return m;
}
static void insets(Node*n,Segs*h,float op,float z){ // shadows that fall inwards from the outline h
  if(!h->n||failed)return;float b[4],U,V;extent(h,b);Clip*up=curclip;curclip=mask(h,0);
  for(Shade*q=n->sh;q&&!failed;q=q->next){if(!q->in||!(q->c>>24))continue;n->shy=q->y;n->shb=q->b;n->shc=q->c;Segs m=moved(n,h,&U,&V);if(!failed)soft_shadow(n,&m,op,b[0],b[1],b[2],b[3],MAX(n->shb/2*z,.5f),0,1);}curclip=up;
}
static void layers(Node*n,Segs*f,Segs*k,float op,int box){ // everything an element made of outlines shows: f its body, k its border
  int from=nop;float b[4],z=1;if(CT){if(f->n)mapsegs(f);if(k->n)mapsegs(k);float j[4];jac(CT->m,n->x+n->w/2,n->y+n->h/2,j);z=j[0]*j[3]-j[1]*j[2];z=CLAMP(sq(z<0?-z:z),.01f,64);}if(failed)return;
  Segs*s=box||n->fill.kind||n->im?f:k;
  for(Shade*q=n->sh;q;q=q->next){if(q->in||!(q->c>>24)||!s->n)continue;n->shy=q->y;n->shb=q->b;n->shc=q->c;extent(s,b);if(!CT)soft_shadow(n,s,op,b[0],b[1],b[2],b[3],MAX(n->shb/2,.5f),rnd(n->shy),0);
    else{float U,V;Segs m=moved(n,s,&U,&V);if(failed)return;
      Clip*up=curclip;if(box){curclip=mask(f,1);}if(failed)return;soft_shadow(n,&m,op,b[0]+U,b[1]+V,b[2]+U,b[3]+V,MAX(n->shb/2*z,.5f),0,0);curclip=up;}if(failed)return;} // like CSS, never seen through its own box
  if(n->bl>0&&f->n){Clip*up=curclip;curclip=mask(f,0);if(failed)return;Op*o=newop(O_BLUR,n);extent(f,b);o->rx=MIN(n->bl*z,250);o->ry=n->sat;o->from=from;o->solid=(u32)rnd(op*255);ibounds(o,b);curclip=up;}
  if(n->fill.kind)layer(n,f,&n->fill,0,op,n->h,0);if(n->im)layer(n,f,0,n->im,op,n->h,0);
  int ins=0;for(Shade*q=n->sh;q;q=q->next)ins|=q->in;if(ins&&f->n&&s==f){Segs h=*f;if(box&&k->n){h=(Segs){0};outline(n,inner_(n,MIN(n->w,n->h)/2),&h);if(CT&&!failed)mapsegs(&h);}insets(n,&h,op,z);}
  if(n->clip&&n->first){if(!f->n)return;Clip*up=curclip;curclip=mask(f,0);for(Node*c=n->first;c&&!failed;c=c->next)emit(c,op);curclip=up;} // the border goes on top of clipped children
  Clip*up=curclip;if(n->pen&&n->pen->cut&&k->n){if(CT)mapsegs(n->pen->cut);if(failed)return;curclip=mask(n->pen->cut,n->pen->side==SIDE_OUT);}
  layer(n,k,&n->str,0,op,n->h,0);curclip=up;
}
static void boxed(Node*n,float op){ // a box under a transform
  Segs f={0},k={0};outline(n,0,&f);if(n->pen&&f.n)boxpen(n,&k);else if(n->sw>0&&n->str.kind&&f.n){for(int i=0;i<f.n;i++){k.x=f.s[i].x0;k.y=f.s[i].y0;seg(&k,f.s[i].x1,f.s[i].y1);}float s=MIN(n->sw,MIN(n->w,n->h)/2);outline(n,s,&k);}if(!failed)layers(n,&f,&k,op,1);
}
static void sweep(Segs*g,float cx,float cy,float rx,float ry,float a,float s,int go){ // from angle a, s degrees on, clockwise from the top; go: 0 starts there, 1 goes there first
  int m=CLAMP((int)((s<0?-s:s)/180*PI*sq(MAX(rx,ry)*fine)*2)+2,2,400);for(int i=0;i<=m;i++){float t=(a+s*i/m)*(PI/180),X=cx+rx*fsin(t),Y=cy-ry*fcos(t);if(i||go)seg(g,X,Y);else{g->x=X;g->y=Y;}}
}
static int arc(Node*n,Segs*g,int*starts){ // with a fill, a slice (or part of a ring: inner=); else only the line, inside the box as the border of a circle. Returns how many outlines
  int full,body=n->fill.kind||n->im||n->bl>0||n->clip||n->inner>0;float a=n->a0-360*(float)ifl(n->a0/360),s=n->a1-n->a0,rx=n->w/2,ry=n->h/2,cx=n->x+rx,cy=n->y+ry,R=MIN(rx,ry);if(s<0)s-=360*(float)ifl(s/360);if(s<=0||R<=0)return 0;full=s>=359.99f;if(full)s=360;starts[0]=0;
  if(!body){int sd=n->pen?n->pen->side:0;float in=n->sw/2;if(sd<SIDE_CENTER){n->sw=MIN(n->sw,R);in=n->sw/2;}else in=sd==SIDE_OUT?-in:0;rx-=in;ry-=in;sweep(g,cx,cy,rx,ry,a,s,0);return 1;}
  if(full){sweep(g,cx,cy,rx,ry,a,s,0);if(n->inner<=0)return 1;starts[1]=g->n;sweep(g,cx,cy,rx*n->inner,ry*n->inner,a+s,-s,0);return 2;}
  sweep(g,cx,cy,rx,ry,a,s,0);float X=g->n?g->s[0].x0:0,Y=g->n?g->s[0].y0:0;if(n->inner>0)sweep(g,cx,cy,rx*n->inner,ry*n->inner,a+s,-s,1);else seg(g,cx,cy);seg(g,X,Y);return 1;
}
static int dry; // only look for errors
static void path_op(Node*n,float op){
  const char*p=n->s,*e=p?p+n->sl:p;Segs g={0};float k=n->w/n->vb,ky=n->vbh>0?n->h/n->vbh:k,ox=n->x,oy=n->y,x=0,y=0,sx=0,sy=0,lx=0,ly=0;char c=0,pc=0;
  int starts[1024],ns=0;
  #define SK while(p<e&&(*p==' '||*p==','))p++;
  #define N(v) float v;{SK const char*q_=p;v=num(&p,e);if(p==q_){err(n->line,"bad path data",0,0);return;}}
  #define PX(v) (ox+(v)*k)
  #define PY(v) (oy+(v)*ky)
  if(n->sides==1)ns=arc(n,&g,starts);
  else if(n->sides){starts[ns++]=0;polygon(n,&g);}
  else for(;;){SK if(p>=e||failed)break;char d=*p;if((d>='a'&&d<='z')||(d>='A'&&d<='Z')){c=d;p++;}else if(!c){err(n->line,"bad path data",0,0);return;}
    int rel=c>='a';char C=rel?c-32:c;float bx=rel?x:0,by=rel?y:0;
    if(C=='M'){N(a)N(b)x=bx+a;y=by+b;sx=x;sy=y;g.x=PX(x);g.y=PY(y);if(ns<1024)starts[ns++]=g.n;c=rel?'l':'L';}
    else if(C=='L'){N(a)N(b)x=bx+a;y=by+b;seg(&g,PX(x),PY(y));}
    else if(C=='H'){N(a)x=bx+a;seg(&g,PX(x),PY(y));}
    else if(C=='V'){N(a)y=by+a;seg(&g,PX(x),PY(y));}
    else if(C=='C'||C=='S'){float a,b;if(C=='C'){N(a1)N(b1)a=bx+a1;b=by+b1;}else{int cont=pc=='C'||pc=='S';a=cont?2*x-lx:x;b=cont?2*y-ly:y;}N(q)N(r)N(u)N(v)lx=bx+q;ly=by+r;x=bx+u;y=by+v;cubic(&g,PX(a),PY(b),PX(lx),PY(ly),PX(x),PY(y));}
    else if(C=='Q'||C=='T'){float a,b;if(C=='Q'){N(a1)N(b1)a=bx+a1;b=by+b1;}else{int cont=pc=='Q'||pc=='T';a=cont?2*x-lx:x;b=cont?2*y-ly:y;}N(u)N(v)lx=a;ly=b;x=bx+u;y=by+v;quad(&g,PX(a),PY(b),PX(x),PY(y));}
    else if(C=='A'){N(rx)N(ry)N(ro)SK int la=p<e&&*p=='1';p++;SK int sw=p<e&&*p=='1';p++;N(u)N(v)float X=bx+u,Y=by+v,ph=ro*PI/180,cs=fcos(ph),sn=fsin(ph);if(rx<0)rx=-rx;if(ry<0)ry=-ry;
      if(rx<1e-6f||ry<1e-6f)seg(&g,PX(X),PY(Y));else if(X!=x||Y!=y){float dx=(x-X)/2,dy=(y-Y)/2,xp=cs*dx+sn*dy,yp=-sn*dx+cs*dy,l=xp*xp/(rx*rx)+yp*yp/(ry*ry);if(l>1){l=sq(l);rx*=l;ry*=l;}
        float q=(rx*rx*ry*ry-rx*rx*yp*yp-ry*ry*xp*xp)/(rx*rx*yp*yp+ry*ry*xp*xp);q=sq(MAX(q,0));if(la==sw)q=-q;float cxp=q*rx*yp/ry,cyp=-q*ry*xp/rx,cx=cs*cxp-sn*cyp+(x+X)/2,cy=sn*cxp+cs*cyp+(y+Y)/2;
        float t1=fatan2((yp-cyp)/ry,(xp-cxp)/rx),t2=fatan2((-yp-cyp)/ry,(-xp-cxp)/rx),dt=t2-t1;if(sw&&dt<0)dt+=2*PI;if(!sw&&dt>0)dt-=2*PI;float R=MAX(rx,ry)*k*fine;int m=CLAMP((int)((dt<0?-dt:dt)*sq(R)*1.1f)+2,2,200);
        for(int i=1;i<m;i++){float t=t1+dt*i/m,a=rx*fcos(t),b=ry*fsin(t);seg(&g,PX(cx+cs*a-sn*b),PY(cy+sn*a+cs*b));}seg(&g,PX(X),PY(Y));}x=X;y=Y;}
    else if(C=='Z'){if(g.x!=PX(sx)||g.y!=PY(sy))seg(&g,PX(sx),PY(sy));x=sx;y=sy;c=0;}
    else{err(n->line,"bad path command",&c,1);return;}
    pc=C;}
  if(failed||dry||!g.n)return;Segs f={0},o={0};int kids_=n->clip&&n->first;
  if(n->fill.kind||n->im||kids_||n->bl>0)for(int i=0;i<ns;i++){int a=starts[i],b=i+1<ns?starts[i+1]:g.n;if(a==b)continue;for(int j=a;j<b;j++){f.x=g.s[j].x0;f.y=g.s[j].y0;seg(&f,g.s[j].x1,g.s[j].y1);}if(f.x!=g.s[a].x0||f.y!=g.s[a].y0)seg(&f,g.s[a].x0,g.s[a].y0);}
  if(n->sw>0&&n->str.kind&&n->pen){float u=n->sides?1:k,w=n->sw*u;int sd=n->pen->side,cut=(sd==SIDE_IN||sd==SIDE_OUT)&&!(n->sides==1&&!(n->fill.kind||n->im||n->bl>0||n->clip||n->inner>0));
    for(int i=0;i<ns&&cut;i++){int a=starts[i],b=i+1<ns?starts[i+1]:g.n;if(a<b&&!shut(g.s+a,b-a))cut=0;} // an open line has no inside
    if(cut){Segs*c=n->pen->cut=alloc(sizeof(Segs));if(failed)return;zero(c,sizeof*c);c->s=alloc(g.n*sizeof(Seg));if(failed)return;c->n=c->cap=g.n;cpy(c->s,g.s,g.n*sizeof(Seg));}
    pens(n,&g,starts,ns,cut?2*w:w,u,JOIN_ROUND,&o);}
  else if(n->sw>0&&n->str.kind){float r=n->sides?n->sw/2:n->sw*k/2;for(int j=0;j<g.n;j++){Seg s=g.s[j];float dx=s.x1-s.x0,dy=s.y1-s.y0,l=sq(dx*dx+dy*dy);if(l<1e-5f)continue;dx*=r/l;dy*=r/l;
      o.x=s.x0+dy;o.y=s.y0-dx;seg(&o,s.x1+dy,s.y1-dx);seg(&o,s.x1-dy,s.y1+dx);seg(&o,s.x0-dy,s.y0+dx);seg(&o,s.x0+dy,s.y0-dx);
      // round join only where the direction really turns; round caps at the ends
      int cap=1;if(j+1<g.n&&g.s[j+1].x0==s.x1&&g.s[j+1].y0==s.y1){Seg t=g.s[j+1];float ex=t.x1-t.x0,ey=t.y1-t.y0,m=sq(ex*ex+ey*ey);cap=m<1e-5f||(dx*ex+dy*ey)/(r*m)<.985f;if(!cap){float c=dx*ey-dy*ex,q=(c>0?r:-r)/m,z=c>0?1:-1,ax=dy*z,ay=-dx*z,bx=ey*q,by=-ex*q;if(c<0){float t=ax;ax=bx;bx=t;t=ay;ay=by;by=t;} // small turn: fill the wedge
          o.x=s.x1;o.y=s.y1;seg(&o,s.x1+ax,s.y1+ay);seg(&o,s.x1+bx,s.y1+by);seg(&o,s.x1,s.y1);}}if(cap)disc(&o,s.x1,s.y1,r);
      if(!j||g.s[j-1].x1!=s.x0||g.s[j-1].y1!=s.y0)disc(&o,s.x0,s.y0,r);}}
  if(!failed)layers(n,&f,&o,op,0);
}

FAST
// ---------- raster ----------
static u32 srcrow[8192+64] __attribute__((aligned(64)));
static u8 cov[8192+128] __attribute__((aligned(64)));
static u8 chg[8192+2];
static float acc[BH*(8192+32)] __attribute__((aligned(64)));
static u64 acm[BH*9];
static const u32*src;static u32 scol;static int ssolid,sopaque;
static void backrow(Op*o,int y);
static void row_src(Op*o,int y){ // prepares the paint for one row
  if(o->t==O_BLUR){ssolid=0;sopaque=o->solid==255;backrow(o,y);if(!sopaque)for(int i=0;i<o->bx1-o->bx0;i++)srcrow[i]=scale8(srcrow[i],o->solid);u32*d=srcrow;src=d-o->bx0;return;}
  if(o->pj){float c[6];int n=o->bx1-o->bx0;pjrow(o->pj,o->bx0,y,c);ssolid=sopaque=0;u32*d=srcrow;src=d-o->bx0;if(o->im){Op*p=o->im->pre;KC(warp)(srcrow,p->im->px,p->im->st,p->bx1,p->by1,c,n);if(o->im->a!=255)KC(scale)(srcrow,srcrow,o->im->a,n);}else KC(proj)(srcrow,o->lut,c,n,o->p->kind==3);return;}
  if(o->im){Im*m=o->im;ssolid=0;sopaque=o->opaque;u32*d=m->px+(long)(y-o->by0)*m->st;if(m->a!=255){int n=o->bx1-o->bx0;KC(scale)(srcrow,d,m->a,n);d=srcrow;}src=d-o->bx0;return;}
  sopaque=o->opaque;if(!o->lut){ssolid=1;scol=o->solid;return;}
  u32*l=o->lut;if(o->p->kind==2&&o->xinv){ssolid=1;scol=l[(int)CLAMP(o->gc+y*o->gy,0,1023)];return;}
  ssolid=0;int a=o->bx0,n=o->bx1-a;u32*d=srcrow;
  if(o->p->kind==2){
    // Every row of a linear gradient is the previous one shifted by gy/gx pixels: build one strip, then
    // just move a pointer. (Rounding the shift to a pixel changes a colour by less than one step in 1024.)
    float g=o->gx,k=o->gy/g;if(o->hrow){src=o->hrow+rnd(o->sk+k*y)-a;return;}
    if(o->yinv||((k<0?-k:k)*(o->by1-o->by0)<8.f*n+4096)){float k0=k*o->by0,k1=k*(o->by1-1),lo=MIN(k0,k1),hi=MAX(k0,k1);int len=n+icl(hi-lo)+2;d=o->hrow=alloc(4*len+128);if(failed)return;
      float b=o->gc+(a+lo)*g;KC(lin)(d,l,b,g,len);o->sk=-lo;src=d+rnd(o->sk+k*y)-a;return;}
    float b=o->gc+y*o->gy+a*g;KC(lin)(d,l,b,g,n);}
  else{float dy=(y-o->cy)*o->ry;dy*=dy;KC(rad)(d,l,a,o->cx,o->rx,dy,n);}
  src=d-a;
}
static void span0(u32*r,int a,int b,u32 c){ // solid run with constant coverage
  if(a>=b||!c)return;if(ssolid){u32 v=c==255?scol:scale8(scol,c);if(v>>24==255)k_fill(r+a,v,b-a);else if(v)k_over(r+a,v,b-a);}
  else if(sopaque&&c==255)vcpy(r+a,src+a,4*(b-a));else k_oversrc(r+a,src+a,c,b-a);
}
static void mspan0(u32*r,int x,const u8*m,int n){if(ssolid)k_mask(r+x,scol,m,n);else k_masksrc(r+x,src+x,m,n);}
static u8 cbuf[8192+128];
static void span(u32*r,int a,int b,u32 c){
  if(!cm){span0(r,a,b,c);return;}
  while(a<b){int v=cm[a],e=a+1;if(!v||v==255){while(e<b&&cm[e]==v)e++;if(v)span0(r,a,e,c);}else{while(e<b&&cm[e]&&cm[e]!=255)e++;for(int i=a;i<e;i++)cbuf[i-a]=cm[i]*c/255;zero(cbuf+e-a,VPX);mspan0(r,a,cbuf,e-a);}a=e;}
}
static void mspan(u32*r,int x,const u8*m,int n){if(cm){KC(mulm)(cbuf,m,cm+x,0,n);zero(cbuf+n,VPX);m=cbuf;}mspan0(r,x,m,n);}
static void mclip(u32*r,int x,const u8*m,int n,int cx0){ // mask run clipped to [cx0,W)
  int s=0;if(x<cx0)s=cx0-x;if(x+n>W)n=W-x;if(s>=n)return;if(!s){mspan(r,x,m,n);return;}
  u8 t[8192+64];cpy(t,m+s,n-s);zero(t+n-s,VPX);mspan(r,x+s,t,n-s);
}
static float lum[256];
static void probe(Op*o,const u32*r,int x,const u8*m,int n){u32 was=0;int k=0;for(int i=0;i<n;i++)if(m[i]>160&&x+i>=0&&x+i<W){u32 c=r[x+i]&0xffffff;if(c!=was){was=c;float l=.2126f*lum[c&255]+.7152f*lum[c>>8&255]+.0722f*lum[c>>16];k=(int)(sq(l)*63.99f);}o->hist[k]++;o->hist[64]++;}} // neighbours are often equal; black is 0
// Left corner of a rounded box on row y: writes coverage for pixels [*from, return value) only. Left of
// that it is empty, right of it solid (or, for a ring, empty again), so the cost is the edge, not the radius.
static int corner(Op*o,int y,int ring,u8*m,int n,int*from){
  float r=o->r,cy=y<o->y0+r?o->y0+r-(y+.5f):y+.5f-(o->y1-r);cy=MAX(cy,0);float sw=o->sw;cy*=cy;
  float ou=(r+.5f)*(r+.5f)-cy,ri=r-.5f-(ring?sw:0),in=ri>0?ri*ri-cy:-1;
  int a=ou>0?ifl(r-sq(ou)-.5f):n,b=in>0?icl(r-sq(in)+.5f):n;a=CLAMP(a,0,n);b=CLAMP(b,a,n);*from=a;
  if(!ring)for(int i=a;i<b;i++){float dx=r-(i+.5f);dx=dx<0?0:dx;float c=r+.5f-sq(dx*dx+cy);c=c<0?0:c>1?1:c;m[i-a]=(u8)(c*255+.5f);}
  else for(int i=a;i<b;i++){float dx=r-(i+.5f);dx=dx<0?0:dx;float d=r+.5f-sq(dx*dx+cy);float c=d<0?0:d>1?1:d,e=d-sw;e=e<0?0:e>1?1:e;m[i-a]=(u8)((c-e)*255+.5f);}
  return b;
}
static void draw(Op*o,u32*fb,long stride,int ya,int yb,int full);
// ---------- corners of any shape ----------
// Each corner is rasterised once into a small coverage table; rows then read it from both sides.
typedef struct Corner{u8*t;int w,h;}Corner;
static void contour(Segs*g,int kind,float r,float sm,float room){ // from (0,p) to (p,0); the box lies right and below
  if(kind==C_BEVEL){g->y=r;seg(g,r,0);return;}if(kind==C_NOTCH){g->y=r;seg(g,r,r);seg(g,r,0);return;}
  if(kind==C_ROUND&&sm>0){ // circular arc with eased ends (the curvature ramps up instead of jumping), after Figma's published construction
    float p=MIN((1+sm)*r,room);sm=CLAMP(p/r-1,0,1);float arc=PI/2*(1-sm),L=fsin(arc/2)*r*1.41421356f,al=(PI/2-arc)/2,be=PI/4*sm,h=r*fsin(al/2)/fcos(al/2),c=h*fcos(be),d=c*fsin(be)/fcos(be),b=(p-L-c-d)/3,a=2*b;
    g->x=0;g->y=p;cubic(g,0,p-a,0,p-a-b,d,p-a-b-c);int n=CLAMP((int)(4+sq(r*fine)*2),4,64);for(int i=1;i<=n;i++){float t=PI/4-arc/2+arc*i/n;seg(g,r-r*fcos(t),r-r*fsin(t));}
    float x=g->x,y=g->y;cubic(g,x+c,y-d,x+b+c,y-d,p,0);return;}
  int n=CLAMP((int)(8+sq(r*fine)*3),8,96);g->x=0;g->y=r;for(int i=1;i<=n;i++){float t=PI/2*i/n,u=fcos(t),v=fsin(t);if(i==n){u=0;v=1;}u=MAX(u,0);v=MAX(v,0);if(kind==C_SQUIRCLE){u=sq(u);v=sq(v);}else if(kind==C_SCOOP){float w=u;u=1-v;v=1-w;}seg(g,r-r*u,r-r*v);}
}
static Corner corner_table(int kind,float r,float sm,float room,float sw){ // sw>0: only the border of that width
  Corner c={0};if(r<=0&&sw<=0)return c;float p=r<=0?0:kind==C_ROUND&&sm>0?MIN((1+sm)*r,MAX(room,r)):r;int m=MAX(icl(p+(kind>=C_BEVEL?sw:0)),icl(sw)),st=m+2;u32 keep;c.w=c.h=m;c.t=alloc(m*m+64);keep=ap;float*A=alloc(2*st*m*4);if(failed)return c;zero(A,2*st*m*4);
  Segs g={0};g.y=m;if(r>0){Segs q={0};contour(&q,kind,r,sm,MAX(room,r));if(failed)return c;seg(&g,0,q.s[0].y0);for(int i=0;i<q.n;i++)seg(&g,q.s[i].x1,q.s[i].y1);}else seg(&g,0,0);seg(&g,m+1,0);if(failed)return c;
  for(int i=0;i<g.n;i++)aline(A,st,m,m,g.s[i].x0,g.s[i].y0,g.s[i].x1,g.s[i].y1,0,0);
  float*B=A+st*m;if(sw>0){{int k=0;for(int i=0;i<g.n;i++){float dx=g.s[i].x1-g.s[i].x0,dy=g.s[i].y1-g.s[i].y0;if(dx*dx+dy*dy>1e-8f)g.s[k++]=g.s[i];}g.n=k;}float px=0,py=0,nx=1,ny=0;for(int i=0;i<=g.n;i++){float mx=nx,my=ny;Seg*s=g.s+MIN(i,g.n-1);if(i<g.n){float dx=s->x1-s->x0,dy=s->y1-s->y0,l=sq(dx*dx+dy*dy);mx=-dy/l;my=dx/l;}
      float k=sw/MAX(1+nx*mx+ny*my,.2f),X=(i<g.n?s->x0:s->x1)+(nx+mx)*k,Y=(i<g.n?s->y0:s->y1)+(ny+my)*k;if(!i){X=sw;Y=m;}else aline(B,st,m,m,px,py,X,Y,0,0);px=X;py=Y;nx=mx;ny=my;}}
  for(int y=0;y<m;y++){float s=0,t=0;for(int x=0;x<m;x++){s-=A[y*st+x];t-=B[y*st+x];float v=CLAMP(s,0,1)-(sw>0?CLAMP(t,0,1):0);c.t[y*m+x]=(u8)(CLAMP(v,0,1)*255+.5f);}}
  ap=keep;return c;
}
static u8 edL[8192+128],edR[8192+128],edM[8192+128];
INL int band_(Op*o,int y){float s=o->t==O_RING?o->sw:0;int a=y-o->y0,b=o->y1-1-y;a=MIN(a,b);return (int)(CLAMP(s-a,0,1)*255+.5f);} // top and bottom strip of a border
static int edge(Op*o,int y,int right,u8*m){ // coverage from the outer edge inwards, on one side; returns its width
  int ring=o->t==O_RING,yt=y-o->y0,yb=o->y1-1-y,w=ring?icl(o->sw):0,bd=ring?band_(o,y):255;Corner*T=o->ct+right,*B=o->ct+3-right;int a=yt<T->h,b=yb<B->h;if(a)w=MAX(w,T->w);if(b)w=MAX(w,B->w);if(!w)return 0;
  if(a!=b){Corner*c=a?T:B;if(c->w==w){vcpy(m,c->t+(a?yt:yb)*c->w,w);return w;}}
  for(int i=0;i<w;i++){int st=ring?MAX(bd,(int)(CLAMP(o->sw-i,0,1)*255+.5f)):255,p=a&&i<T->w?T->t[yt*T->w+i]:st,q=b&&i<B->w?B->t[yb*B->w+i]:st;m[i]=a&&b?(ring?(i<T->w&&i<B->w?MAX(p,q):i<T->w?p:q):MAX(0,p+q-255)):a?p:q;}
  return w;
}
static int whole(Op*o,int y,int lw,int rw){ // both sides meet: one mask for the full width, in edM
  int w=o->x1-o->x0,ring=o->t==O_RING,bd=ring?band_(o,y):255;if(!ring){static u8 f[8192+128];__builtin_memset(edM,255,w);cpy(edM,edL,lw);__builtin_memset(f,255,w-rw);KC(rev)(f+w-rw,edR,rw);KC(meet)(edM,edM,f,w);}else for(int i=0;i<w;i++){int j=w-1-i,p=i<lw?edL[i]:bd,q=j<rw?edR[j]:bd;edM[i]=i<lw&&j<rw?MAX(p,q):i<lw?p:q;}zero(edM+w,VPX);return w;
}
static void shaped(Op*o,u32*r,int y){
  int w=o->x1-o->x0,lw=MIN(edge(o,y,0,edL),w),rw=MIN(edge(o,y,1,edR),w);if(lw+rw>w){whole(o,y,lw,rw);mclip(r,o->x0,edM,w,0);return;}
  if(lw){zero(edL+lw,VPX);mclip(r,o->x0,edL,lw,0);}span(r,MAX(o->x0+lw,0),MIN(o->x1-rw,W),o->t==O_RING?band_(o,y):255);
  if(rw){KC(rev)(edM,edR,rw);zero(edM+rw,VPX);mclip(r,o->x1-rw,edM,rw,0);}
}
// ---------- Gaussian blur on a reduced copy ----------
static int reduce_by(float sg){int s=1;while(sg/s>=4&&s<64)s*=2;return s;}
static void gauss(float*b,int w,int h,int ch,float sg,int s){ // b is w*h*ch, already averaged down by s; edges repeat
  float v=sg*sg/(s*s)-(s>1?.25f-1.f/(12*s*s):0);if(v<.02f)return;int R=icl(sq(v)*3);R=MIN(R,14);float k[15],sum=0;for(int i=0;i<=R;i++){float t=1-i*i/(2*v)/1024;t=MAX(t,0);for(int j=0;j<10;j++)t*=t;k[i]=t;sum+=i?2*t:t;}for(int i=0;i<=R;i++)k[i]/=sum;
  int n=w*ch;u32 save=ap;float*row=alloc((n+2*R*ch+32)*4),*tmp=alloc((long)n*h*4+64);if(failed)return;
  KC(blur)(b,tmp,row,k,R,w,h,ch);
  ap=save;
}
static u32 bback[BH*(8192+64)] __attribute__((aligned(64)));static u16 bsum[(8192+64)*4] __attribute__((aligned(64)));static int quiet;
static int first_op(int a,int b,int lim);
static void backdrop(Op*o){ // draws everything under the box again, small, and blurs it
  float sg=o->rx;int s=reduce_by(sg),K=icl(sg*3),x0=MAX(o->bx0-K,0)/s,y0=MAX(o->by0-K,0)/s,x1=(MIN(o->bx1+K,W)+s-1)/s,y1=(MIN(o->by1+K,H)+s-1)/s,gw=x1-x0,gh=y1-y0;
  float*b=o->sm=alloc((long)gw*gh*16+64);if(failed)return;o->ss=s;o->gx0=x0;o->gy0=y0;o->gw=gw;o->gh=gh;int ex=MIN(x1*s,W),ey=MIN(y1*s,H),bx=x0*s,cur=-1;zero(bsum,sizeof bsum);quiet=1;
  for(int y=y0*s;y<ey;y++){int bd=y>>BL;if(bd!=cur){cur=bd;int a=bd<<BL,e=MIN(a+BH,H),f=first_op(a,e,o->from);if(f<0){zero(bback,(long)BH*S*4);f=0;}for(int i=f;i<o->from;i++)if(ops[i].bx1>bx&&ops[i].bx0<ex)draw(ops+i,bback,S,a,e,1);if(failed)return;}
    const u8*p=(const u8*)(bback+(long)(y&(BH-1))*S+bx);int m=(ex-bx)*4;typedef u16 h16 __attribute__((vector_size(32),aligned(2)));for(int i=0;i<m;i+=16){typedef u8 b16 __attribute__((vector_size(16)));b16 v;cpy(&v,p+i,16);*(h16*)(bsum+i)+=__builtin_convertvector(v,h16);}
    if((y+1)%s==0||y+1==ey){int rows=y%s+1;float*q=b+(long)(y/s-y0)*gw*4;for(int c=0;c<gw;c++){int a=c*s,e=MIN(a+s,ex-bx);u32 t[4]={0};for(int x=a;x<e;x++)for(int j=0;j<4;j++)t[j]+=bsum[x*4+j];float k=1.f/(rows*(e-a));for(int j=0;j<4;j++)q[c*4+j]=t[j]*k;}zero(bsum,m*2+32);}}
  quiet=0;gauss(b,gw,gh,4,sg,s);
  if(o->ry!=1){float z=o->ry;for(long i=0;i<(long)gw*gh;i++){float*q=b+i*4,l=.2126f*q[0]+.7152f*q[1]+.0722f*q[2];for(int j=0;j<3;j++){float v=l+(q[j]-l)*z;q[j]=CLAMP(v,0,q[3]);}}}
}
typedef float F4 __attribute__((vector_size(16)));typedef i32 I4 __attribute__((vector_size(16)));
static void backrow(Op*o,int y){ // enlarge one row, bilinear, into srcrow
  static F4 t[8192+8];int gw=o->gw,s=o->ss;float fy=(y+.5f)/s-.5f-o->gy0;fy=CLAMP(fy,0,(float)(o->gh-1));int y0=(int)fy,y1=MIN(y0+1,o->gh-1);float k=fy-y0;const float*a=o->sm+(long)y0*gw*4,*b=o->sm+(long)y1*gw*4;
  int c0=MAX(0,(o->bx0/s)-o->gx0-1);int c1=MIN(gw,o->bx1/s-o->gx0+3);if(c1>c0)KC(lerp4)((float*)(t+c0),a+c0*4,b+c0*4,k,c1-c0);t[c1]=t[c1-1];
  KC(backrow)((u8*)srcrow,(float*)t,gw,s,o->gx0,o->bx0,o->bx1);
}
// Shadow of a box with special corners: blur the real outline of a box shrunk to its smallest equal
static void odd_shadow(Op*o,int bw,int bh,int E,float sg){ // o->sw = padding z already set
  int z=(int)o->sw,w=MIN(bw,2*(E+z)+1),h=MIN(bh,2*(E+z)+1),tw=w+2*z,th=h+2*z,s=reduce_by(sg),gw=(tw+s-1)/s,gh=(th+s-1)/s;float*b=o->sm=alloc((long)gw*gh*4+64);u32 save=ap;float*ln=alloc(gw*4+64);if(failed)return;zero(b,(long)gw*gh*4);
  Op q=*o;q.t=O_RECT;q.x0=0;q.y0=0;q.x1=w;q.y1=h;float k=1.f/(255*s*s);int plain=0;
  for(int y=0;y<h;y++){int mid=y>=E&&y<h-E;if(!mid||!plain){plain=mid;int lw=MIN(edge(&q,y,0,edL),w),rw=MIN(edge(&q,y,1,edR),w);whole(&q,y,lw,rw);for(int c=0;c<gw;c++){int a=MAX(c*s-z,0),e=MIN((c+1)*s-z,w);u32 t=0;for(int x=a;x<e;x++)t+=edM[x];ln[c]=t*k;}}
    float*r=b+(long)((y+z)/s)*gw;for(int c=0;c<gw;c++)r[c]+=ln[c];}
  gauss(b,gw,gh,1,sg,s);o->tw=tw;o->th=th/2+1;o->gw=gw;o->gh=gh;o->sx0=th;o->ss=s;ap=save;
}
static u8 full_[8192*3];
static void odd_shadow_row(Op*o,u32*r,int y){
  int tw=o->tw,th=o->sx0,hh=o->y1-o->y0,yy=y-o->y0,z=(int)o->sw,s=o->ss,gw=o->gw;if(yy>th/2)yy=hh-1-yy>=th-1-th/2?th/2:th-1-(hh-1-yy);int lw=tw/2,rw=tw-lw-1;static u8 a[8192*3],b[8192*3];static float ln[8192*3];
  float fy=(yy+.5f)/s-.5f;fy=CLAMP(fy,0,(float)(o->gh-1));int y0=(int)fy,y1=MIN(y0+1,o->gh-1);const float*p=o->sm+(long)y0*gw,*q0=o->sm+(long)y1*gw;fy-=y0;for(int i=0;i<gw;i++)ln[i]=(p[i]+(q0[i]-p[i])*fy)*255;ln[gw]=ln[gw-1];
  KC(expand)(full_,ln,s,tw);
  vcpy(a,full_,lw+1);KC(rev)(b,full_+tw-rw,rw);
  int mid=a[lw];Op q=*o;q.t=O_RECT;q.x0+=z;q.x1-=z;q.y0+=z-(int)o->gy;q.y1-=z+(int)o->gy;int nl_=lw,nr_=rw;
  if(y>=q.y0&&y<q.y1){int bw=q.x1-q.x0,l=MIN(edge(&q,y,0,edL),bw),e=MIN(edge(&q,y,1,edR),bw);if(l+e>bw){whole(&q,y,l,e);for(int i=0;i<bw;i++){edL[i]=edM[i];edR[i]=edM[bw-1-i];}l=e=bw;}
    if(z+l>lw||z+e>rw){static u8 m[8192+4096];int n=o->x1-o->x0;if(l!=bw||e!=bw||l+e<=bw)whole(&q,y,l,e);else for(int i=0;i<bw;i++)edM[i]=edL[i];if(n>8192+4000)return;for(int i=0;i<n;i++){int v=i<lw?a[i]:n-1-i<rw?b[n-1-i]:mid,c=i>=z&&i<z+bw?edM[i-z]:0;m[i]=v*(255-c)/255;}zero(m+n,VPX);mclip(r,o->x0,m,n,0);return;}
    nl_=MIN(lw,z+l);nr_=MIN(rw,z+e);if(nl_>z)KC(mulm)(a+z,a+z,edL,255,nl_-z);if(nr_>z)KC(mulm)(b+z,b+z,edR,255,nr_-z);mid=0;}
  zero(a+nl_,VPX);mclip(r,o->x0,a,nl_,0);if(mid)span(r,MAX(o->x0+lw,0),MIN(o->x1-rw,W),mid);KC(rev)(edM,b,nr_);zero(edM+nr_,VPX);mclip(r,o->x1-nr_,edM,nr_,0);
}
static const u8*cliprow(Clip*c,int y){
  if(c->y==y)return c->row;c->y=y;u8*r=c->row;zero(r,W+64);Op*q=&c->q;int a=MAX(q->x0,0),b=MIN(q->x1,W);
  if(c->m){int in=y>=q->y0&&y<q->y1&&b>a;const u8*m=c->m+(long)(y-q->y0)*c->mst;if(c->inv){__builtin_memset(r,255,W);if(in)for(int i=a;i<b;i++)r[i]=~m[i-a];a=0;b=W;}else{if(!in)return r;cpy(r+a,m,b-a);}if(c->up){const u8*p=cliprow(c->up,y);KC(mulm)(r+a,r+a,p+a,0,b-a);}return r;}
  if(y<q->y0||y>=q->y1||a>=b)return r;__builtin_memset(r+a,255,b-a);
  if(q->ct){int w=q->x1-q->x0,lw=MIN(edge(q,y,0,edL),w),rw=MIN(edge(q,y,1,edR),w);if(lw+rw>w){whole(q,y,lw,rw);cpy(r+a,edM+(a-q->x0),b-a);}else{for(int i=0;i<lw;i++)if(q->x0+i>=0&&q->x0+i<W)r[q->x0+i]=edL[i];for(int i=0;i<rw;i++){int x=q->x1-1-i;if(x>=0&&x<W)r[x]=edR[i];}}}
  if(c->up){const u8*p=cliprow(c->up,y);KC(mulm)(r+a,r+a,p+a,0,b-a);}return r;
}
// Shadow of any outline: its coverage is worked out directly on the reduced grid, then blurred
static void soft_shadow(Node*n,Segs*g,float op,float a,float b,float c,float d,float sg,int dy,int inv){ // inv: of all that is outside it
  int s=reduce_by(sg),z=icl(sg*2.6f);a=MAX(a-z,-2.f*z);b=MAX(b-z,-2.f*z-dy);c=MIN(c+z,W+2.f*z);d=MIN(d+z,H+2.f*z-dy);if(a>=c||b>=d)return;
  Op*o=newop(O_SOFT,n);o->gx0=ifl(a/s);o->gy0=ifl(b/s);int gw=o->gw=icl(c/s)-o->gx0,gh=o->gh=icl(d/s)-o->gy0,st=gw+2;float is=1.f/s,*A=o->sm=alloc((long)gw*gh*4+64);u32 save=ap;float*T=alloc((long)st*gh*4+64);if(failed)return;zero(T,(long)st*gh*4);
  for(int i=0;i<g->n;i++){Seg*q=g->s+i;aline(T,st,gh,gw,q->x0*is-o->gx0,q->y0*is-o->gy0,q->x1*is-o->gx0,q->y1*is-o->gy0,0,0);}
  for(int y=0;y<gh;y++){float t=0;for(int x=0;x<gw;x++){t+=T[(long)y*st+x];float v=t<0?-t:t;v=MIN(v,1);A[(long)y*gw+x]=inv?1-v:v;}}
  gauss(A,gw,gh,1,sg,s);ap=save;o->ss=s;o->solid=scale8(premul(n->shc),(u32)rnd(op*255));o->sx0=dy;o->x0=o->gx0*s;o->y0=o->gy0*s+dy;o->x1=o->x0+gw*s;o->y1=o->y0+gh*s;bounds(o,o->x0,o->y0,o->x1,o->y1);
}
static void soft_row(Op*o,u32*r,int y){
  int s=o->ss,gw=o->gw,tw=MIN(gw*s,(int)sizeof full_-64);static float ln[8192*3];float fy=(y-o->y0+.5f)/s-.5f;fy=CLAMP(fy,0,(float)(o->gh-1));int y0=(int)fy,y1=MIN(y0+1,o->gh-1);const float*p=o->sm+(long)y0*gw,*q=o->sm+(long)y1*gw;fy-=y0;for(int i=0;i<gw;i++)ln[i]=(p[i]+(q[i]-p[i])*fy)*255;ln[gw]=ln[gw-1];
  KC(expand)(full_,ln,s,tw);int a=MAX(0,-o->x0);if(a>=tw)return;zero(full_+tw,VPX);mclip(r,o->x0+a,full_+a,tw-a,0);
}
static void radii(Node*n,float w,float h,float*r,float*room){ // scaled to fit, as CSS does
  float*q=n->rr,f=1;float sd[4]={q[0]+q[1],q[1]+q[2],q[2]+q[3],q[3]+q[0]},ln[4]={w,h,w,h};for(int i=0;i<4;i++)if(sd[i]>ln[i])f=MIN(f,ln[i]/sd[i]);for(int i=0;i<4;i++)r[i]=q[i]*f;
  for(int i=0;i<4;i++){room[i]=1e9f;for(int k=0;k<2;k++){float o=r[(i+(k?1:3))&3],l=(k?i&1:!(i&1))?h:w;room[i]=MIN(room[i],r[i]>0?l*r[i]/(r[i]+o):0);}} // smoothing may use what the neighbour leaves
}
LEAN struct Corner*corners(Node*n,int w,int h,float sw,float*ext){
  Corner*c=alloc(4*sizeof(Corner));if(failed)return c;float r[4],rm[4];radii(n,w,h,r,rm);int m=0;for(int i=0;i<4;i++){float room=rm[i];
    int same=-1;for(int j=0;j<i;j++)if(r[j]==r[i])same=j;if(same>=0&&(n->smooth<=0||(r[0]==r[1]&&r[1]==r[2]&&r[2]==r[3])))c[i]=c[same];else c[i]=corner_table(n->corner,r[i],n->smooth,room,sw);if(failed)return c;m=MAX(m,c[i].h);}
  *ext=m;return c;
}
static void draw(Op*o,u32*fb,long stride,int ya,int yb,int full){ // rows [ya,yb) into fb (row ya first)
  int a=MAX(ya,o->by0),b=MIN(yb,o->by1);if(a>=b)return;
  if(o->t==O_PATH){int bn=ya>>BL;long st=(W+31)&~15;int mw=(W/16+64)/64;
    for(int i=o->bk[bn];i<o->bk[bn+1];i++){Seg*s=o->sg+o->bi[i];aline(acc,st,yb-ya,W,s->x0,s->y0-ya,s->x1,s->y1-ya,acm,mw);}
    for(int y=ya;y<yb;y++){float*A=acc+(y-ya)*st,s=0; // from x = 0: a clipped outline may start left of its bounds
     u64*M=acm+(y-ya)*mw;u32*r=fb+(y-ya)*stride;int on=chg[y]||full;if(on){row_src(o,y);cm=o->cl?cliprow(o->cl,y):0;}
      int nb=(W+15)/16,x=0;while(x<=nb){u64 w=M[x>>6]>>(x&63);
          if(!w||!(w&1)){int nx=w?x+__builtin_ctzll(w):((x>>6)+1)<<6;nx=MIN(nx,nb+1);float c=s<0?-s:s;u32 cv=(u32)(MIN(c,1.f)*255+.5f);if(cv&&on)span(r,MAX(x*16,o->bx0),MIN(nx*16,o->bx1),cv);x=nx;continue;}
          float*q=A+x*16;float t[16];cpy(t,q,64);t[0]+=s;for(int i=0;i<16;i++)s+=q[i];if(on&&x<nb){u8 m[16+VPX];accum(t,m,16);int bx=x*16;if(bx+16>W)zero(m+(W-bx),16-(W-bx));if(o->hist&&!quiet)probe(o,r,bx,m,16);
            if(!ssolid&&(bx<o->bx0||bx+16>o->bx1)){for(int i=0;i<16;i++)if(m[i]&&bx+i>=o->bx0&&bx+i<o->bx1)r[bx+i]=blend1(r[bx+i],src[bx+i],cm?m[i]*cm[bx+i]/255:m[i]);}else mspan(r,bx,m,16);}
          zero(q,64);x++;}
      zero(M,mw*8);}
    return;}
  for(int y=a;y<b;y++){if(!chg[y]&&!full)continue;u32*r=fb+(y-ya)*stride;row_src(o,y);cm=o->cl?cliprow(o->cl,y):0;
    if(o->t==O_SOFT){soft_row(o,r,y);continue;}
    if(o->ct||o->t==O_BLUR){if(o->t==O_SHADOW)odd_shadow_row(o,r,y);else if(o->ct)shaped(o,r,y);else span(r,o->bx0,o->bx1,255);continue;}
    switch(o->t){
    case O_RECT:{float R=o->r;if(R<=0||(y>=o->y0+R&&y<o->y1-R)){span(r,o->bx0,o->bx1,255);break;}
      int n=icl(R),f,l=corner(o,y,0,cov,n,&f),c=l-f;u8*m=cov+4096+64;KC(rev)(m,cov,c);zero(cov+c,VPX);zero(m+c,VPX);
      mclip(r,o->x0+f,cov,c,0);span(r,MAX(o->x0+l,0),MIN(o->x1-l,W),255);mclip(r,o->x1-l,m,c,0);break;}
    case O_RING:{float R=MAX(o->r,o->sw);int n=icl(R),sw=icl(o->sw);int cor=o->r>0&&(y<o->y0+R||y>=o->y1-R);
      if(o->r<=0&&(y<o->y0+sw||y>=o->y1-sw)){float d=y<o->y0+sw?o->sw-(y-o->y0):o->sw-(o->y1-1-y);span(r,o->bx0,o->bx1,(u32)(CLAMP(d,0,1)*255+.5f));break;}
      int f=0,l;if(cor)l=corner(o,y,1,cov,n,&f);else{l=sw;for(int i=0;i<l;i++)cov[i]=(u8)(CLAMP(o->sw-i,0,1)*255+.5f);}
      int c=l-f;u8*m=cov+4096+64;KC(rev)(m,cov,c);zero(cov+c,VPX);zero(m+c,VPX);mclip(r,o->x0+f,cov,c,0);mclip(r,o->x1-l,m,c,0);
      if(cor){float d=y<o->y0+R?o->sw-(y-o->y0):o->sw-(o->y1-1-y);span(r,MAX(o->x0+l,0),MIN(o->x1-l,W),(u32)(CLAMP(d,0,1)*255+.5f));}break;}
    case O_SHADOW:{int yy=y-o->y0,hh=o->y1-o->y0;if(yy>=hh-o->th)yy=hh-1-yy;if(yy>=o->th)yy=o->th-1;const u8*t=o->tab+yy*(int)o->gx;int n=o->tw,z=(int)o->sw;
      Op bx=*o;bx.x0+=z;bx.x1-=z;bx.y0+=z-(int)o->gy;bx.y1-=z+(int)o->gy;
      if(y>=bx.y0&&y<bx.y1){ // like CSS, the shadow never shows through its own box
        int f=0,l=0;static u8 cc[4096+64],lm[8192+128];
        if(yy==o->th-1&&(y>=bx.y0+o->r&&y<bx.y1-o->r)){ // straight sides: the same two masks on every row
          u8*c=(u8*)o->hrow;if(!c){c=alloc(2*(z+64)+64);if(failed)return;zero(c,2*(z+64));for(int i=0;i<z;i++)c[z+64+(z-1-i)]=c[i]=t[MIN(i,n-1)];o->hrow=(u32*)c;}
          mclip(r,o->x0,c,z,0);mclip(r,o->x1-z,c+z+64,z,0);break;}
        if(o->r>0&&(y<bx.y0+o->r||y>=bx.y1-o->r))l=corner(&bx,y,0,cc,icl(o->r),&f);
        int m=z+l;for(int i=0;i<m;i++){u32 v=t[MIN(i,n-1)];if(i>=z+f)v=(v*(255-cc[i-z-f])+127)/255;lm[i]=v;}zero(lm+m,VPX);mclip(r,o->x0,lm,m,0);
        KC(rev)(cov,lm,m);zero(cov+m,VPX);mclip(r,o->x1-m,cov,m,0);break;}mclip(r,o->x0,t,n,0);
      span(r,MAX(o->x0+n,0),MIN(o->x1-n,W),t[n-1]);int rn=MIN(n,o->x1-o->x0-n);u8*m=cov;KC(rev)(m,t,rn);zero(m+rn,VPX);mclip(r,o->x1-rn,m,rn,0);break;}
    case O_GLYPHS:if(o->hist&&!quiet)for(int i=0;i<o->ngp;i++){GP*g=o->gp+i;int gy=y-g->y;if(!g->own&&gy>=0&&gy<g->g->h)probe(o,r,g->x,g->g->b+gy*g->g->st,g->g->w);} // before any ink of this line
      for(int i=0;i<o->ngp;i++){GP*g=o->gp+i;int gy=y-g->y;if(gy<0||gy>=g->g->h||g->x>=W)continue;const u8*m=g->g->b+gy*g->g->st;int was=ssolid;u32 wc=scol;if(g->own){ssolid=1;scol=g->c;}
        if(g->x>=0)mspan(r,g->x,m,MIN(g->g->w,W-g->x));else mclip(r,g->x,m,g->g->w,0);ssolid=was;scol=wc;}break;
    }}
}
static void changes(void){ // which rows can differ from the row above
  zero(chg,H+1);chg[0]=1;
  for(int i=0;i<nop;i++){Op*o=ops+i;int a=o->by0,b=o->by1;
    #define MARK(p,q) {int P=MAX(p,0),Q=MIN(q,H);if(P<Q)__builtin_memset(chg+P,1,Q-P);}
    if(o->t==O_GLYPHS||o->t==O_PATH||!o->yinv){MARK(a,b+1)continue;}
    if(o->cl){MARK(a,a+1)MARK(b,b+1)for(Clip*c=o->cl;c;c=c->up)if(c->m)MARK(a,b+1)for(Clip*c=o->cl;c;c=c->up)if(c->q.ct)MARK(MAX(a,c->q.y0),MIN(b,c->q.y0+c->r)+1)for(Clip*c=o->cl;c;c=c->up)if(c->q.ct)MARK(MAX(a,c->q.y1-c->r),b+1)}
    int z=o->t==O_SHADOW?o->th:icl(MAX(o->r,o->sw));MARK(o->y0,o->y0+z+1)MARK(o->y1-z,o->y1+1)
    if(o->t==O_SHADOW){int q=(int)o->sw,g=(int)o->gy,c=icl(o->r),t=o->y0+q-g,u=o->y1-q-g;MARK(t,t+c+1)MARK(u-c,u+1)}}
}

// ---------- PNG: Up filter + run/hash matching + dynamic Huffman, fed band by band ----------
static u8 outb[OUTMAX];
static u8 fil_[64+32768+BH*(8192*4+1)+128];
#define FIL (fil_+64)
Zip tz_zip;static int tabs_ok;
#define Z tz_zip
static void tables(void){
  for(u32 i=0;i<256;i++){u32 c=i;for(int k=0;k<8;k++)c=c&1?0xedb88320u^(c>>1):c>>1;Z.crct[0][i]=c;}
  for(int t=1;t<8;t++)for(int i=0;i<256;i++)Z.crct[t][i]=Z.crct[t-1][i]>>8^Z.crct[0][Z.crct[t-1][i]&255];
  int b=3;for(int i=0;i<28;i++){Z.lbase[i]=b;Z.lext[i]=i<8?0:(i-4)/4;for(int k=0;k<1<<Z.lext[i]&&b<258;k++)Z.lsym[b++]=i;}Z.lbase[28]=258;Z.lext[28]=0;Z.lsym[258]=28;
  b=1;for(int i=0;i<30;i++){Z.dbase[i]=b;Z.dext[i]=i<4?0:(i-2)/2;b+=1<<Z.dext[i];}
  for(int i=0;i<256;i++){float c=i/255.f;lum[i]=c<=.04045f?c/12.92f:fpow24((c+.055f)/1.055f);}
  tabs_ok=1;
}
INL void put(u32 v,int n){Z.bb|=(u64)v<<Z.bn;Z.bn+=n;if(Z.bn>=32){u32 w=(u32)Z.bb;cpy(Z.op,&w,4);Z.op+=4;Z.bb>>=32;Z.bn-=32;}}
static void huff(u32*f,int n,int maxl,u8*len,u16*code){ // length-limited canonical codes
  static u16 sy[288];static u32 w[576];static u16 par[576];int m=0;zero(len,n);
  for(int i=0;i<n;i++)if(f[i])sy[m++]=i;
  if(m<2){int a=m?sy[0]:0,b=a?0:1;len[a]=len[b]=1;code[a]=a<b?0:1;code[b]=a<b?1:0;return;}
  for(int g=m/2;g;g/=2)for(int i=g;i<m;i++){u16 t=sy[i];int j=i;for(;j>=g&&f[sy[j-g]]>f[t];j-=g)sy[j]=sy[j-g];sy[j]=t;}
  for(int i=0;i<m;i++)w[i]=f[sy[i]];int a=0,b=m,e=m;
  while(e<2*m-1){u32 s=0;for(int k=0;k<2;k++){int c=a<m&&(b>=e||w[a]<=w[b])?a++:b++;s+=w[c];par[c]=e;}w[e++]=s;}
  int cnt[33]={0};static u8 dp[576];dp[e-1]=0;for(int i=e-2;i>=0;i--){dp[i]=dp[par[i]]+1;if(i<m)cnt[MIN(dp[i],maxl)]++;}
  u32 k=0;for(int i=1;i<=maxl;i++)k+=(u32)cnt[i]<<(maxl-i);while(k>1u<<maxl){cnt[maxl]--;for(int i=maxl-1;i;i--)if(cnt[i]){cnt[i]--;cnt[i+1]+=2;break;}k--;}
  int i=0;for(int l=maxl;l;l--)for(int c=cnt[l];c--;)len[sy[i++]]=l;
  u32 nx[17],c=0;nx[0]=0;for(int l=1;l<=maxl;l++){nx[l]=c=(c+(l>1?cnt[l-1]:0))<<1;}
  for(int s=0;s<n;s++)if(len[s]){u32 v=nx[len[s]]++,r=0;for(int j=0;j<len[s];j++)r=r<<1|(v>>j&1);code[s]=r;}
}
void tz_head(int last){u8*ll=Z.ll,*dl=Z.dl;u16*lc=Z.lc,*dc=Z.dc;
  Z.lf[256]=1;huff(Z.lf,286,15,ll,lc);huff(Z.df,30,15,dl,dc);
  put(last,1);put(2,2);int nlit=286,nd=30;while(nlit>257&&!ll[nlit-1])nlit--;while(nd>1&&!dl[nd-1])nd--;
  u8 all[316];cpy(all,ll,nlit);cpy(all+nlit,dl,nd);int n=nlit+nd;u32 cf[19]={0};u16 seq[316];int q=0;
  for(int i=0;i<n;){int v=all[i],r=1;while(i+r<n&&all[i+r]==v)r++;i+=r;
    if(!v){while(r>=11){int k=MIN(r,138);seq[q++]=18|(k-11)<<5;cf[18]++;r-=k;}if(r>=3){seq[q++]=17|(r-3)<<5;cf[17]++;r=0;}}
    else{seq[q++]=v;cf[v]++;r--;while(r>=3){int k=MIN(r,6);seq[q++]=16|(k-3)<<5;cf[16]++;r-=k;}}
    while(r-->0){seq[q++]=v;cf[v]++;}}
  u8 cl[19];u16 cc[19];huff(cf,19,7,cl,cc);static const u8 ord[19]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};int nc=19;while(nc>4&&!cl[ord[nc-1]])nc--;
  put(nlit-257,5);put(nd-1,5);put(nc-4,4);for(int i=0;i<nc;i++)put(cl[ord[i]],3);
  for(int i=0;i<q;i++){int s=seq[i]&31,x=seq[i]>>5;put(cc[s],cl[s]);if(s==16)put(x,2);else if(s==17)put(x,3);else if(s==18)put(x,7);}
}
static u32 hints[8192];
static int find_hints(int rb,int bpp){ // rows of a full-width diagonal gradient repeat an earlier row, shifted
  Op*g=0;for(int i=0;i<nop;i++){Op*o=ops+i;if(o->t==O_RECT&&o->opaque&&o->lut&&o->p->kind==2&&!o->yinv&&!o->xinv&&o->bx0==0&&o->bx1==W)g=o;}
  if(!g)return 0;zero(hints,H*4);float k=g->gy/g->gx;int any=0,last[64];for(int i=0;i<64;i++)last[i]=-1;
  #define SH(y) rnd(k*(y)+1e5f)
  for(int y=g->by0+1;y<g->by1;y++){int st=SH(y)-SH(y-1);if(st<-31||st>31)break;int l=last[st+31];if(l>=0){hints[y]=(u32)((y-l)*rb-bpp*(SH(y)-SH(l)));any=1;}last[st+31]=y;}
  return any;
}
INL void adler_zeros(u32 n){Z.ad_b=(Z.ad_b+(u64)Z.ad_a*n)%65521;}
static void filter_rgba(u8*o,const u32*c,const u32*p,int w){ // Up filter on straight alpha
  *o++=2;for(int i=0;i<w;i++){u32 a=c[i],b=p?p[i]:0;u32 al=a>>24,bl=b>>24;for(int k=0;k<32;k+=8){u32 x=k==24?al:al?MIN(255,((a>>k&255)*255+al/2)/al):0,y=k==24?bl:bl?MIN(255,((b>>k&255)*255+bl/2)/bl):0;*o++=(u8)(x-y);}}
}
static void be(u8*p,u32 v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
static u32 band[(BH+1)*(8192+64)] __attribute__((aligned(64)));

// ---------- entry points ----------
static u32 *fbuf(void){static u32 fb[MAXPX+MAXPX/8] __attribute__((aligned(64)));return fb;}
static void builtin(void){if(!nfonts)nfonts=5;}
// Adds (or replaces) a font under a name for font=NAME. The bytes must stay in place. 0 ok, 1 not a font, 2 only TrueType outlines work, 3 bad name or no room
__attribute__((used)) EXPORT(addfont) int PUB(tz_font)(const char*name,int nl_,const u8*d,u32 len){
  builtin();if(nl_<1||nl_>30)return 3;for(int i=0;i<nl_;i++){char c=name[i];if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'))return 3;}
  int i=5;while(i<nfonts&&!eq(name,nl_,fname[i]))i++;if(i>=MAXF)return 3;Font f;int r=font_open(&f,d,len);if(r)return r;fonts[i]=f;zero(fname[i],32);cpy(fname[i],name,nl_);if(i==nfonts)nfonts++;
  #ifndef __wasm__
  lastfont=i;
  #endif
  zero(pkey,sizeof pkey);gclear();return 0;
}
#ifndef __wasm__
static const u8*gone;static u32 gonen;
const u8*PUB(tz_gone)(u32*n){*n=gonen;return gone;} // the bytes that the last picture took the place of, which nobody reads any more
#endif
// Adds (or replaces) a picture for @NAME. The bytes must stay in place. 0 ok, 1 damaged or unknown, 2 unsupported kind (WebP, HEIC, GIF), 3 bad name or no room
__attribute__((used)) EXPORT(addimage) int PUB(tz_img)(const char*name,int nl_,const u8*d,u32 len){
  if(nl_<1||nl_>31||*name=='.')return 3;for(int i=0;i<nl_;i++){char c=name[i];if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'))return 3;}
  int i=0;while(i<nimg&&!eq(name,nl_,iname[i]))i++;
  #ifndef __wasm__
  gone=0;if(i>=64)for(int k=0;k<64;k++)if(iseen[k]<design&&(i>=64||iseen[k]<iseen[i]))i=k; // full: the one that has gone longest without being used
  #endif
  if(i>=64)return 3;ImgInfo f;int r=img_info(d,len,&f);if(r)return r;pools();
  #ifndef __wasm__
  if(i<nimg){gone=imgs[i].d;gonen=imgs[i].n;}
  #endif
  iseen[i]=~0u;imgs[i]=(Img){d,len,f.w,f.h,f.kind,f.alpha,++igen};zero(iname[i],32);cpy(iname[i],name,nl_);if(i==nimg)nimg++;return 0;
}
// Gives a value to a name of the design, in place of what its let says. kn=0 forgets them all. warn: the report says so if the design does not use it.
// Name and value must stay in place. Its number, or -1 if there are too many
__attribute__((used)) EXPORT(setvalue) int PUB(tz_value)(const char*k,int kn,const char*v,int vn,int warn){
  if(!kn){nout=0;return 0;}Var x={k,kn,v,vn,1,warn};int i=0;while(i<nout&&(vars[i].kn!=kn||!named(&x,vars[i].k)))i++;if(i==256)return -1;vars[i]=x;nout=MAX(nout,i+1);return i;}
__attribute__((used)) EXPORT(unused) int PUB(tz_unused)(int i){return i<nout&&!vars[i].used;} // was the value number i of no use to the last design?
EXPORT(imginfo) int PUB(tz_iinfo)(int i,int k){return i<0||i>=nimg?0:k?imgs[i].h:imgs[i].w;}
static int findimg(const char*p,int n){for(int t=0;t<2;t++){for(int i=0;i<nimg;i++)if(eq(p,n,iname[i])){if(t||iseen[i]!=~0u)iseen[i]=design;return i;}
    #ifndef __wasm__
    if(!finder||t||finder(p,n))return -1;
    #else
    return -1;
    #endif
  }return -1;}
static int prepare(const char*s,int n){
  design++;ap=0;msgn=0;failed=0;nerr=0;nop=0;curclip=0;CT=0;fine=1;xfn=0;builtin();if(resn>RESMAX/2||rescn>100)resn=rescn=0;int had=resn;
  if(!tabs_ok)tables();if(gcp>GFIRST/2||gtn>GT/2||gfull)gclear();int used=gtn;
  parse(s,n);if(failed)goto bad;W=(int)root->dw;H=(int)root->dh;
  if(W<1||H<1||W>8192||H>8192||(u32)W*H>MAXPX){err(root->line,"canvas size out of range",0,0);}
  if(nerr){dry=1;for(int i=1;i<nn&&!failed;i++)if(nodes[i]->out&&nodes[i]->s&&!nodes[i]->sides)path_op(nodes[i],0);dry=0;goto bad;}S=((W+15)&~15)+32;
  place(root,0,0,W,H);if(!failed){root->x=root->y=0;emit(root,1);}if(failed||nerr)goto bad;if(gfull&&used){gclear();return prepare(s,n);} // full because of earlier designs: again, with the room empty
  changes();for(int i=0;i<nop&&!failed;i++)if(ops[i].im)imgprep(ops[i].im->pre?ops[i].im->pre:ops+i);for(int i=0;i<nop&&!failed;i++)if(ops[i].t==O_BLUR)backdrop(ops+i);cm=0;if(failed)goto bad;return 0;
bad:if(failed==3&&had){resn=rescn=0;return prepare(s,n);}if(failed>1){int f=failed;failed=0;fatal(0,f==2?"design too large":f==3?"pictures need too much memory":"a picture is damaged");}failed=1;return 1;
}
static int first_op(int a,int b,int lim){for(int i=lim-1;i>=0;i--){Op*o=ops+i;if(o->t==O_RECT&&o->opaque&&!o->cl&&o->bx0==0&&o->bx1==W&&o->x0+(int)0<=0&&o->by0<=a&&o->by1>=b&&(o->r<=0||(a>=o->y0+o->r&&b<=o->y1-o->r)))return i;}return -1;}
__attribute__((used)) EXPORT(render) u32*PUB(tz_render)(const char*s,int n,int check){
  want_check=check;if(prepare(s,n))return 0;u32*fb=fbuf();
  for(int y=0;y<H;y+=BH){int e=MIN(y+BH,H);int f=first_op(y,e,nop);if(f<0){zero(fb+(long)y*S,(long)(e-y)*S*4);f=0;}
    for(int i=f;i<nop;i++)draw(ops+i,fb+(long)y*S,S,y,e,0);
    for(int r=MAX(y,1);r<e;r++)if(!chg[r])vcpy(fb+(long)r*S,fb+(long)(r-1)*S,W*4);}
  return fb;
}
static u32 outn;
__attribute__((used)) EXPORT(png) u8*PUB(tz_png)(const char*s,int n,int check){
  want_check=check;if(prepare(s,n))return 0;int rgba=1;for(int i=0;i<nop;i++)if(ops[i].t==O_RECT&&ops[i].opaque&&!ops[i].cl&&ops[i].r<=0&&!ops[i].by0&&!ops[i].bx0&&ops[i].bx1==W&&ops[i].by1==H)rgba=0;
  int bpp=rgba?4:3;long rb=(long)W*bpp+1;if((u64)rb*H*9/8+65536>OUTMAX){fatal(1,"canvas too large for PNG");return 0;}
  u8*o=outb;static const u8 sig[8]={137,80,78,71,13,10,26,10};cpy(o,sig,8);be(o+8,13);cpy(o+12,"IHDR",4);be(o+16,W);be(o+20,H);o[24]=8;o[25]=rgba?6:2;o[26]=o[27]=o[28]=0;be(o+29,KC(crc)(o+12,17,0));
  cpy(o+37,"IDAT",4);Z.op=o+41;*Z.op++=0x78;*Z.op++=1;Z.bb=0;Z.bn=0;Z.nseq=Z.nlit=0;zero(Z.lf,sizeof Z.lf);zero(Z.df,sizeof Z.df);zero(Z.ht,sizeof Z.ht);Z.apos=0;Z.ad_a=1;Z.ad_b=0;zero(FIL,32768);FIL[-1]=1;
  int hinted=find_hints(rb,bpp);
  const u32*prev=0;u8*F=FIL+32768;u32*hold_=band+BH*S;
  for(int y=0;y<H;y+=BH){int e=MIN(y+BH,H);int any=0;for(int r=y;r<e;r++)any|=chg[r];
    if(any){int f=first_op(y,e,nop);if(f<0){zero(band,(long)BH*S*4);f=0;}for(int i=f;i<nop;i++)draw(ops+i,band,S,y,e,0);}
    u8*q=F;for(int r=y;r<e;r++,q+=rb){if(!chg[r]){zero(q,rb);*q=2;Z.ad_a=(Z.ad_a+2)%65521;Z.ad_b=(Z.ad_b+Z.ad_a)%65521;adler_zeros(rb-1);continue;}
      const u32*c=band+(long)(r-y)*S;(rgba?filter_rgba:KC(filter))(q,c,prev,W);KC(adler)(q,rb);prev=c;}
    long len=q-F;if(hinted)for(int r=y;r<e;r++){KC(squeeze)(F+(r-y)*rb,rb,hints[r]);Z.apos+=rb;}else{KC(squeeze)(F,len,0);Z.apos+=len;}
    if(prev&&prev!=hold_){vcpy(hold_,prev,W*4);prev=hold_;}
    if(len>=32768)cpy(FIL,F+len-32768,32768);else __builtin_memmove(FIL,FIL+len,32768);}
  KC(flush)(1);while(Z.bn>0){*Z.op++=(u8)Z.bb;Z.bb>>=8;Z.bn-=8;}Z.bn=0;be(Z.op,Z.ad_b<<16|Z.ad_a);Z.op+=4;
  u32 il=Z.op-(o+41);be(o+33,il);be(Z.op,KC(crc)(o+37,il+4,0));Z.op+=4;be(Z.op,0);cpy(Z.op+4,"IEND",4);be(Z.op+8,KC(crc)(Z.op+4,4,0));Z.op+=12;outn=Z.op-o;return o;
}
SMALL
// ---------- report: what an agent needs to fix its own mistakes without looking at the picture ----------
static void quotes(const char*s,int n){ms(" \"");cut(s,n,28);mc('"');}
static void quote(Node*n){quotes(n->s,n->sl);}
static void quoted(Node*n,int st){if(st)quotes(n->sty[st].s,n->sty[st].sl);else quote(n);}
static void mu(u32 c){if(c<0x80){mc(c);return;}int n=c<0x800?1:c<0x10000?2:3;mc((char)(0xff00>>(n+1)|c>>6*n));while(n--)mc(0x80|(c>>6*n&63));}
static int nwarn;
static int letter(int c){return c=='_'||c<0||c>127||((c|32)>='a'&&(c|32)<='z');}
static void w_(Node*n,const char*s){nwarn++;ms("warn L");mi(n->line);mc(' ');ms(s);}
__attribute__((used)) EXPORT(report) char*PUB(tz_report)(int boxes){
  if(failed){msg[msgn]=0;return msg;}nwarn=0;msgn=0;
  if(gfull){nwarn++;ms("warn L1 letters missing: too many or too large\n");}
  for(int i=0;i<nout;i++)if(vars[i].warn&&!vars[i].used){nwarn++;ms("warn L1 value not used");quotes(vars[i].k,vars[i].kn);Hint h=hint(vars[i].k,vars[i].kn);for(int j=nout;j<nv;j++)try_(&h,vars[j].k,vars[j].kn,vars[j].k,vars[j].kn);if(h.s){ms(", did you mean ");msn(h.s,h.sn);mc('?');}mc('\n');}
  for(int i=1;i<nn;i++){Node*n=nodes[i];Node*p=n->par;
    if(n->type==T_TEXT){if(nout)for(int j=0;j+1<n->sl;j++)if(n->s[j]=='$'&&letter(n->s[j+1])){int k=1;while(j+k<n->sl&&(letter(n->s[j+k])||(n->s[j+k]>='0'&&n->s[j+k]<='9')))k++;w_(n,"no value for");quotes(n->s+j,k);mc('\n');}
      float need=n->shx-n->w,th=n->tk*n->efs*n->lh;
      if(need>1.5f){w_(n,"text-overflow-x +");mi(icl(need));ms("px");quote(n);mc('\n');}
      if(!n->abs&&p){float bot=n->y+th-(p->y+p->h-p->pad[2]);if(bot>1.5f){w_(n,"text-overflow-y +");mi(icl(bot));ms("px past L");mi(p->line);quote(n);mc('\n');}}
      if(n->efs<n->fs*.6f){w_(n,"fit shrank text ");mf1(n->fs);ms("->");mf1(n->efs);quote(n);mc('\n');}
      for(int s=0;s<n->ns;s++){float z=n->efs*n->sty[s].k;if(z<11&&(!s||n->sty[s].k<1)){w_(n,"tiny-text ");mf1(z);ms("px");quoted(n,s);mc('\n');}}
      if(n->miss&1){w_(n,"missing-glyph ");for(u32*q=n->lack;q&&*q;q++)if(*q>=32)mu(*q);quote(n);mc('\n');}
      if(n->miss&2){w_(n,"unsupported-script");quote(n);mc('\n');}
      if(n->tf?n->sb[0]<-1||n->sb[1]<-1||n->sb[2]>W+1||n->sb[3]>H+1:n->x<-1||n->y<-1||n->x+n->shx>W+1||n->y+th>H+1){w_(n,"off-canvas");quote(n);mc('\n');}
      for(int j=i+1;j<nn;j++){Node*m=nodes[j];if(m->type!=T_TEXT||m->tf!=n->tf)continue;float a=MAX(n->x,m->x),b=MIN(n->x+MIN(n->shx,n->w),m->x+MIN(m->shx,m->w)),c=MAX(n->y,m->y),d=MIN(n->y+th,m->y+m->tk*m->efs*m->lh);
        if(n->ta||m->ta){a=MAX(n->x,m->x);b=MIN(n->x+n->w,m->x+m->w);}if(b-a>2&&d-c>4){w_(n,"text-overlap L");mi(m->line);mc(' ');mi((int)(b-a));mc('x');mi((int)(d-c));quote(n);mc('\n');}}}
    else if(!n->abs&&p&&p!=0&&(n->x+n->w>p->x+p->w-p->pad[1]+1.5f||n->y+n->h>p->y+p->h-p->pad[2]+1.5f)){w_(n,"overflows L");mi(p->line);ms(" by ");mi(MAX(0,icl(n->x+n->w-(p->x+p->w-p->pad[1])-.01f)));mc(',');mi(MAX(0,icl(n->y+n->h-(p->y+p->h-p->pad[2])-.01f)));mc('\n');}
  }
  for(int i=0;i<nop;i++){Op*o=ops+i;if(!o->im||o->im->up<1.6f||(i&&ops[i-1].im&&ops[i-1].n==o->n))continue;w_(o->n,"low-res @");ms(iname[o->im->idx]);mc(' ');mf1(o->im->up);ms("x\n");}
  for(int i=0;i<nop;i++){Op*o=ops+i;if(!o->hist||!o->hist[64])continue;Node*n=o->n;const Sty*S=n->sty+o->st;u32*h=o->hist,tot=h[64];h[64]=0;u32 c=(S->own?&S->fill:&n->fill)->c[0];
    float a=(c>>24)/255.f*n->op;float worst=99;for(int k=0;k<64;k++)if(h[k]*33>tot){float bl=(k+.5f)/64;bl*=bl;float fl=.2126f*lum[c&255]+.7152f*lum[c>>8&255]+.0722f*lum[c>>16&255];fl=bl+(fl-bl)*a;float x=(MAX(fl,bl)+.05f)/(MIN(fl,bl)+.05f);worst=MIN(worst,x);}
    float z=n->efs*S->k;int big=z>=24||(z>=18.6f&&S->font==2);float need=big?3:4.5f;if(worst<need-.1f){w_(n,"contrast ");mf1(worst);mc('<');mf1(need);quoted(n,o->st);mc('\n');}}
  ms("ok ");mi(W);mc('x');mi(H);mc(' ');mi(nn-1);ms(" nodes ");mi(nwarn);ms(" warnings\n");
  if(boxes)for(int i=1;i<nn;i++){Node*n=nodes[i];mc('L');mi(n->line);ms(n->type==T_TEXT?" text ":n->type==T_ROW?" row ":n->type==T_GRID?" grid ":n->type==T_PATH?" path ":n->type==T_IMG?" img ":" col ");mi(rnd(n->x));mc(',');mi(rnd(n->y));mc(' ');mi(rnd(n->w));mc('x');mi(rnd(n->h));if(n->type==T_TEXT&&n->nl>1){mc(' ');mi(n->nl);ms("ln");}if(n->type==T_TEXT&&n->cutd)ms(" cut");if(n->tf){ms(" on ");mi(rnd(n->sb[0]));mc(',');mi(rnd(n->sb[1]));mc(' ');mi(rnd(n->sb[2]-n->sb[0]));mc('x');mi(rnd(n->sb[3]-n->sb[1]));}mc('\n');}
  msg[msgn]=0;return msg;
}
EXPORT(w) int PUB(tz_w)(void){return W;}
EXPORT(h) int PUB(tz_h)(void){return H;}
EXPORT(stride) int PUB(tz_s)(void){return S;}
EXPORT(outlen) u32 PUB(tz_n)(void){return outn;}
EXPORT(msglen) u32 PUB(tz_mn)(void){return msgn;}
EXPORT(coldcache) void PUB(tz_cold)(void){resn=rescn=0;lastd.px=0;gclear();}
static u8 src_[1<<20];
EXPORT(input) u8*PUB(tz_in)(void){return src_;}
EXPORT(nodes) float*PUB(tz_nodes)(void){static float b[6*20000+1];int k=1;for(int i=1;i<nn;i++){Node*n=nodes[i];float*q=n->sb;int t=n->tf;b[k++]=n->line;b[k++]=t?q[0]:n->x;b[k++]=t?q[1]:n->y;b[k++]=t?q[2]-q[0]:n->w;b[k++]=t?q[3]-q[1]:n->h;b[k++]=n->type;}b[0]=nn-1;return b;}
FAST
