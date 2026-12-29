// The five built-in fonts, stored as what they are instead of as font files. What they say of their letters (which there are, how
// wide, what they are made of, their kerning) is a list of numbers packed like the program, with unpack.c. The drawings, which are
// most of it, are written by a model: each number is guessed from the ones around it and only the surprise is stored, with an
// arithmetic coder. The weights of Inter are one drawing and how it changes. What comes out is plain OpenType in memory, and the
// drawings are made as texts ask for them, the most common letters first.
// bench/fontpack.py makes fonts.c. For the drawings it uses this same code: with PACKER, what reads here writes there.
#include "kern.h"
#include "type.h"
#ifndef PACKER
#include "unpack.h"
#include "fonts.h"
#endif
typedef struct{const u8*p;u32 r,x,k;const u8*q;}Rd; // where it is reading: what comes next, the range and the code within it; and the plain bits, k of them read
#ifdef PACKER
#define PK(...) __VA_ARGS__
#define SAY(e) (e)
static const int*in_;static void enc(Rd*c,u32 low,double odds),enc_shift(int s),enc_raw(int n,u32 v);
#else
#define PK(...)
#define SAY(e) 0
#endif
// ---------- what is known of what comes ----------
#define TBITS 16 // log2 of the places for symbols, for yes or no, and for numbers seen
#define BBITS 12
#define LBITS 14
#define SETS 17 // kinds of number
#define TOPN 23 // most times counted: from there on, what is new keeps weighing the same
typedef struct{int16_t v;u16 of;}Last; // of: 13 bits of who wrote it, 3 of how many times it was right
typedef struct{int16_t t[1<<TBITS],b[1<<BBITS],ts[SETS][16][16],bs[SETS][96];Last l[1<<LBITS];Rd s;}Coder;
typedef int16_t h8 __attribute__((vector_size(16)));typedef i32 w8 __attribute__((vector_size(32)));
static Coder*CO;static u16 bmix[16][16],brate[16];static int16_t smix[32][32],srate[32];
static void coder(Coder*c,const u8*p){
  if(!brate[0])for(int i=0;i<32;i++){srate[i]=(int16_t)(65535/MAX(i+1.6f,2.001f));for(int j=0;j<32;j++){float a=i/(i+1.f),b=j/(j+1.f),q=i|j?a/(a+b):0;if(j<=i)smix[i][j]=(int16_t)((j?1-q:0)*65535.f-(i==j));if(i<16&&j<16)bmix[i][j]=(u16)(q*32768);}if(i<16)brate[i]=(u16)(65536/(i+1.5f));}
  CO=c;c->s=(Rd){p,~0u,0,0,p+2};PK(return;)c->s.p+=p[0]|p[1]<<8;for(int i=0;i<4;i++)c->s.x=c->s.x<<8|*c->s.p++;
}
INL void norm(Rd*c){int s=__builtin_clz(c->r)&24;c->r<<=s;PK(enc_shift(s);return;)u32 w;cpy(&w,c->p,4);c->x=(u32)(((u64)c->x<<32|__builtin_bswap32(w))<<s>>32);c->p+=s>>3;}
// Yes or no. A place holds 12 bits of odds and 4 of how many times it was used; two are mixed, each as much as it has seen
INL int bit(Rd*c,int16_t*a,int16_t*b,int y){
  int u=*a,v=*b,n=u&15,m=v&15;u>>=4;v>>=4;int p=v+((u-v)*bmix[n][m]>>15);p=CLAMP(p,-2044,2044)+2048;u32 k=(c->r>>12)*p;
  PK(enc(c,y?0:k,y?p/4096.:1-p/4096.);if(0))y=c->x<k;
  u32 z=(u32)y-1;c->x-=k&z;c->r=((c->r-k)&z)|(k&~z);norm(c);
  int t=y?2047:-2048;u+=(t-u)*brate[n]>>16;v+=(t-v)*brate[m]>>16;*a=(int16_t)(u*16|(n+(n<15)));*b=(int16_t)(v*16|(m+(m<15)));return y;
}
INL u32 raw(Rd*c,int n,u32 v){PK(enc_raw(n,v);return v;)u32 w;cpy(&w,c->q+(c->k>>3),4);v=__builtin_bswap32(w)<<(c->k&7)>>(32-n);c->k+=n;return v;} // n bits that nothing tells, up to 16
// One of 16. A place holds how the odds of each and all before it add up and, at the start, where that would always be 0, how many
// times it was used; a new one takes the first 1<<w to be equal. FLOOR: what nobody has seen keeps some odds, more than rounding eats
#define PART(v,k) __builtin_convertvector(__builtin_convertvector(v,w8)*__builtin_convertvector((h8){0}+(int16_t)(k),w8)>>16,h8) // k 65536ths of v, up to half
#define FLOOR 72
#define EACH(e) {e(0),e(1),e(2),e(3),e(4),e(5),e(6),e(7)},{e(8),e(9),e(10),e(11),e(12),e(13),e(14),e(15)}
static __attribute__((noinline)) int sym(Rd*c,int16_t*a,int16_t*b,int w,int y){
  #define EQ(i,w) (int16_t)((i)>>(w)?32767:(i)<<(15-(w)))
  #define E1(i) EQ(i,1)
  #define E2(i) EQ(i,2)
  #define E3(i) EQ(i,3)
  #define E4(i) EQ(i,4)
  #define LOW(i) (i)*FLOOR
  #define NUM(i) i
  static const h8 U[4][2]={{EACH(E1)},{EACH(E2)},{EACH(E3)},{EACH(E4)}},N[2]={EACH(NUM)},F[2]={EACH(LOW)};
  if(a[0]<b[0]){int16_t*t=a;a=b;b=t;}int n=a[0],m=b[0];h8 A[2],B[2],M[2];cpy(A,n?(const void*)a:U[w-1],32);cpy(B,m?(const void*)b:U[w-1],32);A[0][0]=B[0][0]=0;int16_t f[16];
  for(int i=0;i<2;i++)M[i]=A[i]+PART(B[i]-A[i],smix[n][m]);
  cpy(f,M,32);u32 R=c->r>>15;
  #ifndef PACKER
  u32 q=c->x/R;h8 Q=(h8){0}+(int16_t)(q>32767?32767:q);typedef signed char b16 __attribute__((vector_size(16)));b16 z=__builtin_shufflevector((b16)(M[0]<=Q),(b16)(M[1]<=Q),0,2,4,6,8,10,12,14,16,18,20,22,24,26,28,30);
  #ifdef __wasm__
  y=31-__builtin_clz(__builtin_wasm_bitmask_i8x16(z));
  #else
  y=31-__builtin_clz(__builtin_ia32_pmovmskb128(z));
  #endif
  #endif
  u32 lo=f[y],hi=y<15?f[y+1]:32768;PK(enc(c,R*lo,(double)(hi-lo)*R/c->r);)c->x-=R*lo;c->r=R*(hi-lo);norm(c);
  for(int i=0;i<2;i++){h8 T=F[i]+((N[i]>(int16_t)y)&(32767-16*FLOOR));A[i]+=PART(T-A[i],srate[n]);B[i]+=PART(T-B[i],srate[m]);}
  A[0][0]=(int16_t)(n+(n<TOPN));B[0][0]=(int16_t)(m+(m<TOPN));cpy(a,A,32);if(a!=b)cpy(b,B,32);return y;
}
#define M2(a,b) ((u32)(a)*0x2c1b3c6du+(u32)(b)*0x297a2d39u) // places for what is known: sums that seldom agree, stirred by mx() at the end
#define M3(a,b,c) (M2(a,b)+(u32)(c)*0x1b56c4e9u)
#define M4(a,b,c,d) (M3(a,b,c)+(u32)(d)*0x9e3779b1u)
#define M5(a,b,c,d,e) (M4(a,b,c,d)+(u32)(e)*0x85ebca6bu)
INL u32 mx(u32 h,u32 set){h=(h+set)*2654435761u;h=(h^h>>15)*0x2c1b3c6du;return h^h>>16;}
INL int16_t*bt(u32 h){return CO->b+(h&((1<<BBITS)-1));}
INL int16_t*at(u32 h){return CO->t+(h<<4&((1<<TBITS)-1));}
#define NONE 0x7fffffff
// The next number. g and h: what it depends on, roughly and finely. c and d: places that keep the last number seen there (0: none).
// lit: a guess of the caller. First, is it one of those? If not, its size and sign, its three highest bits after the first, and the rest
static __attribute__((noinline)) int val(int set,int lit,u32 g,u32 h,u32 c,u32 d){
  Rd k=CO->s;u32 id[2]={mx(c,set),mx(d,set+64)};Last*q[2]={c?CO->l+(id[0]>>(32-LBITS)):0,d?CO->l+(id[1]>>(32-LBITS)):0};int w[3],s[3],sure[2]={0},n=0,v=0,hit=0;PK(v=*in_++;)g=mx(g,set);h=mx(h,set+64);
  if(lit!=NONE){w[n]=lit;s[n++]=0;}
  for(int i=0;i<2;i++){id[i]=id[i]<<3&0xfff8;if(q[i]&&(q[i]->of&0xfff8)==id[i]&&(sure[i]=q[i]->of&7)){w[n]=q[i]->v;s[n++]=i*6+sure[i];}}
  for(int i=0;i<n&&!hit;i++){if((i&&w[i]==w[i-1])||(i>1&&w[2]==w[0]))continue;
    int e=s[i]*6+(i+1<n?1+(w[i+1]==w[i]):0)*2+!w[i];if(bit(&k,CO->bs[set]+e,bt((g>>16)+e*41),SAY(v==w[i])))hit=1,v=w[i];}
  if(!hit){PK(u32 m=v<0?-v:v;int e=m?31-__builtin_clz(m):0;)
    int y=sym(&k,at(g),at(h),4,SAY(!v?0:e>6?15:1+e+(v<0)*7)),t=y>7?y-8:y-1,neg=y>7;
    if(!y)v=0;
    else{if(y==15){t=7;for(int16_t*z;z=CO->bs[set]+73+t,bit(&k,z,z,SAY(e>t));)t++;neg=raw(&k,1,SAY(v<0));}
      u32 r=1;int i=t;if(t){int j=t<3?t:3;i-=j;r=1<<j|sym(&k,CO->ts[set][t],at((g>>16)+(t+1)*157),j,SAY(m>>i&((1<<j)-1)));}
      if(i)r=r<<i|raw(&k,i,SAY(m&((1u<<i)-1)));v=neg?-(int)r:(int)r;}}
  CO->s=k;for(int i=0;i<2;i++){Last*z=q[i];if(!z)continue;int e=sure[i];if(e&&z->v==v)e+=e<6;else{e=e>2?e/2:1;z->v=(int16_t)v;}z->of=(u16)(id[i]|e);}
  return v;
}
static int yes(int set,u32 g,u32 h){return bit(&CO->s,bt(mx(g,set)),bt(mx(h,set+64)),SAY(*in_++));}
INL int sgn(int x){return (x>0)-(x<0);}
INL int ab(int x){return x<0?-x:x;}
static int lq(int x){int a=ab(x),k=a?32-__builtin_clz(a):0;return x<0?-k:k;} // about how big
static int fq(int x){int a=ab(x);if(a<4)return x;int k=31-__builtin_clz(a);k=k*4+(a>>(k-2)&3)+4;return x<0?-k:k;}

