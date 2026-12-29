// Writes the drawings of the built-in fonts, for fontpack.py. The model is src/type.c itself, which here writes instead of reading
//   fontpack NUMS OUT
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define PACKER
#include "../src/type.c"
static struct{u8 o[1<<16],q[1<<16];int n,k;u64 low;double bits;}E,*e=&E;
static void byte(void){if(e->low>>32){int i=e->n-1;while(++e->o[i]==0)i--;}e->o[e->n++]=(u8)(e->low>>24);e->low=(u32)(e->low<<8);}
static void enc(Rd*c,u32 low,double odds){(void)c;e->low+=low;e->bits-=log2(odds);}
static void enc_raw(int n,u32 v){e->bits+=n;while(n--){if(v>>n&1)e->q[e->k>>3]|=128>>(e->k&7);e->k++;}}
static void enc_shift(int s){for(;s;s-=8)byte();}
int main(int c,char**v){
  static int nums[1<<20];FILE*f=fopen(v[1],"rb");if(c<3||!f||!fread(nums,4,1<<20,f))return 1;fclose(f);const int*p=nums+4;
  for(int i=0;i<3;i++){fam[i].ng=*p++;for(int g=0;g<fam[i].ng;g++)fam[i].kind[g]=(int8_t)*p++;}
  static const char*const N[]={"400","600","mono","serif"};static const int F[4]={0,1,3,4};int most=0;f=fopen(v[2],"w");
  for(int i=0;i<4;i++){memset(e,0,sizeof E);in_=p;p+=nums[i];coder(co+i,0);made[F[i]]=1;grow(F[i],NG);for(int j=0;j<4;j++)byte();
    if(in_!=p){puts("out of step");return 1;}int q=(e->k+7)/8;printf("drawings %s %d (%.0f, plain %d)\n",N[i],2+q+e->n,e->bits/8,q);
    fprintf(f,"const unsigned char type_%s[]={",N[i]);fprintf(f,"%d,%d,",(q+2)&255,(q+2)>>8);for(int j=0;j<q;j++)fprintf(f,"%d,",e->q[j]);for(int j=0;j<e->n+4;j++)fprintf(f,"%d,",j<e->n?e->o[j]:0);fputs("};\n",f);} // the plain bits, the rest and 4 more: the reader looks ahead
  for(int i=0;i<5;i++)if((int)gend[i]>most)most=gend[i];if(most>FACE-GLYF){printf("FACE is too small: %d\n",most);return 1;}fclose(f);return 0;
}
