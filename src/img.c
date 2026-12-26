// Trazo image decoding: PNG (every colour type, 1 to 16 bits, interlaced) and JPEG (baseline and
// progressive, any subsampling, EXIF rotation, decoding straight to 1/2, 1/4 or 1/8 size).
// No libc, no allocation: the caller lends one block of memory. A damaged file gives an error or a
// partial picture, never a read or write outside the buffers.
#include "kern.h"
typedef int8_t i8;typedef int16_t i16;
INL u32 b16(const u8*p){return p[0]<<8|p[1];}
INL u32 b32(const u8*p){return b16(p)<<16|b16(p+2);}
typedef struct{u8*p;u64 left;}Pool;
static void*take(Pool*m,u64 n){n=(n+63)&~63ull;if(n>m->left)return 0;void*r=m->p;m->p+=n;m->left-=n;return r;}

// ---------- inflate ----------
typedef struct{const u8*d;u32 n,at,left;u64 b;int k,over;u8*o;u64 on,ocap;}Inf; // reads across IDAT chunks
static int nextbyte(Inf*s){
  while(!s->left){if(s->at+12>s->n)return -1;s->at+=4;if((u64)s->at+8>s->n||b32(s->d+s->at+4)!=0x49444154)return -1;s->left=b32(s->d+s->at);s->at+=8;if(s->left>s->n-s->at)s->left=s->n-s->at;}
  s->left--;return s->d[s->at++];
}
INL void need(Inf*s,int n){if(s->k>=n)return;if(s->left>=8){u64 v;cpy(&v,s->d+s->at,8);s->b|=v<<s->k;int t=(63-s->k)>>3;s->at+=t;s->left-=t;s->k+=t*8;return;}
  while(s->k<=48){int c=nextbyte(s);if(c<0){if(++s->over>16){s->k+=8;return;}c=0;}s->b|=(u64)c<<s->k;s->k+=8;}}