// ---------- families are Inter, JetBrains Mono and Instrument Serif; faces, as in font(): Inter 400, 600, 800, mono, serif ----------
#define MAXN 448 // points and contours of one drawing
#define MAXC 56
#define LISTS 13500
u8 face[5][FACE];
typedef struct{int ng;u16 part[NG][4];int8_t kind[NG];}Fam; // kind: pieces of a composite, 0 a drawing, -1 empty
static Fam fam[3];static Coder co[4];static int made[5],off[5][NG][8];static u32 gend[5]; // made: letters drawn so far, plus 1; off: where the pieces go
SMALL
static void w16(u8*o,int v){o[0]=(u8)(v>>8);o[1]=(u8)v;}
static void w32(u8*o,u32 v){w16(o,v>>16);w16(o+2,v);}
static int r16(const u8*o){return (int16_t)(o[0]<<8|o[1]);}
static u32 r32(const u8*o){return (u32)r16(o)<<16|(u16)r16(o+2);}
// ---------- drawings ----------
typedef struct{int nc,np;u16 end[MAXC];u8 on[MAXN];int16_t x[MAXN],y[MAXN];}Shape;
static void store(int fi,int g,const Shape*s,const Fam*F){
  u8*m=face[fi],*b=m+GLYF,*o=b+gend[fi];w32(m+LOCA+4*g,gend[fi]);int k=F->kind[g];const int*xy=off[fi][g];
  if(k>0){w16(o,-1);o+=10;for(int j=0;j<k;j++,o+=8){int p=F->part[g][j];w16(o,3|(j+1<k)<<5|(p>>15)<<3);w16(o+2,p&0x7fff);w16(o+4,xy[2*j]);w16(o+6,xy[2*j+1]);if(p>>15){w16(o+8,-16384);o+=2;}}}
  if(!k){w16(o,s->nc);o+=10;for(int c=0;c<s->nc;c++,o+=2)w16(o,s->end[c]);w16(o,0);o+=2;int n=s->np,px=0,py=0;for(int i=0;i<n;i++){o[i]=s->on[i];w16(o+n+2*i,s->x[i]-px);w16(o+3*n+2*i,s->y[i]-py);px=s->x[i];py=s->y[i];}o+=5*n;}
  gend[fi]=(u32)(o-b);w32(m+LOCA+4*g+4,gend[fi]);
}
static void load(const u8*m,int g,Shape*s){
  const u8*o=m+GLYF+r32(m+LOCA+4*g);s->nc=r16(o);o+=10;for(int c=0;c<s->nc;c++,o+=2)s->end[c]=(u16)r16(o);o+=2;int n=s->np=s->end[s->nc-1]+1,x=0,y=0;
  for(int i=0;i<n;i++){s->on[i]=o[i];s->x[i]=(int16_t)(x+=r16(o+n+2*i));s->y[i]=(int16_t)(y+=r16(o+3*n+2*i));}
}
FAST
static void sketch(Shape*s){
  s->nc=val(0,NONE,0,0,0,0);int p=0,x=0,y=0,n=0;
  for(int c=0;c<s->nc;c++){n=val(1,NONE,M2(c>1?1:c,s->nc-c>1),n,M3(c,s->nc,n),M2(x,y));int o1=1,o2=1,o3=1,dx=0,dy=0,ax=0,ay=0; // d, a: the last two steps; o: whether the last points are on the line
    for(int i=0;i<n;i++,p++){int O=o1*4+o2*2+o3,on=yes(2,M3(O,fq(ab(dx)),fq(ab(dy))),M3(n,i,O)),f=i?on*4+o1*2+o2:9;
      int ex=val(3,NONE,M3(f,sgn(dx),sgn(dy)),M3(f,lq(dx),lq(dy)),M4(f,x,sgn(dx),sgn(dy)),M5(f,dx,dy,ax,ay)),pr=dx&&ex?ex*dy/dx:0;x+=ex; // pr: as if it went straight on
      int ey=val(4,NONE,M5(f,fq(pr),ex==0,dx==0,sgn(dy)),M3(f,lq(ex),lq(dy)),M4(f,dx,dy,ex),M3(f,y,sgn(ex)));y+=ey;
      if(i){ax=dx;ay=dy;dx=ex;dy=ey;}o3=o2;o2=o1;o1=on;s->on[p]=(u8)on;s->x[p]=(int16_t)x;s->y[p]=(int16_t)y;}
    s->end[c]=(u16)(p-1);}
  s->np=p;
}
// A drawing of another weight, from that of 400. Most points are the same ones, known_: M keeps how far, for the next weight.
// Where strokes cross, the weights may have different points: then each one says which it comes from, or that it is new
#define K6 23593 // where 600 and 800 are between the two drawings, in 65536ths
#define K8 49827
INL int upto(int d,int k){return (d*k+32768)>>16;}
static int16_t MX[MAXN],MY[MAXN];static u8 known_[MAXN];
static void morph(const Shape*a,Shape*s,int k,int same,int exact){
  static int16_t vy[8192];static u8 vk[8192];int p=0,X=0,Y=0,x=0,y=0,ex=0,ey=0,op=0,dx=0,dy=0,w=k==K8;s->nc=a->nc+(same?0:val(5,NONE,0,0,0,0)); // vy: what other letters did at that height
  for(int c=0;c<s->nc;c++){int st=c&&c<=a->nc?a->end[c-1]+1:0,n=(c<a->nc?a->end[c]:a->np-1)-st+1,nx=st,o1=1;if(!same)n+=val(6,NONE,w,0,0,0);
    for(int i=0;i<n;i++,p++){int q=same?0:val(7,NONE,M2(op>1?2:op<0?3:op,w),op,0,0),on,px=x,py=y;op=q;
      if(q==1){on=yes(8,o1,0);x+=val(9,NONE,M2(on*2+o1,sgn(dx)),lq(dx),0,0);y+=val(10,NONE,M3(on*2+o1,sgn(dy),sgn(x-px)),M2(lq(dy),lq(x-px)),0,0);}
      else{int r=nx+(q>1?q-1:q),e=0;r=CLAMP(r,0,a->np-1);while(e<a->nc-1&&a->end[e]<r)e++;nx=r!=a->end[e]?r+1:e?a->end[e-1]+1:0;on=a->on[r]^(same?0:yes(11,w,0));
        int b=r?r-1:r,ux=a->x[r]-a->x[b],uy=a->y[r]-a->y[b],fx=NONE,fy=NONE,yi=(a->y[r]+2048)&8191,known=known_[r];
        if(!known){for(int j=a->np-1;j>=0;j--)if(known_[j]){if(a->x[j]==a->x[r])fx=MX[j]-X;if(a->y[j]==a->y[r])fy=MY[j]-Y;}
          if(fy==NONE&&vk[yi])fy=vy[yi]-Y;int f=i?on*2+o1:4;ex=val(12,fx,M3(f,ux==0,fx==NONE?2:!fx),M4(f,lq(ux),lq(uy),lq(ex)),M3(f,ux,uy),M2(a->x[r],X));
          ey=val(13,fy,M3(f,uy==0,fy==NONE?2:!fy),M4(f,lq(uy),lq(ux),lq(ex)),M3(f,ux,uy),M2(a->y[r],Y));MX[r]=(int16_t)(X+ex);MY[r]=(int16_t)(Y+ey);known_[r]=1;vy[yi]=MY[r];vk[yi]=1;}
        x=a->x[r]+upto(MX[r],k);y=a->y[r]+upto(MY[r],k);if(known&&!exact){x+=val(14,NONE,same,0,0,0);y+=val(14,NONE,same,0,0,0);}X=MX[r];Y=MY[r];}
      dx=x-px;dy=y-py;o1=on;s->on[p]=(u8)on;s->x[p]=(int16_t)x;s->y[p]=(int16_t)y;}
    s->end[c]=(u16)(p-1);}
  s->np=p;
}
SMALL
void grow(int fi,int g){ // draws the letters up to that one
  static Shape s,t;int w=fi==1||fi==2,f=fi<3?0:fi-2;Fam*F=fam+f;fi=w?1:fi;g=MIN(g,F->ng-1);if(made[fi]>g+1)return;if(w)grow(0,g);CO=co+(fi>2?fi-1:fi);
  for(int i=made[fi]-1;i<=g;i++){int k=F->kind[i];
    if(!w){if(!k)sketch(&s);store(fi,i,&s,F);continue;}
    if(!k){load(face[0],i,&s);zero(known_,sizeof known_);int same=yes(15,0,0);morph(&s,&t,K8,same,same);store(2,i,&t,F);morph(&s,&t,K6,same,same&&yes(16,0,0));store(1,i,&t,F);}
    else{store(1,i,0,F);store(2,i,0,F);}}
  made[fi]=g+2;
}
#ifndef PACKER
// ---------- the lists ----------
static const u8*const pack_list[4]={list_400,list_600,list_mono,list_serif},*const pack_type[4]={type_400,type_600,type_mono,type_serif};
static const u8*tq;
static int entry(void){int v=*tq++;if(v>249){v=v<255?(v-250)<<8|*tq:tq[0]<<8|tq[1];tq+=v<1280?1:2;}return v&1?-(v+1)/2:v/2;} // small ones take a byte
static int as(int guess){if(!*tq){tq++;return guess;}int v=entry();return v>0?v-1:v;} // 0: as was expected
#define KATS 3000
static u16 kat[KATS];static int nkat; // where the values of the kerning of Inter are
static u8*cover(u8*o,const u8*cl,int n){int k=0;w16(o,1);for(int g=0;g<n;g++)if(cl[g])w16(o+4+2*k++,g);w16(o+2,k);return o+4+2*k;}
static void kerning(u8*m,Fam*F,int fi){
  static const u8 H[]={0,1,0,0,0,10,0,30,0,48, 0,1,'D','F','L','T',0,8, 0,4,0,0, 0,0,255,255,0,1,0,0, 0,1,'k','e','r','n',0,8, 0,0, 0,0, 0,0,0,1, 0,0};
  static u8 cl[2][NG],in[NG];static u16 set[NG],own[NG];u8*b=m+KERN,*ll=b+48,*o;int nl=entry(),ng=F->ng;if(!nl)return;
  w16(m+4,1);cpy(m+12,"GPOS",4);w32(m+20,KERN);cpy(b,H,sizeof H);w16(b+40,nl);w16(ll,nl);o=ll+2+2*nl;
  for(int L=0;L<nl;L++){ // each table: single pairs, then pairs of classes
    w16(ll+2+2*L,(int)(o-ll));u8*lk=o,*t=o+10;w16(o,2);w16(o+2,8);w16(o+4,2);int n1,n2,top[2];
    for(int s=0;s<2;s++){u8*c=cl[s];top[s]=1;int p=0;for(int g=0;g<ng;g++){int k=F->kind[g],v=k>0?as(c[F->part[g][0]&0x7fff]):as(p);if(v<0)v=top[s]++;if(k<=0)p=v;c[g]=(u8)v;}} // numbered as they show up; an accented letter goes with its base
    n1=top[0]-1;n2=top[1];w16(lk+8,10);w16(t,2);w16(t+4,4);w16(t+6,0);w16(t+12,n1);w16(t+14,n2);zero(t+16,2*n1*n2);o=t+16+2*n1*n2;
    for(int s=0;s<2;s++){w16(t+8+2*s,(int)(o-t));w16(o,1);w16(o+2,0);w16(o+4,ng);o+=6;for(int g=0;g<ng;g++,o+=2)w16(o,s?cl[1][g]:cl[0][g]?cl[0][g]-1:0);}
    w16(t+2,(int)(o-t));o=cover(o,cl[0],ng);
    for(int i=0;i<n1;i++){u8*q=t+14+2*i*n2;for(int d;(d=entry());){q+=2*d;w16(q,1);if(!fi)kat[nkat++]=(u16)(q-m);}} // where there is something, and then what
    for(int i=0;i<n1*n2;i++){u8*q=t+16+2*i;if(r16(q))w16(q,entry());}
    u8*r=o;w16(lk+6,(int)(r-lk));w16(r,1);w16(r+4,4);w16(r+6,0);int np=0;
    for(int g=0;g<ng;g++){int k=F->kind[g];own[g]=(u16)(k>0?as(in[F->part[g][0]&0x7fff]?2:0):entry());np+=in[g]=own[g]!=0;} // 0: no pairs of its own, 1 some, 2 those of its base, more: those of an earlier letter
    w16(r+8,np);o=r+10+2*np;u8*first=o;np=0;
    for(int g=0;g<ng;g++){int e=own[g];if(!e)continue;if(e>1)set[g]=set[e==2?F->part[g][0]&0x7fff:g-(e-2)];
      else{set[g]=(u16)(o-r);u8*s=o;o+=2;int a=0,x=0;for(int d;(d=entry());a++,o+=4){x+=d;w16(o,x);}w16(s,a);}
      w16(r+10+2*np++,set[g]);}
    for(u8*s=first;s<o;){int a=r16(s);s+=2;for(;a--;s+=4){w16(s+2,entry());if(!fi)kat[nkat++]=(u16)(s+2-m);}}
    w16(r+2,(int)(o-r));o=cover(o,in,ng);}
}
static void both(int a,u8*p,u8*q,int d){w16(p,a+upto(d,K6));w16(q,a+upto(d,K8));}
static void ready(void*p,long n){ // all of that memory in one go is cheaper than page by page (where the system cannot, nothing happens)
  #ifdef __x86_64__
  long r,a=(long)p&-4096;__asm__ volatile("syscall":"=a"(r):"a"(28L),"D"(a),"S"((long)p+n-a),"d"(23L):"rcx","r11","memory");
  #endif
}
int open_face(int fi){
  static u8 list[LISTS+PACK_SLACK];int w=fi==1||fi==2,f=fi<3?0:fi-2;fi=w?1:fi;int c=fi>2?fi-1:fi;Fam*F=fam+f;if(made[fi])return F->ng;if(w)open_face(0);ready(co+c,sizeof*co);for(int i=0;i<1+w;i++)ready(face[fi+i],GLYF+12000);
  u8*m=face[fi];tz_unpack(pack_list[c],list);tq=list;coder(co+c,pack_type[c]);made[fi]=1;
  if(w){u8*a=face[0],*v=face[2];static int da[NG];cpy(m,a,GLYF);cpy(v,a,GLYF);
    for(int g=0;g<F->ng;g++){int o=HMTX+4*g;da[g]=as(F->kind[g]>0?da[F->part[g][0]]:0);both(r16(a+o),m+o,v+o,da[g]);}
    for(int g=0;g<F->ng;g++)for(int j=0;j<2*F->kind[g];j++){int z=off[0][g][j],d=entry();off[1][g][j]=z+upto(d,K6);off[2][g][j]=z+upto(d,K8);}
    for(int i=0;i<nkat;i++){int o=kat[i];both(r16(a+o),m+o,v+o,entry());}
    for(int o=KERN,d;(d=entry());){o+=2*d;both(0,m+o,v+o,entry());} // pairs that only the bolder ones have
    for(int t=1;t<3;t++)for(int o=0,d;(d=entry());){o+=d;d=entry();if(o<NG*8)off[t][o>>3][o&7]+=d;else{u8*p=face[t]+(o<NG*8+KATS?kat[o-NG*8]:o-NG*8-KATS);w16(p,r16(p)+d);}} // what rounding left out
    return F->ng;}
  // which letters there are, in the order in which they are drawn; those nobody writes are pieces of others
  static u16 who[0x3001];zero(who,sizeof who);int ng=F->ng=entry();
  for(int g=1,cp=31;g<ng;g++){int d=entry();if(d==1)continue;cp+=d?d:1;who[cp]=(u16)g;}
  for(int n=entry();n--;){int cp=entry();who[cp]=(u16)entry();}
  int k=0;u8*o=m+CMAP;w16(o,12);for(int cp=0;cp<0x3000;cp++)if(who[cp]){u8*q=o+16+12*k++;w32(q,cp);w32(q+8,who[cp]);while(who[cp+1]==who[cp]+1)cp++;w32(q+4,cp);}w32(o+12,k);
  for(int g=0;g<ng;g++){int k=entry();if(k==5){k=1;F->part[g][0]=0x8000;}F->kind[g]=(int8_t)k;} // 5: one piece, turned half way round
  for(int j=0;j<4;j++)for(int g=0,p=0;g<ng;g++)if(F->kind[g]>j){p+=entry();F->part[g][j]|=(u16)p;}
  for(int g=0,p=0;g<ng;g++){p=as(F->kind[g]>0?r16(m+HMTX+4*(F->part[g][0]&0x7fff)):p);w16(m+HMTX+4*g,p);}
  static int last[NG];zero(last,sizeof last); // a mark goes over the middle of its letter
  for(int s=0;s<2;s++)for(int g=0;g<ng;g++)for(int j=0;j<F->kind[g];j++){int q=F->part[g][j]&0x7fff,z=s?0:r16(m+HMTX+4*(F->part[g][0]&0x7fff))/2,x=as(j?last[q]+z:0);if(j)last[q]=x-z;off[fi][g][2*j+s]=x;}
  if(!fi)nkat=0;kerning(m,F,fi);return ng;
}
#endif
FAST
