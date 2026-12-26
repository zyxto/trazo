// Native front end: no libc, raw Linux syscalls, picks the best engine build for this CPU.
#include <stdint.h>
#include <stddef.h>
typedef uint8_t u8;typedef uint32_t u32;
void*memcpy(void*d,const void*s,size_t n){void*r=d;__asm__ volatile("rep movsb":"+D"(d),"+S"(s),"+c"(n)::"memory");return r;}
void*memset(void*d,int c,size_t n){void*r=d;__asm__ volatile("rep stosb":"+D"(d),"+c"(n):"a"(c):"memory");return r;}
void*memmove(void*d,const void*s,size_t n){u8*a=d;const u8*b=s;if(a<=b||a>=b+n)return memcpy(d,s,n);while(n--)a[n]=b[n];return d;}
int memcmp(const void*a,const void*b,size_t n){const u8*x=a,*y=b;for(;n--;x++,y++)if(*x!=*y)return *x-*y;return 0;}
static long sys(long n,long a,long b,long c,long d){long r;register long r10 __asm__("r10")=d;__asm__ volatile("syscall":"=a"(r):"a"(n),"D"(a),"S"(b),"d"(c),"r"(r10):"rcx","r11","memory");return r;}
u32*tz_render(const char*,int,int);u8*tz_png(const char*,int,int);char*tz_report(int);u32 tz_n(void),tz_mn(void);u8*tz_in(void);void tz_cold(void),tz_isa(int),tz_hook(int(*)(const char*,int));void tz_fhook(int(*)(const char*,int,u32,int));int tz_lastfont(void),tz_has(const u8*,u32,u32),tz_font(const char*,int,const u8*,u32),tz_img(const char*,int,const u8*,u32);
static void cpuid(u32 l,u32 s,u32*r){__asm__("cpuid":"=a"(r[0]),"=b"(r[1]),"=c"(r[2]),"=d"(r[3]):"a"(l),"c"(s));}
static int level(void){u32 r[4],x,y;cpuid(0,0,r);u32 mx=r[0];cpuid(1,0,r);if(!(r[2]>>27&1)||!(r[2]>>1&1)||mx<7)return 0;__asm__("xgetbv":"=a"(x),"=d"(y):"c"(0));if((x&6)!=6)return 0;u32 fma=r[2]>>12&1;cpuid(7,0,r);
  return (r[1]>>5&1)&&fma&&(r[1]>>8&1);}
extern const char spec_txt[],spec_end[];
__asm__(".section .rodata\nspec_txt:.incbin \"src/spec.txt\"\nspec_end:.byte 0\n.text");
static int sl(const char*s){int n=0;while(s[n])n++;return n;}
static int is(const char*a,const char*b){while(*a&&*a==*b)a++,b++;return *a==*b;}
static void wr(int fd,const void*p,long n){const char*c=p;while(n>0){long r=sys(1,fd,(long)c,n,0);if(r<=0)return;c+=r;n-=r;}}
static void say(const char*s){wr(2,s,sl(s));}
static void num(long v){char b[24];int i=24;do b[--i]='0'+v%10;while(v/=10);wr(1,b+i,24-i);}
static long now(void){long t[2];sys(228,1,(long)t,0,0);return t[0]*1000000000L+t[1];}
static int slurp(const char*f,u8*b,int cap){int fd=is(f,"-")?0:(int)sys(2,(long)f,0,0,0);if(fd<0)return -1;int n=0;long r;while(n<cap&&(r=sys(0,fd,(long)(b+n),cap-n,0))>0)n+=r;if(fd)sys(3,fd,0,0,0);return n;}
static long mm(long len,long fd){register long r10 __asm__("r10")=2,r8 __asm__("r8")=fd,r9 __asm__("r9")=0;long r;__asm__ volatile("syscall":"=a"(r):"a"(9L),"D"(0L),"S"(len),"d"(1L),"r"(r10),"r"(r8),"r"(r9):"rcx","r11","memory");return r;}
static long mapfile(const char*f,long*len){long fd=sys(2,(long)f,0,0,0);*len=fd<0?-1:sys(8,fd,0,2,0);long p=*len>0&&*len<(1L<<31)?mm(*len,fd):-1;if(fd>=0)sys(3,fd,0,0,0);return p<0&&p>-4096?0:p;}
static const char*idir;
static int find(const char*n,int k){ // @name.jpg inside the -i folder; names cannot hold a slash, so nothing outside it
  static char p[4200];int i=0;if(!idir||*n=='.')return 1;for(const char*c=idir;*c&&i<4000;)p[i++]=*c++;if(i&&p[i-1]!='/')p[i++]='/';for(int j=0;j<k&&j<64;j++){if(n[j]=='/')return 1;p[i++]=n[j];}p[i]=0;long l,a=mapfile(p,&l);return !a||tz_img(n,k,(const u8*)a,(u32)l);}