INL u32 bits(Inf*s,int n){need(s,n);u32 v=s->b&((1ull<<n)-1);s->b>>=n;s->k-=n;return v;}
typedef struct{u16 fast[1024],count[16],sym[288];}Huf;
static int hbuild(Huf*h,const u8*len,int n){
  u16 of[16];zero(h->count,32);for(int i=0;i<n;i++)h->count[len[i]]++;h->count[0]=0;int left=1;for(int i=1;i<16;i++){left=left*2-h->count[i];if(left<0)return 1;}
  of[1]=0;for(int i=1;i<15;i++)of[i+1]=of[i]+h->count[i];for(int i=0;i<n;i++)if(len[i])h->sym[of[len[i]]++]=i;
  zero(h->fast,sizeof h->fast);int code=0,k=0;for(int l=1;l<=10;l++){for(int i=0;i<h->count[l];i++,code++,k++){int r=0;for(int j=0;j<l;j++)r|=(code>>j&1)<<(l-1-j);for(;r<1024;r+=1<<l)h->fast[r]=h->sym[k]|l<<12;}code<<=1;}
  return 0;
}
INL int hsym(Inf*s,Huf*h){
  need(s,15);u32 f=h->fast[s->b&1023];if(f){s->b>>=f>>12;s->k-=f>>12;return f&4095;}
  int code=0,first=0,idx=0;for(int l=1;l<16;l++){code|=s->b>>(l-1)&1;int c=h->count[l];if(code-c<first){s->b>>=l;s->k-=l;return h->sym[idx+code-first];}idx+=c;first=(first+c)<<1;code<<=1;}return -1;
}
static int inflate(Inf*s){ // 0 complete, 1 broken (whatever came out stays)
  static const u16 lb[]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258},db[]={1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
  static const u8 lx[]={0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0},dx[]={0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13},ord[]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
  static Huf L,D;
  for(int last=0;!last;){last=bits(s,1);int t=bits(s,2);if(t==3||s->over>8)return 1;
    if(!t){int k=s->k&7;s->b>>=k;s->k-=k;u32 n=bits(s,16);bits(s,16);while(n--&&s->over<9){u32 c=bits(s,8);if(s->on<s->ocap)s->o[s->on++]=c;else return 0;}continue;}
    u8 len[320];if(t==1){for(int i=0;i<288;i++)len[i]=i<144?8:i<256?9:i<280?7:8;hbuild(&L,len,288);for(int i=0;i<30;i++)len[i]=5;hbuild(&D,len,30);}
    else{int nl=bits(s,5)+257,nd=bits(s,5)+1,nc=bits(s,4)+4;zero(len,19);for(int i=0;i<nc;i++)len[ord[i]]=bits(s,3);if(nl>286||nd>30||hbuild(&L,len,19))return 1;
      for(int i=0;i<nl+nd;){int c=hsym(s,&L);if(c<0)return 1;if(c<16){len[i++]=c;continue;}int p=0,r;if(c==16){if(!i)return 1;p=len[i-1];r=3+bits(s,2);}else r=c==17?3+bits(s,3):11+bits(s,7);if(i+r>nl+nd)return 1;while(r--)len[i++]=p;}
      u8 dl[32];cpy(dl,len+nl,nd);if(hbuild(&L,len,nl)||hbuild(&D,dl,nd))return 1;}
    for(;;){
      if(s->left>=32&&s->on+274<=s->ocap){ // Far from both ends: one refill covers a literal or a whole match.
        // K follows the refills of the careful path below, so that it takes over in the same state and a truncated file recovers the same pixels.
        u64 v,b=s->b;int k=s->k,K=k;u32 at=s->at,end=at+s->left-32,on=s->on,lim=s->ocap-274;
        #define EAT(n,m) {if(K<(m))K|=56;K-=n;b>>=n;k-=n;}
        while(at<=end&&on<=lim){cpy(&v,s->d+at,8);b|=v<<k;at+=(63-k)>>3;k|=56;u32 f=L.fast[b&1023];
          if(f&&!(f&256)){EAT(f>>12,15)s->o[on++]=f;f=L.fast[b&1023];if(f&&!(f&256)){EAT(f>>12,15)s->o[on++]=f;}continue;}
          int c=(int)(f&4095)-257;if(!f||c<0||c>28)break;u32 e=L.fast[b&1023]>>12;u64 q=b>>e;u32 l=lb[c]+(q&((1u<<lx[c])-1));q>>=lx[c];u32 g=D.fast[q&1023],z=g&4095;if(!g||z>29)break;
          u32 d=db[z]+(q>>(g>>12)&((1u<<dx[z])-1));if(d>on)break;EAT(e,15)EAT(lx[c],lx[c])EAT(g>>12,15)EAT(dx[z],dx[z])u8*o=s->o+on;on+=l;if(d>=8)for(u32 i=0;i<l;i+=8)cpy(o+i,o+i-d,8);else for(u32 i=0;i<l;i++)o[i]=*(o+i-d);}
        if(K>k){cpy(&v,s->d+at,8);b|=v<<k;}at+=(K-k)/8;s->left-=at-s->at;s->at=at;s->k=K;s->b=b&((1ull<<K)-1);s->on=on;}
      if(s->over>8)return 1;int c=hsym(s,&L);if(c<0)return 1;if(c<256){if(s->on>=s->ocap)return 0;s->o[s->on++]=c;continue;}if(c==256)break;c-=257;if(c>28)return 1;
      u32 l=lb[c]+bits(s,lx[c]);int q=hsym(s,&D);if(q<0||q>29)return 1;u32 d=db[q]+bits(s,dx[q]);if(d>s->on)return 1;if(s->on+l>s->ocap)l=s->ocap-s->on;u8*o=s->o+s->on;s->on+=l;
      if(d>=8&&s->on+8<=s->ocap)for(u32 i=0;i<l;i+=8)cpy(o+i,o+i-d,8);else for(u32 i=0;i<l;i++)o[i]=*(o+i-d);}}
  return 0;
}
// ---------- PNG ----------
INL u32 pm(u32 r,u32 g,u32 b,u32 a){if(a==255)return r|g<<8|b<<16|255u<<24;r=r*a+128;g=g*a+128;b=b*a+128;return (r+(r>>8))>>8|(g+(g>>8))>>8<<8|(b+(b>>8))>>8<<16|a<<24;}
static void unfilter(u8*r,const u8*p,int n,int bp,int f){ // p: previous row, or 0
  if(f==1)for(int i=bp;i<n;i++)r[i]+=r[i-bp];else if(f==2){if(p)for(int i=0;i<n;i++)r[i]+=p[i];}
  else if(f==3)for(int i=0;i<n;i++)r[i]+=((i>=bp?r[i-bp]:0)+(p?p[i]:0))>>1;
  else if(f==4)for(int i=0;i<n;i++){int a=i>=bp?r[i-bp]:0,b=p?p[i]:0,c=i>=bp&&p?p[i-bp]:0,x=b-c,y=a-c,z=x+y;x=x<0?-x:x;y=y<0?-y:y;z=z<0?-z:z;r[i]+=x<=y&&x<=z?a:y<=z?b:c;}
}
typedef struct{int w,h,bd,ct,il,ch,np,nt;const u8*pal,*trns;u32 idat;}Png;
static int png_head(const u8*d,u32 n,Png*p){
  zero(p,sizeof*p);if(n<33||b32(d+12)!=0x49484452)return 1;p->w=b32(d+16);p->h=b32(d+20);p->bd=d[24];p->ct=d[25];p->il=d[28];if(p->w<1||p->h<1||p->w>32768||p->h>32768||p->il>1)return 1;
  int bd=p->bd,ct=p->ct;if(!(bd==8||(bd==16&&ct!=3)||((bd==1||bd==2||bd==4)&&(ct==0||ct==3)))||(ct!=0&&ct!=2&&ct!=3&&ct!=4&&ct!=6))return 1;p->ch=ct==2?3:ct==4?2:ct==6?4:1;
  for(u32 at=33;(u64)at+12<=n;){u32 l=b32(d+at),t=b32(d+at+4);if(t==0x49444154){p->idat=at;break;}if((u64)at+12+l>n)return 1;if(t==0x504c5445){p->pal=d+at+8;p->np=l/3;}if(t==0x74524e53){p->trns=d+at+8;p->nt=l;}at+=12+l;}
  return !p->idat||(ct==3&&!p->pal);
}
static void png_row(const Png*p,const u8*s,u32*o,int w,int step){ // s and o may overlap: read, then write
  int bd=p->bd,ct=p->ct;u32 key[3]={~0u,~0u,~0u};if(p->trns&&ct!=3)for(int i=0;i<(ct==2?3:1)&&i*2+1<p->nt;i++)key[i]=b16(p->trns+2*i);
  if(ct==6&&bd==8){for(int x=0;x<w;x++,s+=4)o[x*step]=pm(s[0],s[1],s[2],s[3]);return;}
  for(int x=0;x<w;x++){u32 v[4];if(bd<8){u32 q=s[x*bd>>3]>>(8-bd-(x*bd&7))&((1<<bd)-1);if(ct==3)v[0]=q;else{u32 g=q*(255/((1<<bd)-1));o[x*step]=pm(g,g,g,q==key[0]?0:255);continue;}}
    else if(bd==8)for(int c=0;c<p->ch;c++)v[c]=*s++;else for(int c=0;c<p->ch;c++,s+=2)v[c]=b16(s);
    if(ct==3){u32 i=v[0];const u8*c=p->pal+3*(i<(u32)p->np?i:0);o[x*step]=pm(c[0],c[1],c[2],p->trns&&i<(u32)p->nt?p->trns[i]:255);continue;}
    int a=255,sh=bd==16?8:0;if(ct==0&&v[0]==key[0])a=0;if(ct==2&&v[0]==key[0]&&v[1]==key[1]&&v[2]==key[2])a=0;if(ct&4)a=v[p->ch-1]>>sh;u32 g=v[0]>>sh;o[x*step]=ct&2?pm(g,v[1]>>sh,v[2]>>sh,a):pm(g,g,g,a);}
}
static int png(const u8*d,u32 n,Pool*m,u32**px,int*W,int*H){
  Png p;if(png_head(d,n,&p))return 1;int w=p.w,h=p.h,bp=MAX(1,p.ch*p.bd/8);u64 rb=((u64)w*p.ch*p.bd+7)/8+1,out=(u64)w*h*4,raw=0;
  static const u8 X0[]={0,4,0,2,0,1,0},Y0[]={0,0,4,0,2,0,1},XS[]={8,8,4,4,2,2,1},YS[]={8,8,8,4,4,2,2};
  if(p.il)for(int i=0;i<7;i++){u64 a=(w-X0[i]+XS[i]-1)/XS[i],b=(h-Y0[i]+YS[i]-1)/YS[i];if(w>X0[i]&&h>Y0[i])raw+=((a*p.ch*p.bd+7)/8+1)*b;}else raw=rb*h;
  u64 T=p.il?out+raw:MAX(out+rb,raw+(u64)w*4);u8*b=take(m,T+16);if(!b)return 3;u32*o=(u32*)b;u8*r=b+T-raw; // the filtered bytes sit at the tail and are eaten row by row from the front
  Inf s={.d=d,.n=n,.at=p.idat+8,.left=MIN(b32(d+p.idat),n-p.idat-8),.o=r,.ocap=raw};bits(&s,16);inflate(&s);if(!s.on)return 1;zero(r+s.on,raw-s.on);if(p.il)zero(b,out);
  if(!p.il){u8*pv=0;for(int y=0;y<h;y++,r+=rb){unfilter(r+1,pv,rb-1,bp,r[0]);
      // the row above is still needed: it is overwritten only once it is two rows behind
      if(y)png_row(&p,pv,o+(u64)(y-1)*w,w,1);pv=r+1;}png_row(&p,pv,o+(u64)(h-1)*w,w,1);}
  else for(int i=0;i<7;i++){if(w<=X0[i]||h<=Y0[i])continue;int a=(w-X0[i]+XS[i]-1)/XS[i],c=(h-Y0[i]+YS[i]-1)/YS[i],q=(a*p.ch*p.bd+7)/8+1;u8*pv=0;for(int y=0;y<c;y++,r+=q){unfilter(r+1,pv,q-1,bp,r[0]);pv=r+1;png_row(&p,pv,o+(u64)(Y0[i]+y*YS[i])*w+X0[i],a,XS[i]);}}
  *px=o;*W=w;*H=h;return 0;
}
// ---------- JPEG ----------
typedef struct{u16 fast[512],maxc[18],del[17];u8 val[256],ok;}JH;
typedef struct{int id,h,v,q,bw,bh,cw,chh,N,pred,dc,ac;i16*co;u8*pl;int st;}JC;
typedef struct{const u8*p,*e;u64 b;int k,dry;}JB;
static const u8 zz[80]={0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63,63,63,63,63,63,63,63,63,63,63,63,63,63,63,63,63};
static void jfill(JB*s){while(s->k<=56){int c=0;if(s->p<s->e){c=*s->p;if(c==255){int q=s->p+1<s->e?s->p[1]:217;if(q){s->dry++;c=0;}else s->p+=2;}else s->p++;}else s->dry++;s->b|=(u64)c<<(56-s->k);s->k+=8;}}
INL u32 jget(JB*s,int n){if(!n)return 0;if(s->k<n)jfill(s);u32 v=s->b>>(64-n);s->b<<=n;s->k-=n;return v;}
INL int jext(JB*s,int n){if(!n)return 0;int v=jget(s,n);return v<1<<(n-1)?v-(1<<n)+1:v;}
INL int jsym(JB*s,JH*h){if(s->k<16)jfill(s);u32 f=h->fast[s->b>>55];if(f){s->b<<=f>>8;s->k-=f>>8;return f&255;}
  u32 t=s->b>>48;for(int l=10;l<17;l++)if((t>>(16-l))<h->maxc[l]){s->b<<=l;s->k-=l;return h->val[((t>>(16-l))+h->del[l])&255];}s->b<<=16;s->k-=16;s->dry+=8;return 0;}
