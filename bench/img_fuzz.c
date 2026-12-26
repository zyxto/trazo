// Decodes the given images, then damaged copies of them, under AddressSanitizer: img_fuzz N SEED file...
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/kern.h"
void tz_isa(int);
int main(int c,char**v){int N=atoi(v[1]);srand(atoi(v[2]));u64 cap=48u<<20;int cnt[4]={0};double worst=0;
  for(int i=0;i<N+c-3;i++){const char*fn=v[3+(i<c-3?i:rand()%(c-3))];FILE*f=fopen(fn,"rb");fseek(f,0,2);long n=ftell(f);rewind(f);u8*b=malloc(n);fread(b,1,n,f);fclose(f);
    if(i>=c-3){int m=1+rand()%(rand()%2?4:60),near=rand()%3;for(int k=0;k<m;k++){long p=near?rand()%(n<900?n:900):rand()%n;b[p]=rand()%3?rand():rand()%2?255:0;}if(rand()%5==0)n=1+rand()%n;b=realloc(b,n);}
    u8*mem=aligned_alloc(64,cap);ImgInfo o;int r=img_info(b,n,&o);tz_isa(rand()&1);clock_t t=clock();if(!r){u32*px;int w,h;r=img_decode(b,n,rand()%4,mem,cap,&px,&w,&h);if(!r){volatile u32 s=0;for(long k=0;k<(long)w*h;k+=97)s+=px[k];}}double d=(double)(clock()-t)/CLOCKS_PER_SEC;if(d>worst)worst=d;cnt[r]++;if(i<c-3)printf("%s -> %d %dx%d\n",fn,r,o.w,o.h);free(mem);free(b);}
  printf("bien %d, rechazadas %d, no soportadas %d, sin memoria %d, peor caso %.0f ms\n",cnt[0],cnt[1],cnt[2],cnt[3],worst*1e3);}