static int addimg(const char*a){ // NAME=picture or a folder
  int n=0;while(a[n]&&a[n]!='=')n++;if(!a[n]){idir=a;return 0;}long l,p=mapfile(a+n+1,&l);int r=p?tz_img(a,n,(const u8*)p,(u32)l):4;if(!r)return 0;
  say("image ");say(a);say(r==1?": damaged or not a picture\n":r==2?": only JPEG and PNG work\n":r==3?": bad name (letters, digits, . - _) or too many\n":": cannot read the file\n");return 1;}
// ---------- fonts from files, folders and the system ----------
// -f file, -f folder/ and -f system fill a list of files. They are looked into only when a design names a font that is
// not there, or when no loaded font has a letter. The plainest style is tried first, always in the same order.
typedef struct{const char*path;const u8*d;long n;u8 grp,rank,bad,id;}FF; // id: its number in the engine, once some design needed it for its letters
static FF ff[8192];static int nff,sorted;static char paths[1<<20];static int npaths;static const char*fdirs[36];static int nfd;static const char*home;
static int low(int c){return c>='A'&&c<='Z'?c+32:c;}
static int alnum(int c){c=low(c);return (c>='a'&&c<='z')||(c>='0'&&c<='9');}
static int hasw(const char*s,const char*w){for(;*s;s++){int i=0;while(w[i]&&low(s[i])==w[i])i++;if(!w[i])return 1;}return 0;}
static const char*base(const char*p){const char*b=p;for(;*p;p++)if(*p=='/')b=p+1;return b;}
static int isfont(const char*p){int n=sl(p);return n>4&&(hasw(p+n-4,".ttf")||hasw(p+n-4,".ttc")||hasw(p+n-4,".otf"));}
static void addfile(const char*p,int grp){
  int n=sl(p)+1;if(nff>=8192||npaths+n>(int)sizeof paths)return;char*q=paths+npaths;memcpy(q,p,n);npaths+=n;const char*b=base(q);static const struct{const char*w;int r;}W[]={{"italic",8},{"oblique",8},{"bold",4},{"black",4},{"heavy",4},{"light",2},{"thin",2},{"medium",2},{"cond",2},{"mono",2},{"unifont",8},{"dejavu",1},{"droid",1},{"serif",1},{"looped",1},{"rashi",1},{"kufi",1},{"nastaliq",1},{"display",1}};
  int r=0;for(u32 i=0;i<sizeof W/sizeof*W;i++)if(hasw(b,W[i].w))r+=W[i].r;ff[nff++]=(FF){q,0,0,grp,r,0,0};sorted=0;}
static void walk(char*p,int n,int grp,int depth){ // p: a folder, with room to write after it
  long fd=sys(2,(long)p,0200000,0,0);if(fd<0)return;if(n&&p[n-1]!='/')p[n++]='/';char b[8192] __attribute__((aligned(8)));long r;
  while((r=sys(217,fd,(long)b,sizeof b,0))>0)for(long o=0;o<r;){u8*e=(u8*)b+o;const char*s=(char*)e+19;int k=sl(s),t=e[18];o+=e[16]|e[17]<<8;if(*s=='.'||n+k>4000)continue;memcpy(p+n,s,k+1);
      if(isfont(s))addfile(p,grp);else if((t==4||!t)&&depth<8)walk(p,n+k,grp,depth+1);}
  sys(3,fd,0,0,0);}
