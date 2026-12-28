// The hot loops. Native: compiled once per instruction set, reached through a table. WASM: compiled once.
// Every version must give the same bytes: no fused multiply-add, no reordered float sums.
#include "kern.h"
#ifdef __wasm__
#include <wasm_simd128.h>
#define K_
#else
#include <immintrin.h>
#define K_ static
#define CAT_(a,b) a##b
#define CAT(a,b) CAT_(a,b)
#endif
#ifdef __AVX2__
#define VL 32
#else
#define VL 16
#endif
#define VPX (VL/4)
typedef u8  vb  __attribute__((vector_size(VL)));
typedef u8  vbu __attribute__((vector_size(VL),aligned(1)));
typedef u32 vw  __attribute__((vector_size(VL)));
typedef u32 vwu __attribute__((vector_size(VL),aligned(1)));
typedef u8  vm  __attribute__((vector_size(VPX)));
typedef u8  vmu __attribute__((vector_size(VPX),aligned(1)));
typedef float vf __attribute__((vector_size(VL)));
typedef float vfu __attribute__((vector_size(VL),aligned(4)));
typedef i32 vi  __attribute__((vector_size(VL)));

INL float sq(float x){return __builtin_sqrtf(x);}
INL int ifl(float x){int i=(int)x;return i-(x<(float)i);}

INL vb rep4(vm m){return (vb)(__builtin_convertvector(m,vw)*0x01010101u);}
INL vb alphas(vb s){return (vb)(((vw)s>>24)*0x01010101u);}
INL u32 blend1(u32 d,u32 s,u32 m){ // premultiplied source-over with coverage
  u32 o=0,sa=(s>>24)*m+128;sa=(sa+(sa>>8))>>8;
  for(int i=0;i<32;i+=8){u32 a=((s>>i)&255)*m+128;a=(a+(a>>8))>>8;u32 b=((d>>i)&255)*(255-sa)+128;b=(b+(b>>8))>>8;o|=(a+b)<<i;}return o;
}
INL void lookup(u32*d,const u32*lut,vf t){ // d[i]=lut[(int)t[i]], t already >=0
  t=(vf)((vi)t&(vi)(t>=0.f));vf m=(vf){0}+1023.f;vi k=t<m;vi ix=__builtin_convertvector((vf)(((vi)t&k)|((vi)m&~k)),vi);
  #if VL==32
  *(vwu*)d=(vw)_mm256_i32gather_epi32((const int*)lut,(__m256i)ix,4);
  #else
  d[0]=lut[ix[0]];d[1]=lut[ix[1]];d[2]=lut[ix[2]];d[3]=lut[ix[3]];
  #endif
}
#if VL==32
#define ramp() ((vf){0,1,2,3,4,5,6,7})
#else
#define ramp() ((vf){0,1,2,3})
#endif
INL vf vsqrt(vf x){
  #if VL==32
  return (vf)_mm256_sqrt_ps((__m256)x);
  #elif defined(__wasm__)
  return (vf)wasm_f32x4_sqrt((v128_t)x);
  #else
  return (vf)_mm_sqrt_ps((__m128)x);
  #endif
}
INL void vcpy(void*d_,const void*s_,long n){u8*d=d_;const u8*s=s_;while(n>=VL){*(vbu*)d=*(const vbu*)s;d+=VL;s+=VL;n-=VL;}if(n)cpy(d,s,n);}
K_ void k_fill(u32*d,u32 c,int n){vw v=(vw){0}+c;while(n>=VPX){*(vwu*)d=v;d+=VPX;n-=VPX;}while(n-->0)*d++=c;}
// Interleave-with-zero and high-half multiply: the instruction selection that won in the hand-written
// assembly test (bench/kernel_asm.s), expressed in portable vector C so every target gets it.
typedef u16 hh_ __attribute__((vector_size(VL)));
#if VL==16
#define LO(v) (hh_)__builtin_shufflevector(v,(vb){0},0,16,1,17,2,18,3,19,4,20,5,21,6,22,7,23)
#define HI(v) (hh_)__builtin_shufflevector(v,(vb){0},8,24,9,25,10,26,11,27,12,28,13,29,14,30,15,31)
#ifdef __wasm__
INL vb PK(hh_ a,hh_ b){return (vb)wasm_u8x16_narrow_i16x8((v128_t)a,(v128_t)b);}
INL hh_ mulhi(hh_ a){return (a+(a>>8))>>8;}
#else
INL vb PK(hh_ a,hh_ b){return (vb)_mm_packus_epi16((__m128i)a,(__m128i)b);}
INL hh_ mulhi(hh_ a){return (hh_)_mm_mulhi_epu16((__m128i)a,_mm_set1_epi16(257));}
#endif
#elif VL==32
#define LO(v) (hh_)_mm256_unpacklo_epi8((__m256i)(v),_mm256_setzero_si256())
#define HI(v) (hh_)_mm256_unpackhi_epi8((__m256i)(v),_mm256_setzero_si256())
#define PK(a,b) (vb)_mm256_packus_epi16((__m256i)(a),(__m256i)(b))
INL hh_ mulhi(hh_ a){return (hh_)_mm256_mulhi_epu16((__m256i)a,_mm256_set1_epi16(257));}
#endif
INL vb mul8(vb a,vb b){return PK(mulhi(LO(a)*LO(b)+128),mulhi(HI(a)*HI(b)+128));}
INL void maskv(u32*d,vb s,vb sa,const u8*m){
  vb w=rep4((vm)*(const vmu*)m),x=(vb)*(vwu*)d;*(vwu*)d=(vw)(mul8(s,w)+mul8(x,~mul8(sa,w)));
}
K_ void k_over(u32*d,u32 c,int n){ // constant translucent colour
  vb s=(vb)((vw){0}+c),ia=~alphas(s);
  while(n>=VPX){*(vwu*)d=(vw)(s+mul8((vb)*(vwu*)d,ia));d+=VPX;n-=VPX;}
  while(n-->0){*d=blend1(*d,c,255);d++;}
}
// n is rounded up to a whole vector: rows and masks have zeroed slack for that
K_ void k_mask(u32*d,u32 c,const u8*m,int n){vb s=(vb)((vw){0}+c);vb sa=alphas(s);for(int i=0;i<n;i+=VPX)maskv(d+i,s,sa,m+i);}
K_ void k_masksrc(u32*d,const u32*c,const u8*m,int n){for(int i=0;i<n;i+=VPX){vb s=(vb)*(const vwu*)(c+i);maskv(d+i,s,alphas(s),m+i);}}
K_ void k_oversrc(u32*d,const u32*c,u32 cov,int n){
  vb w=(vb){0}+(u8)cov;while(n>=VPX){vb t=mul8((vb)*(const vwu*)c,w);*(vwu*)d=(vw)(t+mul8((vb)*(vwu*)d,~alphas(t)));d+=VPX;c+=VPX;n-=VPX;}
  while(n-->0){*d=blend1(*d,*c++,cov);d++;}
}
K_ void k_scale(u32*d,const u32*s,u32 a,int n){vb v=(vb){0}+(u8)a;for(int i=0;i<n;i+=VPX)*(vwu*)(d+i)=(vw)mul8((vb)*(const vwu*)(s+i),v);}
K_ void k_lin(u32*d,const u32*l,float b,float g,int n){vf rp=ramp();for(int i=0;i<n;i+=VPX)lookup(d+i,l,b+g*(rp+(float)i));}
// Always in steps of 8 pixels, whatever the vector width, so that every version rounds alike
K_ void k_rad(u32*d,const u32*l,int a,float cx,float rx,float dy,int n){
  for(int k=0;k<8;k+=VPX){vf step=(ramp()+(float)k+(float)a-cx)*rx;for(int i=0;i+k<n;i+=8){vf dx=step+(float)i*rx;lookup(d+i+k,l,vsqrt(dx*dx+dy)*1023.f);}}}
