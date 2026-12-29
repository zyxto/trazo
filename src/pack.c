// Writes what unpack.c reads. No libc, so that build.sh needs nothing but clang.
//   pack elf PROGRAM OUT        the program linked with link.ld -> the same one, unpacking itself
//   pack c NAME DATA OUT        any file -> a C array (fontpack.py makes the lists of fonts.c with it)
#include <stdint.h>
#include <stddef.h>
typedef uint8_t u8;typedef uint32_t u32;typedef uint64_t u64;
#define NMAX (1<<19)
#define TB 11
#define NDIST 80
#define TRY 300 // how many earlier places are looked at for each byte
void*memcpy(void*d,const void*s,size_t n){void*r=d;__asm__ volatile("rep movsb":"+D"(d),"+S"(s),"+c"(n)::"memory");return r;}
void*memset(void*d,int c,size_t n){void*r=d;__asm__ volatile("rep stosb":"+D"(d),"+c"(n):"a"(c):"memory");return r;}
static long sys(long n,long a,long b,long c){long r;__asm__ volatile("syscall":"=a"(r):"a"(n),"D"(a),"S"(b),"d"(c):"rcx","r11","memory");return r;}
static void die(const char*s){long n=0;while(s[n])n++;sys(1,2,(long)"pack: ",6);sys(1,2,(long)s,n);sys(1,2,(long)"\n",1);sys(231,1,0,0);}
static float lg(float x){union{float f;u32 i;}u={x};int e=(int)(u.i>>23)-127;u.i=(u.i&0x7fffff)|0x3f800000;float m=u.f;return e+((-.33582878f*m+2.f)*m-1.65871022f);} // log2, close enough for prices

// Code lengths: Huffman, with the counts flattened until none is longer than TB
static void lengths(const u32*f,int n,u8*len){
  u32 g[256];memcpy(g,f,n*4);
  for(;;){int id[256],a=0,par[512],dep[512],ok=1;u64 w[512];memset(len,0,n);for(int i=0;i<n;i++)if(g[i])id[a++]=i;if(!a)return;if(a==1){len[id[0]]=1;return;}
    for(int i=1;i<a;i++){int t=id[i],j=i;for(;j&&g[id[j-1]]>g[t];j--)id[j]=id[j-1];id[j]=t;}
    for(int i=0;i<a;i++)w[i]=g[id[i]];int l=0,t=a,e=a;for(;e<2*a-1;e++){w[e]=0;for(int k=0;k<2;k++){int x=l<a&&(t>=e||w[l]<=w[t])?l++:t++;w[e]+=w[x];par[x]=e;}}
    dep[e-1]=0;for(int i=e-2;i>=0;i--){dep[i]=dep[par[i]]+1;if(i<a){len[id[i]]=dep[i];ok&=dep[i]<=TB;}}
    if(ok)return;for(int i=0;i<n;i++)if(g[i])g[i]=g[i]/2+1;}
}
static void number(const u8*len,int n,u32*c){u32 v=0;for(int l=1;l<=TB;l++,v<<=1)for(int i=0;i<n;i++)if(len[i]==l)c[i]=v++;}
typedef struct{u8*o;u64 b;int k;}Bits;
static void put(Bits*w,u32 v,int n){w->b=w->b<<n|v;w->k+=n;while(w->k>=8){w->k-=8;*w->o++=w->b>>w->k;}}
static u8*done(Bits*w){if(w->k)put(w,0,8-w->k);return w->o;}
static int dsym(u32 d,int*g){d--;*g=0;if(d<4)return 1+d;int l=31-__builtin_clz(d);*g=l-2;return 1+((l-1)<<2|(d>>(l-2)&3));}
#define TOKEN(l,m) (((l)<7?(l):7)<<5|((m)-2<31?(m)-2:31))
#define EXTRA(v,top) ((v)<(top)?0:(v)<(top)+255?8:32)