static int before(const FF*a,const FF*b){if(a->grp!=b->grp)return a->grp<b->grp;if(a->rank!=b->rank)return a->rank<b->rank;const char*x=a->path,*y=b->path;while(*x&&*x==*y)x++,y++;return (u8)*x<(u8)*y;}
static void fontlist(void){
  static char p[4200];static int done;for(;done<nfd;done++){int k=sl(fdirs[done]);if(k<4000){memcpy(p,fdirs[done],k+1);if(k==6&&is(p,"system")){
        static const char*const D[]={"~/.local/share/fonts","~/.fonts","/usr/local/share/fonts","/usr/share/fonts","~/.nix-profile/share/fonts","/run/current-system/sw/share/X11/fonts","/usr/lib/firefox/fonts","/snap/firefox/current/usr/lib/firefox/fonts"}; // Firefox brings colour emoji
        for(u32 i=0;i<sizeof D/sizeof*D;i++){const char*s=D[i];int h=0;if(*s=='~'){if(!home||(h=sl(home))>2000)continue;memcpy(p,home,h);s++;}memcpy(p+h,s,sl(s)+1);walk(p,h+sl(s),100,0);}}
      else walk(p,k,done+1,0);}}
  if(!sorted)for(int g=nff/2;g;g/=2)for(int i=g;i<nff;i++){FF t=ff[i];int j=i;for(;j>=g&&before(&t,ff+j-g);j-=g)ff[j]=ff[j-g];ff[j]=t;}
  sorted=1;}
static int open_(FF*f){if(!f->d&&!f->bad){f->d=(const u8*)mapfile(f->path,&f->n);if(!f->d||f->n>=1L<<30)f->bad=1;}return f->d!=0;}
static u32 rd(const FF*f,u32 o,int n){u32 v=0;while(n--)v=v<<8|((long)o<f->n?f->d[o]:0),o++;return v;}
static int squash(char*o,const char*s,int n){int k=0;for(int i=0;i<n&&s[i]&&s[i]!='['&&k<63;i++)if(alnum(s[i]))o[k++]=low(s[i]);o[k]=0;return k;} // letters and digits only: Noto Sans = noto-sans = NotoSans
static int plain(const char*s){return !*s||is(s,"regular")||is(s,"book")||is(s,"roman")||is(s,"normal")||is(s,"r");}
static int called(const char*have,const char*want){while(*want&&*have==*want)have++,want++;return !*want&&plain(have);}
static int names(const FF*f,const char*want){ // the names written inside the file: family and style, or the full name
  u32 o=rd(f,0,4)==0x74746366?rd(f,12,4):0,t=0;int n=rd(f,o+4,2);for(int i=0;i<n;i++)if(rd(f,o+12+16*i,4)==0x6e616d65)t=rd(f,o+20+16*i,4);if(!t)return 0;
  char fam[2][64]={{0}},sty[2][64]={{0}};n=rd(f,t+2,2);u32 at=t+rd(f,t+4,2);for(int i=0;i<n;i++){u32 r=t+6+12*i;int pl=rd(f,r,2),id=rd(f,r+6,2),len=rd(f,r+8,2),w=pl==1?1:2;if(id!=1&&id!=2&&id!=4&&id!=16&&id!=17)continue;if(pl==3&&(rd(f,r+4,2)&0x3ff)!=9)continue; // in English
    char s[64],q[64];int k=0;for(int j=0;j+w<=len&&k<63;j+=w){u32 c=rd(f,at+rd(f,r+10,2)+j,w);if(c<128&&c)s[k++]=c;}s[k]=0;squash(q,s,k);if(id==4){if(is(q,want))return 1;continue;}memcpy(id==1?fam[0]:id==2?sty[0]:id==16?fam[1]:sty[1],q,64);}
  for(int k=0;k<2;k++)if(*fam[k]&&is(fam[k],want)&&plain(sty[k]))return 1;return 0;}