K_ void k_proj(u32*d,const u32*l,const float*c,int n,int rad){
  for(int i=0;i<n;i+=VPX){vf x=ramp()+(float)i,w=1/(c[4]+c[5]*x),u=(c[0]+c[1]*x)*w;if(rad){vf v=(c[2]+c[3]*x)*w;u=vsqrt(u*u+v*v)*1023.f;}lookup(d+i,l,u);}}
INL vf verf(vf x){vi sg=(vi)x&(vi)((vw){0}+0x80000000u);vf a=(vf)((vi)x^sg);vf d=1+(0.278393f+(0.230389f+(0.000972f+0.078108f*a)*a)*a)*a;d*=d;vf r=1-1/(d*d);return (vf)((vi)r|sg);}
K_ void k_shadow(float*d,float*c,float p,float cw,float k,float w,int n){vf p0=ramp()+p;if(k)for(int x=0;x<n;x+=VPX){vf px=p0+(float)x;*(vfu*)(c+x)=verf((px+cw)*k)-verf((px-cw)*k);}for(int x=0;x<n;x+=VPX)*(vfu*)(d+x)+=w**(vfu*)(c+x);}
// Every output is one running sum in a fixed order (centre, then pairs outwards), so any width gives the same floats
INL void conv(float*o,const float*const*u,const float*const*z,const float*c,const float*k,int R,int n){
  int x=0;for(;x+VPX<=n;x+=VPX){vf s=*(const vfu*)(c+x)*k[0];for(int i=1;i<=R;i++)s+=(*(const vfu*)(u[i]+x)+*(const vfu*)(z[i]+x))*k[i];*(vfu*)(o+x)=s;}
  for(;x<n;x++){float s=c[x]*k[0];for(int i=1;i<=R;i++)s+=(u[i][x]+z[i][x])*k[i];o[x]=s;}
}
K_ void k_blur(float*b,float*tmp,float*row,const float*k,int R,int w,int h,int ch){int n=w*ch;const float*u[16],*z[16];
  for(int y=0;y<h;y++){float*p=b+(long)y*n,*q=row+R*ch;cpy(q,p,n*4);for(int i=1;i<=R;i++){for(int c=0;c<ch;c++){q[-i*ch+c]=p[c];q[n+(i-1)*ch+c]=p[n-ch+c];}u[i]=q-i*ch;z[i]=q+i*ch;}
    conv(tmp+(long)y*n,u,z,q,k,R,n);}
  for(int y=0;y<h;y++){for(int i=1;i<=R;i++){u[i]=tmp+(long)MAX(y-i,0)*n;z[i]=tmp+(long)MIN(y+i,h-1)*n;}conv(b+(long)y*n,u,z,tmp+(long)y*n,k,R,n);}
}
typedef float F4 __attribute__((vector_size(16)));typedef i32 I4 __attribute__((vector_size(16)));typedef u8 B16 __attribute__((vector_size(16)));typedef u32 W4 __attribute__((vector_size(16)));
K_ void k_lerp4(float*d,const float*a,const float*b,float k,int n){for(int i=0;i<n;i++){F4 u,v;cpy(&u,a+i*4,16);cpy(&v,b+i*4,16);u=u+(v-u)*k+.5f;cpy(d+i*4,&u,16);}}
K_ void k_backrow(u8*d,const float*t_,int gw,int s,int gx0,int x,int x1){ // a reduced row of colours -> pixels x..x1, bilinear
  const F4*t=(const F4*)t_;float is=1.f/s;
  while(x<x1){float fx=(x+.5f)*is-.5f-gx0;int c=ifl(fx),e=x1;F4 p,q;if(c<0){c=0;fx=0;}if(c>=gw-1){c=gw-1;p=t[c];q=p;}else{p=t[c];q=t[c+1];int z=(int)((c+1+gx0)*s+(s+1)/2);e=MIN(e,MAX(z,x+1));}
    if(fx==0&&c==0)e=MIN(x1,MAX(x+1,(int)(gx0*s+(s+1)/2)));F4 dv=(q-p)*is;p+=(q-p)*(fx-c);
    for(;x<e;x++,d+=4,p+=dv){B16 v=(B16)__builtin_convertvector(p,I4);v=__builtin_shufflevector(v,v,0,4,8,12,0,4,8,12,0,4,8,12,0,4,8,12);u32 w=((W4)v)[0];cpy(d,&w,4);}}
}
K_ void k_expand(u8*o,const float*ln,int s,int tw){ // one reduced row -> tw coverage bytes, linear in 16.16; s is a power of two; writes a little past tw
  #define FX(f) ((int)((f)*65536))
  if(s==1){for(int i=0;i<tw;i+=4){F4 v;cpy(&v,ln+i,16);I4 a=(__builtin_convertvector(v*65536.f,I4)+32768)>>16;B16 b=(B16)a;b=__builtin_shufflevector(b,b,0,4,8,12,0,4,8,12,0,4,8,12,0,4,8,12);u32 w=((W4)b)[0];cpy(o+i,&w,4);}return;}
  int l=FX(ln[0]),x=s/2,sh=__builtin_ctz(s);__builtin_memset(o,(u32)(l+32768)>>16,MIN(x,tw));
  for(int c=1;x<tw;c++,x+=s){int h=FX(ln[c]),d=h-l;d=(d+(d>>31&(s-1)))>>sh;int v=l+d/2+32768;l=h;
    I4 a=v+(I4){0,1,2,3}*d;for(int i=0;i<s;i+=4,a+=d*4){B16 b=(B16)((W4)a>>16);b=__builtin_shufflevector(b,b,0,4,8,12,0,4,8,12,0,4,8,12,0,4,8,12);u32 w=((W4)b)[0];cpy(o+x+i,&w,4);}}
}
// a*b/255 rounded down; the second factor may be flipped (inv=255) to 255-b
K_ void k_mulm(u8*d,const u8*a,const u8*b,u32 inv,int n){
  #pragma clang loop vectorize(enable) interleave(disable)
  for(int i=0;i<n;i++){u16 x=(u16)(a[i]*(u8)(b[i]^inv));d[i]=(u8)((u16)(x+1+(x>>8))>>8);}}