typedef struct{u32 l,m,d;}Seq;static Seq sq[NMAX];static u32 nsq;
static u32 M[NMAX*12][2],ms[NMAX+1]; // for each place, the nearest match of each length worth having
static void matches(const u8*s,u32 n){
  static int head[1<<16],two[1<<16],prev[NMAX];memset(head,-1,sizeof head);memset(two,-1,sizeof two);u32 k=0;
  for(u32 i=0;i<n;i++){ms[i]=k;u32 best=1,room=NMAX*12-24;if(i+1<n){u32 h=s[i]|s[i+1]<<8;if(two[h]>=0&&k<room){M[k][0]=best=2;M[k++][1]=i-two[h];}two[h]=i;}
    if(i+2<n){u32 h=((s[i]|s[i+1]<<8|s[i+2]<<16)*2654435761u)>>16;int left=TRY;for(int c=head[h];c>=0&&left--&&k<room;c=prev[c])if(i+best<n&&s[c+best]==s[i+best]){u32 l=0;while(i+l<n&&s[c+l]==s[i+l])l++;if(l>2000)left=0;
          if(l>best&&l>2){best=l;if(k-ms[i]>=20)k--;M[k][0]=l;M[k++][1]=i-c;}}
      prev[i]=head[h];head[h]=i;}}
  ms[n]=k;
}
typedef struct{u32 L[256],T[256],D[NDIST];}Count;typedef struct{float L[256],T[256],D[NDIST];}Price;
static void count(const u8*s,u32 a,u32 b,Count*c){u32 p=a,last=1;int g;memset(c,0,sizeof*c);for(u32 k=0;k<nsq;k++){Seq q=sq[k];for(u32 j=0;j<q.l;j++)c->L[s[p++]]++;c->T[TOKEN(q.l,q.m)]++;c->D[q.d==last?0:dsym(q.d,&g)]++;last=q.d;p+=q.m;}while(p<b)c->L[s[p++]]++;}
static void price(const u32*f,int n,float*p,int first){float t=0;for(int i=0;i<n;i++)t+=f[i];for(int i=0;i<n;i++){float v=f[i]?lg(t/f[i]):13;v=v>13?13:v<.05f?.05f:v;p[i]=first?v:(p[i]+v)/2;}}
// The cheapest way to write s[a..b): from each place, every literal and match is tried, with the prices of the round before
static void parse(const u8*s,u32 a,u32 b,const Price*P){
  static float cost[NMAX+1];static u32 len[NMAX+1],dist[NMAX+1],last[NMAX+1],run[NMAX+1];for(u32 i=a;i<=b;i++)cost[i]=1e30f;cost[a]=0;run[a]=0;last[a]=1;
  #define TRYM(k,d,c) {u32 m_=(k);float x_=(c)+P->T[TOKEN(l,m_)]+EXTRA(l,7)+EXTRA(m_-2,31);if(x_<cost[i+m_]){cost[i+m_]=x_;len[i+m_]=m_;dist[i+m_]=last[i+m_]=(d);run[i+m_]=0;}}
  for(u32 i=a;i<b;i++){float c=cost[i];u32 l=run[i],r=last[i],from=2;
    float x=c+P->L[s[i]];if(x<cost[i+1]){cost[i+1]=x;len[i+1]=0;run[i+1]=l+1;last[i+1]=r;}
    if(r<=i){u32 m=0;while(i+m<b&&m<60000&&s[i+m]==s[i+m-r])m++;for(u32 k=m>300?m:2;k<=m;k++)TRYM(k,r,c+P->D[0])}
    for(u32 j=ms[i];j<ms[i+1];j++){u32 m=M[j][0],d=M[j][1];if(m>b-i)m=b-i;int g,y=dsym(d,&g);if(d==r){from=m+1;continue;}if(m>300)from=m;for(;from<=m;from++)TRYM(from,d,c+P->D[y]+g)}}
  nsq=0;u32 n=0;for(u32 i=b;i>a;)if(!len[i]){n++;i--;}else{if(nsq)sq[nsq-1].l=n;n=0;sq[nsq++]=(Seq){0,len[i],dist[i]};i-=len[i];}
  if(nsq)sq[nsq-1].l=n;for(u32 x=0,y=nsq;x+1<y;x++){y--;Seq t=sq[x];sq[x]=sq[y];sq[y]=t;}
}
static u8*halves(u8*o,const u8*len,int n){int h=0;*o=0;
  #define HALF(v) {if(h++&1)*o++|=(v)<<4;else *o=(v);}
  for(int i=0;i<n;){int z=0;while(i+z<n&&z<18&&!len[i+z])z++;if(z>2){HALF(15)HALF(z-3)i+=z;}else{HALF(len[i])i++;}}
  return o+(h&1);}
