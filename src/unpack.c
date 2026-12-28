// Trazo's own packing, made to be undone very fast (about three times faster than Deflate, and a bit smaller): LZ77 whose
// pieces go in separate Huffman streams, so that the processor always has several to read at once. pack.c writes it.
// The fonts use it, and also the native program itself: see boot() at the end.
#include "kern.h"
#define TB 11   // longest code
#define NDIST 80
// A block: 10 numbers of 32 bits (output size, literals, sequences and the size of each part), code lengths, 4 literal streams,
// tokens, distances and the lengths that do not fit in a token. Bits go from high to low. An output size of 0 ends it all.
typedef u8 v16 __attribute__((vector_size(16),aligned(1),may_alias));
INL void copy16(u8*o,const u8*p){v16 v=*(const v16*)p;*(v16*)o=v;} // reads it all before writing: they may overlap
INL u64 peek(const u8*p,u32 k){u64 v;cpy(&v,p+(k>>3),8);return __builtin_bswap64(v)<<(k&7);}
// Lengths come in halves of a byte; 15 = 3 or more zeros. Each entry says how many bits it takes and what it stands for:
// kind 0: a literal. 1: a token, plain bytes to copy and length of the match. 2: a distance, with the bits that follow it
static const u8*codes(u32*t,const u8*s,int n,int kind){
  u8 len[256];u32 at[TB+2]={0};int h=0;
  #define HALF (h++&1?*s++>>4:*s&15)
  for(int i=0;i<n;){int v=HALF;if(v<15)len[i++]=v;else for(v=HALF+3;v--&&i<n;)len[i++]=0;}
  s+=h&1;for(int i=0;i<n;i++)if(len[i])at[len[i]+1]+=1u<<(TB-len[i]);for(int l=2;l<=TB;l++)at[l]+=at[l-1];
  for(int i=0;i<n;i++){u32 l=len[i],e=l|(u32)i<<8;if(!l)continue;
    if(kind==1){u32 a=i>>5,b=(i&31)+2;e=l|a<<8|b<<16|(u32)(a==7||b==33)<<31;}
    if(kind==2){int v=i-1,g=v<4?0:(v>>2)-1;e=l|(u32)g<<4|(i?v<4?v+1:((4|(v&3))<<g)+1:0)<<10;}
    u32*q=t+at[l],c=1u<<(TB-l);at[l]+=c;while(c--)*q++=e;}
  return s;
}
// o needs PACK_SLACK bytes of room after its end: the literals wait there, ahead of the place where they are needed
void tz_unpack(const u8*s,u8*o){
  static u32 L[1<<TB],T[1<<TB],D[1<<TB];
  for(;;){u32 h[10];cpy(h,s,4);if(!h[0])return;cpy(h,s,40);s=codes(L,s+40,256,0);s=codes(T,s,256,1);s=codes(D,s,NDIST,2);
    u8*const end=o+h[0],*l=end-h[1]+64;const u8*p[7];for(int i=0;i<7;i++){p[i]=s;s+=h[3+i];}
    u32 k[4]={0};u8*w=l;for(u32 n=(h[1]+19)/20;n--;)for(int j=0;j<4;j++){u64 b=peek(p[j],k[j]);u32 t=0; // 4 streams, 5 bytes each in turn
      #define ONE(i) {u32 e=L[b>>(64-TB)];w[i]=e>>8;b<<=e&15;t+=e&15;}
      ONE(0)ONE(1)ONE(2)ONE(3)ONE(4) w+=5;k[j]+=t;}
    const u8*x=p[6];u32 ka=0,kc=0,last=1;
    for(u32 n=h[2];n--;){
      u32 e=T[peek(p[4],ka)>>(64-TB)];ka+=e&15;u32 r=e>>8&255,m=e>>16&255;
      u64 b=peek(p[5],kc);u32 f=D[b>>(64-TB)],g=f>>4&63;b<<=f&15;kc+=(f&15)+g;u32 d=(f>>10)+(u32)(b>>1>>(63-g));d=f>>10?d:last;last=d;
      copy16(o,l);
      if(__builtin_expect((e>>31)|(d<m),0)){ // long, or overlapping itself
        #define MORE(v,top) if(v==top){v+=*x++;if(v==top+255){v=x[0]|x[1]<<8|x[2]<<16;x+=3;}}
        MORE(r,7)MORE(m,33)for(u32 i=16;i<r;i+=16)copy16(o+i,l+i);
        o+=r;l+=r;if(d>=16)for(u32 i=0;i<m;i+=16)copy16(o+i,o+i-d);else for(u32 i=0;i<m;i++)o[i]=*(o+i-d);o+=m;continue;}
      o+=r;l+=r;copy16(o,o-d);copy16(o+16,o+16-d);o+=m;}
    while(o<end)*o++=*l++;}
}
#ifdef BOOT
// The program in the file is this code, the fonts and one packed piece with all the rest: the system lends empty memory
// where that goes, boot() fills it in, makes it executable and read-only, and jumps to it.
#include <emmintrin.h>
extern u8 z_raw_end[],z_text[],z_text_end[],z_ro_end[];extern void _start(void);
static long sys3(long n,long a,long b,long c){long r;__asm__ volatile("syscall":"=a"(r):"a"(n),"D"(a),"S"(b),"d"(c):"rcx","r11","memory");return r;}
__attribute__((used)) static void*boot(void){
  sys3(28,(long)z_text,(z_ro_end-z_text+8191)&-4096,23); // all its memory in one go is cheaper than page by page (where the system cannot, nothing happens)
  tz_unpack(z_raw_end,z_text);
  // Calls and jumps were stored with the place they go to, not with how far it is: the same call then looks the same everywhere
  const int N=z_text_end-z_text;for(int i=0,next=0;i<N-16;i+=16){__m128i v=_mm_loadu_si128((const __m128i*)(z_text+i));
    u32 m=_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_or_si128(v,_mm_set1_epi8(1)),_mm_set1_epi8((char)0xe9)));
    for(;m;m&=m-1){int p=i+__builtin_ctz(m)+1;if(p<=next)continue;int t;cpy(&t,z_text+p,4);if(t>=-p&&t<N){t+=t<0?N:-p;cpy(z_text+p,&t,4);}next=p+4;}}
  if(sys3(10,(long)z_text,z_ro_end-z_text,5)){static const char e[]="this system does not let programs unpack themselves: build trazo with PACK=0\n";sys3(1,2,(long)e,sizeof e-1);sys3(231,1,0,0);}
  return _start;
}
__asm__(".section .boot,\"ax\",@progbits\nmov %rsp,%rbx\nand $-16,%rsp\ncall boot\nmov %rbx,%rsp\njmp *%rax\n.text");
#endif