K_ void k_meet(u8*d,const u8*a,const u8*b,int n){ // left and right edges of one row: max(0,a+b-255)
  #pragma clang loop vectorize(enable) interleave(disable)
  for(int i=0;i<n;i++){u8 q=(u8)~b[i];d[i]=a[i]>q?a[i]-q:0;}}
K_ void k_rev(u8*d,const u8*s,int n){int i=0;for(;i+16<=n;i+=16){B16 v;cpy(&v,s+n-16-i,16);v=__builtin_shufflevector(v,v,15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0);cpy(d+i,&v,16);}for(;i<n;i++)d[i]=s[n-1-i];}
// ---------- resizing: 14-bit integer weights, premultiplied RGBA ----------
typedef int16_t S8 __attribute__((vector_size(16)));
#ifdef __wasm__
#define DOT(a,b) (I4)wasm_i32x4_dot_i16x8((v128_t)(a),(v128_t)(b))
#define PKS(a,b) (S8)wasm_i16x8_narrow_i32x4((v128_t)(a),(v128_t)(b))
#define PKU(a,b) (B16)wasm_u8x16_narrow_i16x8((v128_t)(a),(v128_t)(b))
#else
#define DOT(a,b) (I4)_mm_madd_epi16((__m128i)(a),(__m128i)(b))
#define PKS(a,b) (S8)_mm_packs_epi32((__m128i)(a),(__m128i)(b))
#define PKU(a,b) (B16)_mm_packus_epi16((__m128i)(a),(__m128i)(b))
#endif
#define UL(a,b) (S8)__builtin_shufflevector((B16)(a),(B16)(b),0,16,1,17,2,18,3,19,4,20,5,21,6,22,7,23)
#define UH(a,b) (S8)__builtin_shufflevector((B16)(a),(B16)(b),8,24,9,25,10,26,11,27,12,28,13,29,14,30,15,31)
K_ void k_hscale(u32*d,const u32*s,const int*lo,const int16_t*w,int t_,int n){const B16 O={0};
  for(int x=0;x<n;x++,w+=t_){const u32*p=s+lo[x];I4 a={8192,8192,8192,8192};int t=0;
    #if VL==32
    if(t_>=4){__m256i A=_mm256_setzero_si256();const __m256i sh=_mm256_setr_epi8(0,-1,4,-1,1,-1,5,-1,2,-1,6,-1,3,-1,7,-1,0,-1,4,-1,1,-1,5,-1,2,-1,6,-1,3,-1,7,-1);
      for(;t+4<=t_;t+=4){__m256i v=_mm256_permute4x64_epi64(_mm256_castsi128_si256(_mm_loadu_si128((const void*)(p+t))),0x50),q=_mm256_shuffle_epi32(_mm256_permute4x64_epi64(_mm256_castsi128_si256(_mm_loadl_epi64((const void*)(w+t))),0x50),0);
        q=_mm256_blend_epi32(q,_mm256_shuffle_epi32(_mm256_broadcastsi128_si256(_mm_loadl_epi64((const void*)(w+t))),0x55),0xf0);A=_mm256_add_epi32(A,_mm256_madd_epi16(_mm256_shuffle_epi8(v,sh),q));}
      a+=(I4)_mm_add_epi32(_mm256_castsi256_si128(A),_mm256_extracti128_si256(A,1));}
    #endif
    for(;t<t_;t+=2){u64 v;i32 z;cpy(&v,p+t,8);cpy(&z,w+t,4);B16 b=(B16)(u64 __attribute__((vector_size(16)))){v,0};b=__builtin_shufflevector(b,b,0,4,1,5,2,6,3,7,8,8,8,8,8,8,8,8);a+=DOT(UL(b,O),((I4){z,z,z,z}));}
    S8 c=PKS(a>>14,a);d[x]=((W4)PKU(c,c))[0];}
}
K_ void k_vscale(u32*d,const u32*s,int st,const int16_t*w,int t_,int n){int x=0;
  #if VL==32
  for(;x+8<=n;x+=8){__m256i a=_mm256_set1_epi32(8192),b=a,c=a,e=a,O=_mm256_setzero_si256();
    for(int t=0;t<t_;t+=2){const u32*p=s+(u64)t*st+x;__m256i u=_mm256_loadu_si256((const void*)p),v=t+1<t_?_mm256_loadu_si256((const void*)(p+st)):O,l=_mm256_unpacklo_epi8(u,v),h=_mm256_unpackhi_epi8(u,v);i32 z;cpy(&z,w+t,4);__m256i k=_mm256_set1_epi32(z);
      a=_mm256_add_epi32(a,_mm256_madd_epi16(_mm256_unpacklo_epi8(l,O),k));b=_mm256_add_epi32(b,_mm256_madd_epi16(_mm256_unpackhi_epi8(l,O),k));c=_mm256_add_epi32(c,_mm256_madd_epi16(_mm256_unpacklo_epi8(h,O),k));e=_mm256_add_epi32(e,_mm256_madd_epi16(_mm256_unpackhi_epi8(h,O),k));}
    _mm256_storeu_si256((void*)(d+x),_mm256_packus_epi16(_mm256_packs_epi32(_mm256_srai_epi32(a,14),_mm256_srai_epi32(b,14)),_mm256_packs_epi32(_mm256_srai_epi32(c,14),_mm256_srai_epi32(e,14))));}
  #endif
  for(;x<n;x+=4){I4 a={8192,8192,8192,8192},b=a,c=a,e=a;const B16 O={0};for(int t=0;t<t_;t+=2){const u32*p=s+(u64)t*st+x;B16 u,v={0};cpy(&u,p,16);if(t+1<t_)cpy(&v,p+st,16);i32 z;cpy(&z,w+t,4);I4 k={z,z,z,z};S8 l=UL(u,v),h=UH(u,v);
      a+=DOT(UL(l,O),k);b+=DOT(UH(l,O),k);c+=DOT(UL(h,O),k);e+=DOT(UH(h,O),k);}
    B16 r=PKU(PKS(a>>14,b>>14),PKS(c>>14,e>>14));if(x+4<=n)cpy(d+x,&r,16);else cpy(d+x,&r,(n-x)*4);}
}
// ---------- JPEG: the integer IDCT, chroma upsampling and colour conversion of libjpeg, bit for bit ----------
typedef int v8 __attribute__((vector_size(32)));
INL void idct1(v8*c,int sh){
  v8 r=(v8){0}+(1<<(sh-1)),z1=(c[2]+c[6])*4433,t2=z1-c[6]*15137,t3=z1+c[2]*6270,t0=(c[0]+c[4])<<13,t1=(c[0]-c[4])<<13,a=t0+t3+r,d=t0-t3+r,b=t1+t2+r,e=t1-t2+r;
  t0=c[7];t1=c[5];t2=c[3];t3=c[1];v8 z2=t1+t2,z3=t0+t2,z4=t1+t3,z5=(z3+z4)*9633;z1=t0+t3;t0*=2446;t1*=16819;t2*=25172;t3*=12299;z1*=-7373;z2*=-20995;z3=z3*-16069+z5;z4=z4*-3196+z5;t0+=z1+z3;t1+=z2+z4;t2+=z2+z3;t3+=z1+z4;
  c[0]=(a+t3)>>sh;c[7]=(a-t3)>>sh;c[1]=(b+t2)>>sh;c[6]=(b-t2)>>sh;c[2]=(e+t1)>>sh;c[5]=(e-t1)>>sh;c[3]=(d+t0)>>sh;c[4]=(d-t0)>>sh;
}
INL void transpose(v8*c){
  #define SH(a,b,...) __builtin_shufflevector(a,b,__VA_ARGS__)
  v8 t[8];for(int i=0;i<4;i++){t[i*2]=SH(c[i*2],c[i*2+1],0,8,2,10,4,12,6,14);t[i*2+1]=SH(c[i*2],c[i*2+1],1,9,3,11,5,13,7,15);}
  v8 u[8];for(int i=0;i<2;i++)for(int j=0;j<2;j++){u[i*4+j]=SH(t[i*4+j],t[i*4+2+j],0,1,8,9,4,5,12,13);u[i*4+2+j]=SH(t[i*4+j],t[i*4+2+j],2,3,10,11,6,7,14,15);}
  for(int i=0;i<4;i++){c[i]=SH(u[i],u[i+4],0,1,2,3,8,9,10,11);c[i+4]=SH(u[i],u[i+4],4,5,6,7,12,13,14,15);}
}
#ifndef __AVX2__
__attribute__((minsize)) // SSE2 has no 32-bit multiply: this unrolls into a lot of code for little
#endif
K_ void k_idct8(const int16_t*co,const u16*q,u8*o,int st){typedef int16_t h8 __attribute__((vector_size(16)));typedef u16 g8 __attribute__((vector_size(16)));
  v8 c[8];for(int i=0;i<8;i++){h8 a;g8 b;cpy(&a,co+i*8,16);cpy(&b,q+i*8,16);c[i]=__builtin_convertvector(a,v8)*__builtin_convertvector(b,v8);}idct1(c,11);transpose(c);idct1(c,18);transpose(c);
  typedef u8 b32_ __attribute__((vector_size(32)));for(int y=0;y<8;y++){v8 v=c[y]+128;v&=v>0;v8 big=v>255;v=(v&~big)|(big&255);b32_ b=(b32_)v;u8 __attribute__((vector_size(8))) r=__builtin_shufflevector(b,b,0,4,8,12,16,20,24,28);cpy(o+(long)y*st,&r,8);}
}
K_ void k_warp(u32*d,const u32*px,int st,int pw,int ph,const float*c,int n){ // bilinear, edges repeat
  typedef u16 g8 __attribute__((vector_size(16)));typedef float f4 __attribute__((vector_size(16)));const B16 O={0};
  for(int i=0;i<n;i+=4){f4 x=(f4){0,1,2,3}+(float)i,w=256/(c[4]+c[5]*x),u=(c[0]+c[1]*x)*w,v=(c[2]+c[3]*x)*w;
    #define LIM(t,m) ({f4 a_=(f4)((I4)(t)&((t)>=0.f)),b_=(f4){0}+(float)(m);I4 k_=a_<b_;__builtin_convertvector((f4)(((I4)a_&k_)|((I4)b_&~k_)),I4);})
    I4 a=LIM(u,(pw-1)*256),b=LIM(v,(ph-1)*256);
    for(int j=0;j<4&&i+j<n;j++){int X=a[j],Y=b[j],x0=X>>8,y0=Y>>8;const u32*p=px+(long)y0*st+x0,*q=y0+1<ph?p+st:p;B16 s=O,t=O;cpy(&s,p,8);cpy(&t,q,8);u16 fx=X&255,fy=Y&255;
      g8 m=((g8)UL(s,O)*(u16)(256-fy)+(g8)UL(t,O)*fy+128)>>8;g8 e=__builtin_shufflevector(m,m,4,5,6,7,4,5,6,7);m=(m*(u16)(256-fx)+e*fx+128)>>8;d[i+j]=((W4)PKU(m,m))[0];}}
}
// Built-in fonts: big-endian words whose high bytes come first and low bytes after, sign in the lowest
// bit; stored as the difference from font a, or from the point k/1024 of the way from a to b
K_ void k_words(u8*o,const u8*t,const u8*a,const u8*b,int k,int n){ // may write up to 14 bytes past the end
  typedef u8 q8 __attribute__((vector_size(8)));typedef u16 g8 __attribute__((vector_size(16)));typedef int16_t h8 __attribute__((vector_size(16)));
  #define SWAP(x) ((x)<<8|(x)>>8)
  for(int i=0;i<n;i+=8){q8 h,l;cpy(&h,t+i,8);cpy(&l,t+n+i,8);g8 v=__builtin_convertvector(h,g8)<<8|__builtin_convertvector(l,g8);v=v>>1^-(v&1);
    if(a){g8 x;cpy(&x,a+2*i,16);x=SWAP(x);v+=x;if(b){g8 y;cpy(&y,b+2*i,16);y=SWAP(y);v8 p=__builtin_convertvector((h8)x,v8);v+=__builtin_convertvector((__builtin_convertvector((h8)y,v8)-p)*k>>10,g8);}}
    v=SWAP(v);cpy(o+2*i,&v,16);}
}
K_ void k_up2(u8*o,const u8*p,const u8*q,int16_t*t,int n){t++; // twice as wide; q is the nearest other row when it also doubles the height
  int a=1,b=2,sh=2;if(q){a=8;b=7;sh=4;}
  #pragma clang loop vectorize(enable) interleave(disable)
  for(int x=0;x<n;x++)t[x]=q?p[x]*3+q[x]:p[x];
  t[-1]=t[0];t[n]=t[n-1];
  #pragma clang loop vectorize(enable) interleave(disable)
  for(int x=0;x<n;x++){o[2*x]=(u8)((t[x]*3+t[x-1]+a)>>sh);o[2*x+1]=(u8)((t[x]*3+t[x+1]+b)>>sh);}
}
K_ void k_ycc(u32*o,const u8*y,const u8*cb_,const u8*cr_){ // 64 pixels
  for(int x=0;x<64;x+=8){typedef u8 q8 __attribute__((vector_size(8)));q8 a,b,c;cpy(&a,y+x,8);cpy(&b,cb_+x,8);cpy(&c,cr_+x,8);v8 l=__builtin_convertvector(a,v8),cb=__builtin_convertvector(b,v8)-128,cr=__builtin_convertvector(c,v8)-128;
    #define C8(e) ({v8 v_=e;v_&=v_>0;v8 g_=v_>255;(v_&~g_)|(g_&255);})
    v8 r=C8(l+((91881*cr+32768)>>16)),g=C8(l+((-22554*cb-46802*cr+32768)>>16)),d=C8(l+((116130*cb+32768)>>16));d=r|g<<8|d<<16|(v8){0}+(int)(255u<<24);cpy(o+x,&d,32);}
}
// ---------- PNG ----------
#define Z tz_zip
K_ u32 k_crc(const u8*p,u32 n,u32 c){c=~c;
  #ifdef __PCLMUL__ // fold 16 bytes at a time with carry-less multiplication, finish with the table
  if(n>=64){__m128i x=_mm_xor_si128(_mm_loadu_si128((const void*)p),_mm_cvtsi32_si128((int)c));const __m128i k=_mm_set_epi64x(0xccaa009e,0x1751997d0);p+=16;n-=16;
    while(n>=16){x=_mm_xor_si128(_mm_xor_si128(_mm_clmulepi64_si128(x,k,0),_mm_clmulepi64_si128(x,k,0x11)),_mm_loadu_si128((const void*)p));p+=16;n-=16;}
    u8 t[16];_mm_storeu_si128((void*)t,x);c=0;for(int i=0;i<16;i++)c=Z.crct[0][(c^t[i])&255]^c>>8;}
  #endif
  while(n>=8){u32 a,b;cpy(&a,p,4);cpy(&b,p+4,4);a^=c;c=Z.crct[7][a&255]^Z.crct[6][a>>8&255]^Z.crct[5][a>>16&255]^Z.crct[4][a>>24]^Z.crct[3][b&255]^Z.crct[2][b>>8&255]^Z.crct[1][b>>16&255]^Z.crct[0][b>>24];p+=8;n-=8;}while(n--)c=Z.crct[0][(c^*p++)&255]^c>>8;return ~c;}