static u8*block(const u8*s,u32 a,u32 b,u8*out,int rounds){ // one block, with its own codes
  static Count c;static Price P;for(int i=0;i<256;i++)P.L[i]=6.5f,P.T[i]=5;for(int i=0;i<NDIST;i++)P.D[i]=i?5:2;
  for(int i=0;i<rounds;i++){parse(s,a,b,&P);count(s,a,b,&c);price(c.L,256,P.L,!i);price(c.T,256,P.T,!i);price(c.D,NDIST,P.D,!i);}
  u8 l[256],t[256],d[NDIST];u32 cl[256],ct[256],cd[NDIST],h[10]={b-a,0,nsq};lengths(c.L,256,l);lengths(c.T,256,t);lengths(c.D,NDIST,d);number(l,256,cl);number(t,256,ct);number(d,NDIST,cd);
  u8*o=halves(halves(halves(out+40,l,256),t,256),d,NDIST);static u8 lit[NMAX];u32 n=0,p=a;
  for(u32 k=0;k<nsq;k++){for(u32 j=0;j<sq[k].l;j++)lit[n++]=s[p++];p+=sq[k].m;}while(p<b)lit[n++]=s[p++];h[1]=n;
  for(int j=0;j<4;j++){Bits w={o};for(u32 i=0;i<n;i++)if(i/5%4==(u32)j)put(&w,cl[lit[i]],l[lit[i]]);h[3+j]=done(&w)-o;o=w.o;}
  {Bits w={o};for(u32 k=0;k<nsq;k++){int y=TOKEN(sq[k].l,sq[k].m);put(&w,ct[y],t[y]);}h[7]=done(&w)-o;o=w.o;}
  {Bits w={o};u32 last=1;for(u32 k=0;k<nsq;k++){int g=0,y=sq[k].d==last?0:dsym(sq[k].d,&g);last=sq[k].d;put(&w,cd[y],d[y]);if(g)put(&w,(last-1)&((1u<<g)-1),g);}h[8]=done(&w)-o;o=w.o;}
  u8*x=o;for(u32 k=0;k<nsq;k++)for(int j=0;j<2;j++){u32 v=j?sq[k].m-2:sq[k].l,top=j?31:7;if(v<top)continue;if(v<top+255)*o++=v-top;else{v+=2*j;*o++=255;*o++=v;*o++=v>>8;*o++=v>>16;}}
  h[9]=o-x;memcpy(out,h,40);return o;
}
static u32 split(const u8*s,u32 a,u32 b,u32*cut,u32 k){ // cuts where two blocks take less than one
  static u8 t[NMAX*2];u32 one=block(s,a,b,t,3)-t,best=one-40,at=0,step=(b-a)/12;if(step<1500)return k;
  for(u32 m=a+step;m+step/2<b;m+=step){u32 v=block(s,a,m,t,3)-t;v+=block(s,m,b,t,3)-t;if(v<best){best=v;at=m;}}
  for(step/=2;at&&step>150;step/=2)for(int g=-1;g<2;g+=2){u32 m=at+g*(int)step;if(m<=a||m>=b)continue;u32 v=block(s,a,m,t,3)-t;v+=block(s,m,b,t,3)-t;if(v<best){best=v;at=m;}}
  if(!at)return k;k=split(s,a,at,cut,k);cut[k++]=at;return split(s,at,b,cut,k);
}
static u32 pack(const u8*s,u32 n,u32 mid,u8*out){static u32 cut[256];matches(s,n);u32 k=0,a=0;if(mid){k=split(s,0,mid,cut,0);cut[k++]=mid;}k=split(s,mid,n,cut,k);cut[k++]=n; // mid: a place where the data changes, if known
  u8*o=out;for(u32 i=0;i<k;i++){o=block(s,a,cut[i],o,25);a=cut[i];}memset(o,0,16);return o+16-out;} // room for reads of 8 bytes past the end

