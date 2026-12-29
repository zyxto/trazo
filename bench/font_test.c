// Reads src/fonts.c as the engine does and writes the five faces, with everything drawn: FACES.img (see font_test.py). Also says how long it takes
//   (fontpack.py runs it)
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include "../src/kern.h"
#include "../src/type.h"
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1e3+t.tv_nsec/1e6;}
int main(int c,char**v){
  static const int F[4]={0,1,3,4};static const char*const N[]={"Inter 400","Inter 600 and 800","mono","serif"};
  double(*b)[3]=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
  for(int r=0;r<=30;r++){if(r<30&&fork()){wait(0);continue;} // each time in a new process, as when the program starts; the last one, here
    for(int i=0;i<4;i++){double t=now();open_face(F[i]);double u=now();grow(F[i],99);double w=now();grow(F[i],NG);double x=now();double d[3]={u-t,w-u,x-w};for(int j=0;j<3;j++)if(!r||d[j]<b[i][j])b[i][j]=d[j];}
    if(r<30)_exit(0);}
  for(int i=0;i<4;i++)printf("%-18s open %.2f ms, ASCII %.2f, all the rest %.2f\n",N[i],b[i][0],b[i][1],b[i][2]);
  FILE*f=fopen(v[1],"wb");fwrite(face,1,sizeof face,f);fclose(f);
}