#define DSYM(d) ((d)<2?(d):({int g_=31-__builtin_clz(d);2*g_+(int)((d)>>(g_-1)&1);})) // d: distance - 1
K_ void k_flush(int last){
  for(int i=0;i<Z.nlit;i++)Z.lf[Z.lit[i]]++;
  for(int i=0;i<Z.nseq;i++){u32 m=Z.seq[i].m;if(m){Z.lf[257+Z.lsym[m>>16]]++;u32 d=(m&0xffff)-1;Z.df[DSYM(d)]++;}}
  tz_head(last);u64 B=Z.bb;int N=Z.bn;u8*o=Z.op;
  #define OUT(x,n) {B|=(u64)(x)<<N;N+=(n);cpy(o,&B,8);o+=N>>3;B>>=N&~7;N&=7;}
  OUT(0,0)u32 le[257],me[259],de[30];for(int i=0;i<256;i++)le[i]=Z.lc[i]|(u32)Z.ll[i]<<16;le[256]=me[0]=0; // code | bits<<16
  for(int l=3;l<259;l++){int s=Z.lsym[l],c=Z.ll[257+s];me[l]=Z.lc[257+s]|(u32)(l-Z.lbase[s])<<c|(u32)(c+Z.lext[s])<<24;} // code and extra bits joined
  for(int i=0;i<30;i++)de[i]=Z.dc[i]|(u32)Z.dl[i]<<16;
  // Each piece is put together apart and then added in one go, so that the processor can prepare several at once
  const u8*p=Z.lit;for(int i=0;i<Z.nseq;i++){int n=Z.seq[i].n;u32 m=Z.seq[i].m;
    #define TWO(p,q) u32 a=le[p],b=le[q];int k=a>>16,j=k+(b>>16);u64 x=(a&0xffff)|(u64)(b&0xffff)<<k;
    for(;n>=3;n-=3,p+=3){TWO(p[0],p[1])u32 c=le[p[2]];x|=(u64)(c&0xffff)<<j;OUT(x,j+(c>>16))}
    TWO(n>0?p[0]:256,n>1?p[1]:256)u32 c=me[m>>16];p+=n;x|=(u64)(c&0xffffff)<<j;OUT(x,j+(c>>24))
    if(m){u32 d=(m&0xffff)-1,q=de[DSYM(d)];int g=d<2?0:30-__builtin_clz(d);x=(q&0xffff)|(u64)(d&((1u<<g)-1))<<(q>>16);OUT(x,(q>>16)+g)}}
  OUT(Z.lc[256],Z.ll[256])Z.op=o;Z.bb=B;Z.bn=N;Z.nseq=Z.nlit=0;zero(Z.lf,sizeof Z.lf);zero(Z.df,sizeof Z.df);
}
INL u32 differ(const u8*p,const u8*q){ // one bit for each byte that is not the same
  vb a=*(const vbu*)p,b=*(const vbu*)q;
  #if VL==32
  return ~(u32)_mm256_movemask_epi8((__m256i)(a==b));
  #elif defined(__wasm__)
  return 0xffff^wasm_i8x16_bitmask((v128_t)(a==b));
  #else
  return 0xffff^_mm_movemask_epi8((__m128i)(a==b));
  #endif
}
INL u64 L8(const u8*p){u64 v;cpy(&v,p,8);return v;}
#define HASH(v) (u32)((v)*0x9E3779B185EBCA87ull>>(64-HB))
// LZ over n filtered bytes at p; 32 KB of history sits just before. hint = distance at which the rasteriser says this row
// repeats an earlier one (0 = unknown): it is tried first. Only 8 equal bytes count as a match: shorter ones take longer to write than they save.
K_ void k_squeeze(u8*p,int n,u32 hint){
  u8*const e=p+n,*const lim=e-8,*an=p;u32 bias=Z.apos+65536-(u32)(size_t)p,rep=hint&&hint<32768&&hint<=Z.apos?hint:1;u32*const ht=Z.ht; // places start past the window: an empty one is always too far
  #define PUSH(w) {long k_=p-an;for(long i_=0;i_<k_;i_+=VL)*(vbu*)(Z.lit+Z.nlit+i_)=*(const vbu*)(an+i_);Z.nlit+=k_;Z.seq[Z.nseq].n=k_;Z.seq[Z.nseq++].m=(w);an=p;}
  #define ROOM if(Z.nseq>SEQS||Z.nlit>LITS-4400)k_flush(0);
  #define SEEN(s) {const u8*s_=(s);ht[HASH(L8(s_))]=(u32)(size_t)s_+bias;}
  while(p<lim){
    u64 v=L8(p);u32 at=(u32)(size_t)p+bias,h=HASH(v),d=at-ht[h];ht[h]=at;const u8*q=p-(d&32767);
    if(__builtin_expect((v!=0)&((L8(q)!=v)|(d>32767))&(L8(p-rep)!=v),1)){p+=1+((p-an)>>4);if(p-an>4000){p=MIN(p,e);ROOM PUSH(0)}continue;}
    long l=0,mx;if(v){if(L8(p-rep)==v)d=rep;mx=MIN(e-p,258);}else{d=1;p+=p[-1]!=0;mx=e-p;} // zeros: the byte before, as far as they go
    for(q=p-d;l<mx;l+=VL){u32 m=differ(p+l,q+l);if(m){l+=__builtin_ctz(m);break;}}l=MIN(l,mx);if(v&&l>64&&!hint)rep=d;
    const u8*s=p+1;while(l>=3){int k=MIN(l,258);ROOM PUSH((u32)k<<16|d)p+=k;an=p;l-=k;}
    if(p<lim){SEEN(s)SEEN(p-2)}}
  p=e;if(p>an){ROOM PUSH(0)}
}
// Adler-32: a += sum, b += weighted sum, whole vectors at a time; exact integers, reduced at the end of each piece
K_ void k_adler(const u8*p,int n){u64 a=Z.ad_a,b=Z.ad_b;
  while(n>=VL){int m=MIN(n,4096)&-VL;n-=m;b+=a*m;vw s={0},r={0},q={0};
    #if VL==32
    const __m256i w=_mm256_set_epi8(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32),one=_mm256_set1_epi16(1);
    for(;m;m-=32,p+=32){__m256i x=_mm256_loadu_si256((const void*)p);r+=s;s+=(vw)_mm256_sad_epu8(x,_mm256_setzero_si256());q+=(vw)_mm256_madd_epi16(_mm256_maddubs_epi16(x,w),one);}
    #else
    for(;m;m-=16,p+=16){vb x=(vb)*(const vbu*)p;hh_ l=LO(x),h=HI(x);r+=s;
      #ifdef __wasm__
      const v128_t wl=wasm_i16x8_make(16,15,14,13,12,11,10,9),wh=wasm_i16x8_make(8,7,6,5,4,3,2,1);s+=(vw)wasm_u32x4_extadd_pairwise_u16x8((v128_t)(l+h));q+=(vw)wasm_i32x4_dot_i16x8((v128_t)l,wl)+(vw)wasm_i32x4_dot_i16x8((v128_t)h,wh);
      #else
      const __m128i wl=_mm_set_epi16(9,10,11,12,13,14,15,16),wh=_mm_set_epi16(1,2,3,4,5,6,7,8);s+=(vw)_mm_sad_epu8((__m128i)x,_mm_setzero_si128());q+=(vw)_mm_madd_epi16((__m128i)l,wl)+(vw)_mm_madd_epi16((__m128i)h,wh);
      #endif
    }
    #endif
    for(int i=0;i<VPX;i++){a+=s[i];b+=(u64)r[i]*VL+q[i];}a%=65521;b%=65521;}
  while(n--){a+=*p++;b+=a;}Z.ad_a=a%65521;Z.ad_b=b%65521;}
