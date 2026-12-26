#include <stdio.h>
#include <string.h>
#include <time.h>
#include <stdint.h>
typedef uint8_t u8;typedef uint32_t u32;
void kmask_asm(u32*,u32,const u8*,int);
#define D(s) void tz_kmask##s(u32*,u32,const u8*,int);
D(_sse2)D(_avx2)D(_avx512)
static void scalar(u32*d,u32 c,const u8*m,int n){
  #pragma clang loop vectorize(disable) unroll(disable)
  for(int i=0;i<n;i++){u32 s=c,o=0,sa=(s>>24)*m[i]+128;sa=(sa+(sa>>8))>>8;
    #pragma clang loop vectorize(disable)
    for(int k=0;k<32;k+=8){u32 a=((s>>k)&255)*m[i]+128;a=(a+(a>>8))>>8;u32 b=((d[i]>>k)&255)*(255-sa)+128;b=(b+(b>>8))>>8;o|=(a+b)<<k;}d[i]=o;}}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1e9+t.tv_nsec;}
int main(void){static u32 d[1024]__attribute__((aligned(64))),ref[1024];static u8 m[1024];u32 x=1;for(int i=0;i<1024;i++){x=x*1103515245+12345;m[i]=x>>16;}
  struct{const char*n;void(*f)(u32*,u32,const u8*,int);}t[]={{"C escalar",scalar},{"C vectorial sse2",tz_kmask_sse2},{"C vectorial avx2",tz_kmask_avx2},{"C vectorial avx512",tz_kmask_avx512},{"ensamblador avx512",kmask_asm}};
  for(int k=0;k<5;k++){for(int i=0;i<1024;i++)d[i]=0xff000000u|i*4099;t[k].f(d,0xff3366cc,m,1024);if(!k)memcpy(ref,d,4096);int ok=!memcmp(ref,d,4096);double best=1e18;for(int r=0;r<400;r++){double a=now();for(int j=0;j<100;j++)t[k].f(d,0xff3366cc,m,1024);double b=now()-a;if(b<best)best=b;}printf("%-22s %.3f ns/px  iguales=%d\n",t[k].n,best/102400,ok);}}