static u8 in[4<<20],img[NMAX+64],out[4<<20];
static long load(const char*f){long fd=sys(2,(long)f,0,0),n=0,r;if(fd<0)die("cannot read the file");while((r=sys(0,fd,(long)(in+n),sizeof in-n))>0)n+=r;sys(3,fd,0,0);return n;}
static void save(const char*f,const u8*p,long n){sys(87,(long)f,0,0);long fd=sys(2,(long)f,01101,0755);if(fd<0)die("cannot write the file");while(n>0){long r=sys(1,fd,(long)p,n);if(r<=0)die("cannot write the file");p+=r;n-=r;}sys(3,fd,0,0);}
static int is(const char*a,const char*b){while(*a&&*a==*b)a++,b++;return *a==*b;}
typedef struct{u32 type,flags;u64 off,va,pa,fsz,msz,align;}Ph;typedef struct{u32 name,type;u64 flags,va,off,size;u32 link,info;u64 align,ent;}Sh;
__attribute__((used)) static void go(long*sp){
  char**v=(char**)(sp+1);if(sp[0]==4&&is(v[1],"elf")){
    load(v[2]);u64 so;memcpy(&so,in+40,8);int ns=in[60]|in[61]<<8,sx=in[62]|in[63]<<8;Sh*S=(Sh*)(in+so);const char*nm=(char*)in+S[sx].off;Sh*raw=0,*text=0,*data=0,*bss=0;
    for(int i=0;i<ns;i++){const char*n=nm+S[i].name;if(is(n,".raw"))raw=S+i;if(is(n,".text"))text=S+i;if(is(n,".data"))data=S+i;if(is(n,".bss"))bss=S+i;}
    if(!raw||!text||!data||!bss)die("the program was not linked with link.ld");
    u64 base=text->va,n=data->va+data->size-base-128,rawend=raw->va+raw->size,end=bss->va+bss->size;if(n>NMAX)die("the program is too big"); // the last 128 are room for the unpacker
    for(int i=0;i<ns;i++)if(S[i].type==1&&S[i].va>=base&&S[i].size)memcpy(img+(S[i].va-base),in+S[i].off,S[i].va+S[i].size-base>n?n-(S[i].va-base):S[i].size);
    const int N=text->size;for(int i=0,next=0;i<N-16;i+=16)for(int j=0;j<16;j++){int p=i+j+1,t;if((img[p-1]&0xfe)!=0xe8||p<=next)continue;memcpy(&t,img+p,4);if(t>=-p&&t<N-p){t+=p;memcpy(img+p,&t,4);}else if(t>=N-p&&t<N){t-=N;memcpy(img+p,&t,4);}next=p+4;} // see boot()
    u64 head=raw->va&4095,at=head+raw->size;memcpy(out,in,64);memcpy(out+head,in+raw->off,raw->size);u64 len=at+pack(img,n,text->size,out+at);if(raw->va-head+len>base)die("the packed piece does not fit under the program");
    Ph p[3]={{1,5,0,raw->va-head,raw->va-head,len,len,4096},{1,6,0,base,base,1,end-base,4096},{0x6474e551,6,0,0,0,0,0,16}};(void)rawend; // the 1 byte is there because some systems do not like empty pieces
    u64 z=0,entry=raw->va,ph=64;memcpy(out+24,&entry,8);memcpy(out+32,&ph,8);memcpy(out+40,&z,8);out[56]=3;out[57]=0;memset(out+58,0,6);if(64+sizeof p>head)die("no room for the headers");memcpy(out+64,p,sizeof p);save(v[3],out,len);
  }else if(sp[0]==5&&is(v[1],"c")){
    long n=load(v[3]);if(n>NMAX)die("too big");u32 k=pack(in,n,0,img);u8*o=out;for(const char*s="const unsigned char ";*s;)*o++=*s++;for(const char*s=v[2];*s;)*o++=*s++;for(const char*s="[]={";*s;)*o++=*s++;
    for(u32 i=0;i<k;i++){int c=img[i];if(c>99)*o++='0'+c/100;if(c>9)*o++='0'+c/10%10;*o++='0'+c%10;*o++=',';}for(const char*s="};\n";*s;)*o++=*s++;save(v[4],out,o-out);
  }else die("pack elf PROGRAM OUT | pack c NAME DATA OUT");
  sys(231,0,0,0);
}
__asm__(".globl _start\n_start: xor %ebp,%ebp\nmov %rsp,%rdi\nand $-64,%rsp\ncall go\n");