static int jhuff(JH*h,const u8*p,int n){ // returns bytes used, 0 if broken
  if(n<16)return 0;int tot=0,code=0,k=0;for(int i=0;i<16;i++)tot+=p[i];if(tot>256||n<16+tot)return 0;zero(h,sizeof*h);cpy(h->val,p+16,tot);
  for(int l=1;l<=16;l++){h->del[l]=k-code;for(int i=0;i<p[l-1];i++,code++,k++)if(l<=9)for(int z=0;z<1<<(9-l);z++)h->fast[((code<<(9-l))|z)&511]=l<<8|h->val[k];if(code>1<<l)return 0;h->maxc[l]=code;if(p[l-1]==0&&!k)h->maxc[l]=0;code<<=1;}
  h->ok=1;return 16+tot;
}
static void idct(const i16*co,const u16*q,int N,u8*o,int st){ // N: 8 full, 4, 2 or 1 reduced
  int dc=co[0]*q[0];
  if(N==8){u64 any=0;for(int i=0;i<16;i++){u64 v;cpy(&v,co+i*4,8);any|=i?v:v&~0xffffull;}
    if(!any){int v=(((dc<<2)+16)>>5)+128;v=v<0?0:v>255?255:v;for(int y=0;y<8;y++)__builtin_memset(o+(long)y*st,v,8);return;}
    KC(idct8)(co,q,o,st);return;}
  static const float M4[4][4]={{.35355339f,.46193977f,.35355339f,.19134172f},{.35355339f,.19134172f,-.35355339f,-.46193977f},{.35355339f,-.19134172f,-.35355339f,.46193977f},{.35355339f,-.46193977f,.35355339f,-.19134172f}},M2[2][2]={{.35355339f,.35355339f},{.35355339f,-.35355339f}};
  float t[4][4];if(N==1){int v=((dc+4)>>3)+128;*o=v<0?0:v>255?255:v;return;}const float*M=N==4?M4[0]:M2[0];
  for(int v=0;v<N;v++)for(int x=0;x<N;x++){float s=0;for(int u=0;u<N;u++)s+=co[v*8+u]*q[v*8+u]*M[x*N+u];t[v][x]=s;}
  for(int y=0;y<N;y++)for(int x=0;x<N;x++){float s=128.5f;for(int v=0;v<N;v++)s+=t[v][x]*M[y*N+v];o[(long)y*st+x]=s<0?0:s>255?255:(u8)s;}
}
typedef struct{int w,h,prog,nc,ri,adobe,orient,hm,vm,mx,my;JC c[4];u16 q[4][64];JH dc[4],ac[4];int eob;}Jpg;
static int exif(const u8*p,int n){ // orientation tag, 1 when absent
  if(n<14||b32(p)!=0x45786966)return 1;p+=6;n-=6;int le=p[0]=='I';
  #define E2(o) (le?p[o]|p[(o)+1]<<8:(int)b16(p+(o)))
  u32 o=le?(u32)E2(4)|(u32)E2(6)<<16:b32(p+4);if(o>(u32)n-2)return 1;int k=E2(o);for(int i=0;i<k&&(int)o+2+12*i+12<=n;i++){int a=o+2+12*i;if(E2(a)==0x112){int v=E2(a+8);return v>=1&&v<=8?v:1;}}return 1;
}
static int block(Jpg*j,JB*s,JC*c,i16*b,int ss,int se,int ah,int al){
  if(!j->prog){int t=jsym(s,j->dc+c->dc);c->pred+=jext(s,t&15);b[0]=c->pred;JH*h=j->ac+c->ac;for(int k=1;k<64;){int v=jsym(s,h),z=v&15;k+=v>>4;if(!z){if(v!=0xf0)break;k++;continue;}b[zz[k]]=jext(s,z);k++;}return 0;}
  if(!ss){if(ah){if(jget(s,1))b[0]|=1<<al;}else{int t=jsym(s,j->dc+c->dc);c->pred+=jext(s,t&15);b[0]=(i16)((u32)c->pred<<al);}return 0;}
  JH*h=j->ac+c->ac;if(!ah){if(j->eob){j->eob--;return 0;}for(int k=ss;k<=se;){int v=jsym(s,h),r=v>>4,z=v&15;if(!z){if(r<15){j->eob=(1<<r)-1;if(r)j->eob+=jget(s,r);break;}k+=16;continue;}k+=r;b[zz[k]]=(i16)((u32)jext(s,z)<<al);k++;}return 0;}
  int bit=1<<al,k=ss; // refinement: one more bit for what is already there, plus new ones in the gaps
  #define FIX(x) {if(jget(s,1)&&!(x&bit))x+=x>0?bit:-bit;}
  if(!j->eob)while(k<=se){int v=jsym(s,h),r=v>>4,z=v&15,nw=0;if(!z){if(r<15){j->eob=1<<r;if(r)j->eob+=jget(s,r);break;}}else nw=jget(s,1)?bit:-bit;
      while(k<=se){i16*x=b+zz[k++];if(*x)FIX((*x))else{if(!r){*x=nw;break;}r--;}}}
  if(j->eob){for(;k<=se;k++){i16*x=b+zz[k];if(*x)FIX((*x))}j->eob--;}return 0;
}
static const u8*scan(Jpg*j,const u8*p,const u8*e){ // p at the SOS payload; returns where the entropy data ended
  int len=b16(p),n=p[2];if(len<6+2*n||p+len>e||n<1||n>4)return 0;JC*c[4];for(int i=0;i<n;i++){int id=p[3+2*i],t=p[4+2*i];c[i]=0;for(int k=0;k<j->nc;k++)if(j->c[k].id==id)c[i]=j->c+k;if(!c[i])return 0;c[i]->dc=t>>4&3;c[i]->ac=t&3;}
  const u8*q=p+3+2*n;int ss=q[0],se=q[1],ah=q[2]>>4,al=q[2]&15;if(!j->prog){ss=0;se=63;}if(ss>63||se>63||ss>se||al>13||(ss&&n>1))return 0;JB s={p+len,e,0,0,0};int rs=j->ri;j->eob=0;for(int i=0;i<4;i++)j->c[i].pred=0;
  int one=n==1,mx=one?(c[0]->cw+7)/8:j->mx,my=one?(c[0]->chh+7)/8:j->my;i16 tmp[64];
  for(int y=0;y<my;y++)for(int x=0;x<mx;x++){
      if(j->ri&&!rs){s.b=0;s.k=0;s.dry=0;while(s.p+1<e&&!(s.p[0]==255&&s.p[1]>=0xd0&&s.p[1]<=0xd7)){if(s.p[0]==255&&s.p[1]&&s.p[1]!=255)return s.p;s.p++;}s.p+=2;if(s.p>=e)return e;rs=j->ri;j->eob=0;for(int i=0;i<4;i++)j->c[i].pred=0;}
      rs--;for(int i=0;i<n;i++){JC*k=c[i];int bh=one?1:k->h,bv=one?1:k->v;for(int v=0;v<bv;v++)for(int u=0;u<bh;u++){int bx=x*bh+u,by=y*bv+v;
            if(j->prog)block(j,&s,k,k->co+((long)by*k->bw+bx)*64,ss,se,ah,al);else{zero(tmp,128);block(j,&s,k,tmp,0,63,0,0);idct(tmp,j->q[k->q],k->N,k->pl+((long)by*k->st+bx)*k->N,k->st);}}}
      if(s.dry>64&&!j->ri)return s.p;}
  while(s.p+1<e&&!(s.p[0]==255&&s.p[1]&&s.p[1]!=255&&!(s.p[1]>=0xd0&&s.p[1]<=0xd7)))s.p++;return s.p;
}
static int jpg_head(const u8*d,u32 n,Jpg*j,const u8**sos){ // up to the first scan
  const u8*p=d+2,*e=d+n;j->orient=1;j->adobe=-1;j->ri=0;j->nc=0;
  for(;;){while(p<e&&*p!=255)p++;while(p<e&&*p==255)p++;if(p+3>e)return 1;int m=*p++;if(m==0xd8||m==1||(m>=0xd0&&m<=0xd7))continue;if(m==0xd9)return 1;int l=b16(p);if(l<2||p+l>e)return 1;const u8*q=p+2,*z=p+l;
    if(m==0xdb)while(q<z){int t=*q>>4,i=*q&3;q++;if(z-q<(t?128:64))return 1;for(int k=0;k<64;k++){j->q[i][zz[k]]=t?b16(q):*q;q+=t?2:1;}}
    else if(m==0xc4)while(q<z){int i=*q&3,a=*q>>4;q++;int u=jhuff(a?j->ac+i:j->dc+i,q,z-q);if(!u)return 1;q+=u;}
    else if(m==0xdd&&l>=4)j->ri=b16(q);
    else if(m==0xe1){int o=exif(q,z-q);if(o>1)j->orient=o;}
    else if(m==0xee&&l>=14&&b32(q)==0x41646f62)j->adobe=q[11];
    else if(m>=0xc0&&m<=0xcf&&m!=0xc8&&m!=0xcc){if(j->nc)return 1;if(m>0xc2)return 2;j->prog=m==0xc2;if(l<8||q[0]!=8)return 2;j->h=b16(q+1);j->w=b16(q+3);j->nc=q[5];if(!j->w||!j->h)return 1;if(j->nc!=1&&j->nc!=3&&j->nc!=4){j->nc=0;return 2;}if(l<8+3*j->nc)return 1;j->hm=j->vm=1;
      for(int i=0;i<j->nc;i++){JC*c=j->c+i;c->id=q[6+3*i];c->h=q[7+3*i]>>4;c->v=q[7+3*i]&15;c->q=q[8+3*i]&3;if(c->h<1||c->h>4||c->v<1||c->v>4)return 1;j->hm=MAX(j->hm,c->h);j->vm=MAX(j->vm,c->v);}
      if(j->nc==1){j->c[0].h=j->c[0].v=j->hm=j->vm=1;}}
    else if(m==0xda){if(!j->nc)return 1;*sos=p;return 0;}
    p+=l;}
}
static void uprow(const JC*c,int y,int fx,int fy,int w,int h,u8*o,i16*t){ // one full-resolution row of a component, smoothing like libjpeg
  int cw=(w+fx-1)/fx,ch=(h+fy-1)/fy,cy=MIN(y/fy,ch-1);const u8*p=c->pl+(long)cy*c->st;
  if(fx==1&&fy==1){cpy(o,p,w);return;}
  if(fx<=2&&fy<=2&&(fx==1||cw>2)){const u8*q=fy==2?c->pl+(long)(y&1?MIN(cy+1,ch-1):MAX(cy-1,0))*c->st:0;if(fx==1){int b=y&1?2:1;for(int x=0;x<w;x++)o[x]=(p[x]*3+q[x]+b)>>2;}else KC(up2)(o,p,q,t,cw);return;}
  for(int x=0;x<w;x++)o[x]=p[x/fx];
}
static Jpg J;
static int jpg(const u8*d,u32 n,int shift,Pool*m,u32**px,int*OW,int*OH){
  const u8*p,*e=d+n;zero(&J,sizeof J);Jpg*j=&J;int r=jpg_head(d,n,j,&p);if(r)return r;int N=8>>shift,w=(j->w*N+7)/8,h=(j->h*N+7)/8;
  j->mx=(j->w+8*j->hm-1)/(8*j->hm);j->my=(j->h+8*j->vm-1)/(8*j->vm);u64 out=(u64)w*h*4;u32*o=take(m,out);if(!o)return 3;
  for(int i=0;i<j->nc;i++){JC*c=j->c+i;c->bw=j->mx*c->h;c->bh=j->my*c->v;c->cw=(j->w*c->h+j->hm-1)/j->hm;c->chh=(j->h*c->v+j->vm-1)/j->vm;c->N=N<8&&j->hm==2*c->h&&j->vm==2*c->v?2*N:N;c->st=c->bw*c->N;c->pl=take(m,(u64)c->st*c->bh*c->N);if(!c->pl)return 3;__builtin_memset(c->pl,128,(u64)c->st*c->bh*c->N);
    if(j->prog){u64 z=(u64)c->bw*c->bh*128;c->co=take(m,z);if(!c->co)return 3;zero(c->co,z);}}
  for(int g=0;g<200&&p;g++){p=scan(j,p,e);if(!p||p+4>e)break;const u8*sos=0; // tables may change between scans
    for(;;){while(p<e&&*p!=255)p++;while(p<e&&*p==255)p++;if(p+3>e)break;int k=*p++;if(k==0xd9)break;if(k>=0xd0&&k<=0xd8)continue;int l=b16(p);if(l<2||p+l>e)break;const u8*q=p+2,*z=p+l;
      if(k==0xda){sos=p;break;}if(k==0xc4)while(q<z){int i=*q&3,a=*q>>4;q++;int u=jhuff(a?j->ac+i:j->dc+i,q,z-q);if(!u)break;q+=u;}
      else if(k==0xdb)while(q<z){int t=*q>>4,i=*q&3;q++;if(z-q<(t?128:64))break;for(int v=0;v<64;v++){j->q[i][zz[v]]=t?b16(q):*q;q+=t?2:1;}}else if(k==0xdd&&l>=4)j->ri=b16(q);
      p+=l;}p=sos;}
  if(j->prog)for(int i=0;i<j->nc;i++){JC*c=j->c+i;for(int y=0;y<c->bh;y++)for(int x=0;x<c->bw;x++)idct(c->co+((long)y*c->bw+x)*64,j->q[c->q],c->N,c->pl+((long)y*c->st+x)*c->N,c->st);}
  // colour, written through the EXIF rotation
  int t=j->orient,ow=t>4?h:w;long dx=t==1||t==4?1:t<=3?-1:t==5||t==6?ow:-(long)ow,dy=t<=2?ow:t<=4?-(long)ow:t==5||t==8?1:-1,at=t==1?0:t==2?w-1:t==3?(long)w*h-1:t==4?(long)(h-1)*w:t==5?0:t==6?h-1:t==7?(long)w*h-1:(long)(w-1)*h;
  u8*row=take(m,(u64)(w+32)*4);i16*tm=take(m,(u64)(w+64)*2);if(!row||!tm)return 3;u8*R[4];for(int i=0;i<4;i++)R[i]=row+(long)i*(w+32);
  int rgb=j->nc>=3&&(j->adobe==0||(j->adobe<0&&j->c[0].id=='R'&&j->c[1].id=='G'&&j->c[2].id=='B'));if(j->nc==4&&j->adobe<0)rgb=1;
  for(int y=0;y<h;y++){for(int i=0;i<j->nc;i++){JC*c=j->c+i;uprow(c,y,MAX(1,j->hm/c->h*N/c->N),MAX(1,j->vm/c->v*N/c->N),w,h,R[i],tm);}u32*q=o+at+dy*y;
    if(j->nc==1){for(int x=0;x<w;x++,q+=dx)*q=R[0][x]*0x010101u|255u<<24;continue;}
    if(!rgb&&j->nc==3){for(int x=0;x<w;x+=64){u32 b[64];int k=MIN(64,w-x);KC(ycc)(b,R[0]+x,R[1]+x,R[2]+x);if(dx==1)cpy(q+x,b,k*4);else for(int i=0;i<k;i++)q[(x+i)*dx]=b[i];}continue;}
    for(int x=0;x<w;x++,q+=dx){int a=R[0][x],b=R[1][x],c=R[2][x];if(!rgb){int cb=b-128,cr=c-128,g=a+((-22554*cb-46802*cr+32768)>>16);b=a+((116130*cb+32768)>>16);a+=(91881*cr+32768)>>16;c=b;b=g;a=a<0?0:a>255?255:a;b=b<0?0:b>255?255:b;c=c<0?0:c>255?255:c;}
      if(j->nc==4){int k=R[3][x];if(j->adobe<0){a=255-a;b=255-b;c=255-c;k=255-k;}a=a*k/255;b=b*k/255;c=c*k/255;}*q=a|b<<8|c<<16|255u<<24;}}
  *px=o;*OW=ow;*OH=t>4?w:h;return 0;
}
// ---------- entry points ----------
int img_info(const u8*d,u32 n,ImgInfo*o){ // 0 ok, 1 damaged or unknown, 2 a kind that is not supported
  zero(o,sizeof*o);if(n<16)return 1;if(b32(d)==0x89504e47){Png p;if(png_head(d,n,&p))return 1;o->w=p.w;o->h=p.h;o->kind=1;o->alpha=p.ct>=4||p.trns;return 0;}
  if(d[0]==255&&d[1]==0xd8){const u8*s;zero(&J,sizeof J);int r=jpg_head(d,n,&J,&s);if(r)return r;int t=J.orient>4;o->w=t?J.h:J.w;o->h=t?J.w:J.h;o->kind=2;return 0;}
  if(b32(d)==0x52494646||b32(d)==0x47494638||b32(d+4)==0x66747970)return 2;return 1; // WebP, GIF, HEIC/AVIF
}
int img_decode(const u8*d,u32 n,int shift,u8*mem,u64 cap,u32**px,int*w,int*h){ // 3 = not enough memory
  Pool m={mem,cap};if(n<16)return 1;return b32(d)==0x89504e47?png(d,n,&m,px,w,h):jpg(d,n,shift,&m,px,w,h);
}
void img_inflate(const u8*d,u32 n,u8*o,u32 cap){Inf s={.d=d,.n=n,.left=n,.o=o,.ocap=cap};inflate(&s);} // bare Deflate data