static int fixed(const FF*f){u32 o=rd(f,0,4)==0x74746366?rd(f,12,4):0;int n=rd(f,o+4,2);for(int i=0;i<n;i++)if(rd(f,o+12+16*i,4)==0x706f7374)return rd(f,rd(f,o+20+16*i,4)+12,4)!=0;return 0;} // all letters as wide
static int stem(const char*b){int n=sl(b);while(n&&b[n]!='.')n--;return n;}
static int fontfind(const char*name,int n,u32 c,int colour){
  if(!nfd&&!nff)return 0;fontlist();
  if(n){char want[64],q[64];if(!squash(want,name,n))return 0;int bad=0;
    for(int pass=0;pass<2;pass++)for(int i=0;i<nff;i++){FF*f=ff+i;const char*b=base(f->path);if(!pass){squash(q,b,stem(b));if(!called(q,want))continue;}if(!open_(f)||(pass&&!names(f,want)))continue;int r=tz_font(name,n,f->d,(u32)f->n);if(!r)return tz_lastfont();bad|=r==1||r==2;}
    return bad?-1:0;}
  static struct{u32 key;int id;}seen[1024];u32 key=c|(u32)colour<<31,h=key*2654435761u>>22;if(seen[h].key==key)return seen[h].id;int id=0;
  for(int i=0;i<2*nff&&!id;i++){FF*f=ff+i%nff;if(!open_(f)||f->bad)continue;int r=tz_has(f->d,(u32)f->n,c);if(r<0)f->bad=1;if(r<=colour||fixed(f)!=i/nff)continue; // monospaced ones last
    if(!f->id){char nm[16]="_";int k=1;for(int v=i%nff+1;v;v/=10)nm[k++]='0'+v%10;if(!tz_font(nm,k,f->d,(u32)f->n))f->id=tz_lastfont();}id=f->id;break;}
  seen[h].key=key;seen[h].id=id;return id;}
static int addfont(const char*a){ // NAME=file.ttf, file.ttf, a folder, or system
  int n=0;while(a[n]&&a[n]!='=')n++;const char*file=a[n]?a+n+1:a;char nm[32];
  if(!a[n]){long fd=is(a,"system")?0:sys(2,(long)a,0200000,0,0);if(fd>=0){if(fd)sys(3,fd,0,0,0);if(nfd<36)fdirs[nfd++]=a;return 0;}
    const char*b=base(a);int k=0,m=stem(b);for(int i=0;i<m&&b[i]!='['&&k<30;i++)if(alnum(b[i])||b[i]=='-'||b[i]=='_')nm[k++]=b[i];if(!k)nm[k++]='f';nm[k]=0;n=k;}
  long l,p=mapfile(file,&l);const char*why="cannot read the file";if(p&&l<(1L<<30)){int r=tz_font(a==file?nm:a,n,(const u8*)p,(u32)l);if(!r){if(a==file)addfile(a,0);return 0;}why=r==2?"only TrueType outlines (.ttf) work, not CFF, WOFF, bitmaps or COLR version 1":r==1?"not a valid font":"bad name (letters, digits, - and _) or too many fonts";}
  say("font ");say(a);say(": ");say(why);say("\n");return 1;}
static int save(const char*f,const void*p,long n){int fd=is(f,"-")?1:(int)sys(2,(long)f,0101|01000,0644,0);if(fd<0)return 1;wr(fd,p,n);if(fd!=1)sys(3,fd,0,0,0);return 0;}
static int one(const char*in,const char*out,int check,int boxes,int quiet){
  u8*s=tz_in();int n=slurp(in,s,1<<20);if(n<0){say("cannot read ");say(in);say("\n");return 1;}
  int fd=out&&is(out,"-")?2:1;u8*p=out?tz_png((char*)s,n,check):(u8*)tz_render((char*)s,n,check);
  if(!p||!quiet){char*m=tz_report(boxes);wr(fd,m,tz_mn());}if(!p)return 1;
  if(out&&save(out,p,tz_n())){say("cannot write ");say(out);say("\n");return 1;}return 0;}