K_ void k_filter(u8*o,const u32*c,const u32*p,int w){
  *o++=2;int i=0;static const u32 none[64];
  #if VL==32
  const __m256i s=_mm256_setr_epi8(0,1,2,4,5,6,8,9,10,12,13,14,-1,-1,-1,-1,0,1,2,4,5,6,8,9,10,12,13,14,-1,-1,-1,-1),g=_mm256_setr_epi32(0,1,2,4,5,6,7,7);
  for(;i+8<=w;i+=8,o+=24){__m256i x=_mm256_loadu_si256((const void*)(c+i));x=_mm256_sub_epi8(x,_mm256_loadu_si256((const void*)(p?p+i:none)));_mm256_storeu_si256((void*)o,_mm256_permutevar8x32_epi32(_mm256_shuffle_epi8(x,s),g));}
  #endif
  for(;i+4<=w;i+=4,o+=12){B16 x,y;cpy(&x,c+i,16);cpy(&y,p?p+i:none,16);x-=y;x=__builtin_shufflevector(x,x,0,1,2,4,5,6,8,9,10,12,13,14,-1,-1,-1,-1);cpy(o,&x,16);}
  for(;i<w;i++){u32 a=c[i],b=p?p[i]:0;for(int k=0;k<24;k+=8)*o++=(u8)((a>>k)-(b>>k));}
}
#ifndef __wasm__
#define X(r,n,a) k_##n,
const Kern CAT(tz_k,SUF)={KERNELS(X)};
#endif