__attribute__((used)) static void go(long*sp){
  int ac=(int)sp[0];char**av=(char**)(sp+1);int lv=level(),check=1,boxes=0,quiet=0,jobs=0,bench=0,cold=0;const char*f[4096];int nf=0;for(char**v=av+ac+1;*v;v++)if((*v)[0]=='H'&&(*v)[1]=='O'&&(*v)[2]=='M'&&(*v)[3]=='E'&&(*v)[4]=='=')home=*v+5;const char*fo[32];int no=0;const char*io[72];int ni=0;const char*dir=0;
  for(int i=1;i<ac;i++){char*a=av[i];if(is(a,"spec")){wr(1,spec_txt,spec_end-spec_txt);sys(60,0,0,0,0);}
    else if(is(a,"-q")){quiet=1;check=0;}else if(is(a,"-b"))boxes=1;else if(is(a,"--cold"))cold=1;
    else if(is(a,"--isa")&&i+1<ac){i++;if(is(av[i],"sse2"))lv=0;}
    else if(is(a,"--bench")&&i+1<ac){bench=0;for(char*c=av[++i];*c;c++)bench=bench*10+*c-'0';}
    else if(is(a,"-j")&&i+1<ac){for(char*c=av[++i];*c;c++)jobs=jobs*10+*c-'0';}
    else if(is(a,"-d")&&i+1<ac)dir=av[++i];else if(is(a,"-f")&&i+1<ac){i++;if(no<32)fo[no++]=av[i];}else if(is(a,"-i")&&i+1<ac){i++;if(ni<72)io[ni++]=av[i];}else if(nf<4096)f[nf++]=a;}
  tz_isa(lv);
  if(!nf){say("trazo in.tz [out.png]   render and report problems (- = stdin/stdout)\ntrazo -d outdir [-j 8] a.tz b.tz ...\ntrazo spec              the language\n -b boxes  -q quiet, no checks  --bench N  -f file.ttf | -f folder | -f system | -f NAME=file.ttf  -i NAME=photo.jpg | -i folder  --isa sse2|avx2\n");sys(60,1,0,0,0);}
  for(int i=0;i<no;i++)if(addfont(fo[i]))sys(60,1,0,0,0);
  tz_hook(find);tz_fhook(fontfind);for(int i=0;i<ni;i++)if(addimg(io[i]))sys(60,1,0,0,0);
  if(bench){u8*s=tz_in();int n=slurp(f[0],s,1<<20);if(!tz_png((char*)s,n,0)){wr(1,tz_report(0),tz_mn());sys(60,1,0,0,0);}
    long br=1L<<60,bp=br,sr=0,spn=0;for(int i=0;i<bench;i++){if(cold)tz_cold();long t=now();tz_render((char*)s,n,0);long u=now();if(cold)tz_cold();long v=now();tz_png((char*)s,n,0);long x=now();sr+=u-t;spn+=x-v;if(u-t<br)br=u-t;if(x-v<bp)bp=x-v;}
    wr(1,lv?"avx2":"sse2",4);wr(1," pixels_us mean ",16);num(sr/bench/1000);wr(1," min ",5);num(br/1000);wr(1," | png_us mean ",15);num(spn/bench/1000);wr(1," min ",5);num(bp/1000);wr(1," bytes ",7);num(tz_n());wr(1,"\n",1);sys(60,0,0,0,0);}
  int rc=0;
  if(dir){static char path[4096];if(jobs<1)jobs=1;int me=0;for(int j=1;j<jobs;j++)if(!sys(57,0,0,0,0)){me=j;break;}
    for(int i=me;i<nf;i+=jobs){int k=0;for(const char*c=dir;*c&&k<3000;)path[k++]=*c++;path[k++]='/';const char*b=f[i];for(const char*c=b;*c;c++)if(*c=='/')b=c+1;int st=k,dot=-1;for(;*b&&k<4000;b++){if(*b=='.')dot=k;path[k++]=*b;}if(dot>st)k=dot;memcpy(path+k,".png",5);rc|=one(f[i],path,check,boxes,quiet);}
    if(!me){int st;for(int j=1;j<jobs;j++){st=0;sys(61,-1,(long)&st,0,0);rc|=st!=0;}}}
  else rc=one(f[0],nf>1?f[1]:0,check,boxes,quiet);
  sys(231,rc,0,0,0);
}
__asm__(".globl _start\n_start: xor %ebp,%ebp\nmov %rsp,%rdi\nand $-64,%rsp\ncall go\nud2\n");
