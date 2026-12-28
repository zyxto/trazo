// Trazo text shaping: bidirectional text, Arabic joining, ligatures and mark placement.
// Included by engine.c. Reads OpenType GDEF, GSUB and GPOS straight from the font bytes, never past
// their end. Covers the scripts that need no syllable reordering: Latin, Greek, Cyrillic, Hebrew,
// Arabic (with Persian, Urdu and Nastaliq fonts), Thai and Lao. Rules follow the OpenType spec; where the spec is silent
// they follow HarfBuzz, which bench/shape_test.c compares against glyph by glyph.
#include "uni.h"
static int uget(const u16*s,int n,u32 c){int lo=0,hi=n-1;while(lo<hi){int m=(lo+hi+1)/2;if(s[m]<=c)lo=m;else hi=m-1;}return lo;}
static int ubidi(u32 c){return c>0xffff?(c>=0x10800&&c<0x11000?1:0):ub_v[uget(ub_s,ub_n,c)];}
static int umark(u32 c){return c<0x300||c>0xffff?0:um_v[uget(um_s,um_n,c)];}
static int ujoin(u32 c){return c==0x200d?4:c<0x600||c>=0x900?0:uj_v[uget(uj_s,uj_n,c)];} // U T R D C L
static int uign(u32 c){return c==0xad||c==0x34f||c==0x61c||(c>=0x200b&&c<=0x200f)||(c>=0x202a&&c<=0x202e)||(c>=0x2060&&c<=0x206f)||(c>=0xfe00&&c<=0xfe0f)||c==0xfeff;}
static u32 mirror(u32 c){static const u16 m[]={'(',')','<','>','[',']','{','}',0xab,0xbb,0x2039,0x203a,0x2045,0x2046,0x207d,0x207e,0x208d,0x208e,0x2264,0x2265,0x2329,0x232a,0x27e8,0x27e9,0x3008,0x3009,0x300a,0x300b,0x300c,0x300d};
  for(u32 i=0;i<sizeof m/2;i++)if(m[i]==c)return m[i^1];return c;}

// ---------- coverage and class tables ----------
static int cov_(u32 c,u32 g){
  int lo=0,hi=(int)G16(c+2)-1,f=G16(c);if(f==1){while(lo<=hi){int m=(lo+hi)/2;u32 v=G16(c+4+2*m);if(v==g)return m;if(v<g)lo=m+1;else hi=m-1;}return -1;}
  if(f==2)while(lo<=hi){int m=(lo+hi)/2;u32 r=c+4+6*m;if(g<G16(r))hi=m-1;else if(g>G16(r+2))lo=m+1;else return G16(r+4)+g-G16(r);}return -1;
}
static int cdef(u32 c,u32 g){
  int f=G16(c);if(f==1){u32 s=G16(c+2);return g>=s&&g<s+G16(c+4)?(int)G16(c+6+2*(g-s)):0;}
  if(f==2){int lo=0,hi=(int)G16(c+2)-1;while(lo<=hi){int m=(lo+hi)/2;u32 r=c+4+6*m;if(g<G16(r))hi=m-1;else if(g>G16(r+2))lo=m+1;else return G16(r+4);}}return 0;
}
// ---------- shaping buffer ----------
enum{K_BASE=2,K_LIG=4,K_MARK=8};                                  // same bits as the lookup "ignore" flags
enum{F_IGN=1,F_ZWJ=2,F_ZWNJ=4,F_MULT=8,F_LBASE=16,F_UMARK=32,F_HID=64,F_MN=128};
typedef struct{u32 cp;u16 g,mt,cc;u8 k,fl,act,lid,lc,ln;i32 adv,dx,dy;int16_t ch;u8 at;int cl;}SG;
#define SMAX 6144
static SG sb[SMAX+64];static int sn;
typedef struct{u64 bl;u16 lk;u8 act,manual,stage;}PL;
typedef struct{int ng,np,st;u32 gs,gp;PL g[384],p[384];}Plan;
static Plan plans[8];static int pkey[8],plann; // pkey: what each one is for
static u32 gdc,gdm,gds;                                           // GDEF: glyph classes, mark classes, mark sets
static struct{u32 tab,flag,mset;int pos,rtl,act,manual,ops,idx,depth;u8 lid;}C_;
INL u32 lcomp(SG*s){return s->fl&F_LBASE?0:s->lc;}
INL u32 ncomp(SG*s){return s->k==K_LIG&&(s->fl&F_LBASE)?s->ln:1;}
static void setk(SG*s){if(!gdc)return;int c=cdef(gdc,s->g);s->k=c==1?K_BASE:c==2?K_LIG:c==3?K_MARK:0;s->mt=c==3&&gdm?cdef(gdm,s->g):0;}
static void subst(SG*s,u32 g,int guess){s->g=g;s->fl&=~F_IGN;if(gdc)setk(s);else if(guess)s->k=guess;}
// 0 = look at it, 1 = invisible to this lookup, 2 = skip unless it matches (joiners and the like)
INL int skip_(SG*s,int ctx){
  if(s->k&C_.flag&14)return 1;
  if(s->k==K_MARK){if(C_.flag&16){if(cov_(C_.mset,s->g)<0)return 1;}else if((C_.flag&0xff00)&&(C_.flag>>8&255)!=s->mt)return 1;}
  if((s->fl&F_IGN)&&(C_.pos||ctx||!(s->fl&F_ZWNJ))&&(ctx||!C_.manual||!(s->fl&F_ZWJ))&&(C_.pos||!(s->fl&F_HID)))return 2;
  return 0;
}
enum{M_ANY,M_GLYPH,M_CLASS,M_COV};
INL int mat(int kind,u32 base,u32 v,u32 g){return kind==M_GLYPH?v==g:kind==M_CLASS?(u32)cdef(base,g)==v:cov_(base+v,g)>=0;}
static int step(int i,int dir,int ctx,int kind,u32 base,u32 v){ // next glyph this lookup sees, or -1
  for(i+=dir;i>=0&&i<sn;i+=dir){C_.ops--;SG*s=sb+i;int k=skip_(s,ctx);if(k==1)continue;
    int no=!ctx&&C_.act&&s->act!=C_.act,m=no?0:kind==M_ANY?2:mat(kind,base,v,s->g);if(m==1||(m==2&&!k))return i;if(!k)return -1;}
  return -1;
}
static int input(int n,u32 vals,int kind,u32 base,int*mp,int*end,int*tot){ // the glyph sequence starting at C_.idx
  if(n<1||n>64)return 0;SG*f=sb+C_.idx;u32 fid=f->lid,fc=lcomp(f);int lb=0,t=0,i=C_.idx;mp[0]=i;
  for(int k=1;k<n;k++){i=step(i,1,0,kind,base,G16(vals+2*(k-1)));if(i<0)return 0;mp[k]=i;u32 id=sb[i].lid,c=lcomp(sb+i);
    if(fid&&fc){if(id!=fid||c!=fc){if(!lb){lb=1;int j=C_.idx;while(j&&sb[j-1].lid==fid){j--;if(!lcomp(sb+j)){if(skip_(sb+j,0)==1)lb=2;break;}}}if(lb==1)return 0;}}
    else if(id&&c&&id!=fid)return 0;
    t+=(sb[i].fl&F_MULT)&&c?0:ncomp(sb+i);}
  *end=i+1;if(tot)*tot=t+ncomp(f);return 1;
}
static void gap(int at,int d){ // open (d>0) or close (d<0) d slots at `at`
  if(d>0){for(int i=sn-1;i>=at;i--)sb[i+d]=sb[i];}else for(int i=at-d;i<sn;i++)sb[i+d]=sb[i];sn+=d;
}
static u8 newid(void){if(!++C_.lid)C_.lid=1;return C_.lid;}
static void ligate(int n,int*mp,u32 g,int tot){
  int marks=1;for(int i=1;i<n;i++)if(sb[mp[i]].k!=K_MARK)marks=0;int k0=sb[mp[0]].k,lig=!(marks&&(k0==K_BASE||k0==K_MARK)),mlig=marks&&k0==K_MARK;
  SG*s=sb+C_.idx;u8 id=lig?newid():0;u32 lid=s->lid;int nc=ncomp(s),far=nc;
  if(lig){s->lid=id;s->ln=tot;s->lc=0;s->fl|=F_LBASE;s->fl&=~F_MN;}
  subst(s,g,lig?K_LIG:0);s->fl&=~F_MULT;int at=C_.idx+1,del=0;
  #define RE(q) {int c=lcomp(q);if(!c)c=nc;(q)->lid=id;(q)->lc=far-nc+MIN(c,nc);(q)->fl&=~F_LBASE;}
  for(int i=1;i<n;i++){int m=mp[i]-del;for(;at<m;at++)if(lig)RE(sb+at)lid=sb[at].lid;nc=(sb[at].fl&F_MULT)&&lcomp(sb+at)?0:ncomp(sb+at);far+=nc;gap(at,-1);del++;}
  if(!mlig&&lid)for(int i=at;i<sn;i++){if(sb[i].lid!=lid||!lcomp(sb+i))break;C_.ops--;RE(sb+i)}
  C_.idx=at;
}
static int apply(u32 lookup);
static int nested(int n,int*mp,int end,int nrec,u32 rec){ // run the lookups a context rule asks for
  for(int r=0;r<nrec;r++,rec+=4){C_.ops--;int i=G16(rec);if(i>=n||mp[i]>=sn||C_.ops<0||C_.depth>=8)continue;int was=sn;C_.idx=mp[i];
    u32 fl=C_.flag,ms_=C_.mset,ll=C_.tab+G16(C_.tab+8),l=G16(rec+2);if(l>=G16(ll))continue;C_.depth++;int ok=apply(ll+G16(ll+2+2*l));C_.depth--;C_.flag=fl;C_.mset=ms_;
    int d=sn-was;if(!ok||!d)continue;end+=d;if(end<mp[i]){d+=mp[i]-end;end=mp[i];}int nx=i+1;
    if(d>0){if(n+d>64)break;}else{d=MAX(d,nx-n);nx-=d;}
    if(d>0)for(int k=n-1;k>=nx;k--)mp[k+d]=mp[k];else for(int k=nx;k<n;k++)mp[k+d]=mp[k];
    nx+=d;n+=d;for(int k=i+1;k<nx;k++)mp[k]=mp[k-1]+1;for(;nx<n;nx++)mp[nx]+=d;}
  C_.idx=MAX(end,0);return 1;
}
typedef struct{int kb,ki,kl;u32 bb,bi,bl;}Kinds;
LEAN int rule(int nb,u32 b,int ni,u32 in,int na,u32 a,int nr,u32 rec,Kinds*k){
  int mp[128],end;if(!input(ni,in,k->ki,k->bi,mp,&end,0))return 0;
  int j=end-1;for(int i=0;i<na;i++){j=step(j,1,1,k->kl,k->bl,G16(a+2*i));if(j<0)return 0;}
  j=C_.idx;for(int i=0;i<nb;i++){j=step(j,-1,1,k->kb,k->bb,G16(b+2*i));if(j<0)return 0;}
  return nested(ni,mp,end,nr,rec);
}
static int context(u32 s,int chain){
  int f=G16(s);u32 g=sb[C_.idx].g;Kinds k={M_GLYPH,M_GLYPH,M_GLYPH,0,0,0};u32 set;
  if(f==3){k=(Kinds){M_COV,M_COV,M_COV,s,s,s};
    if(!chain){int n=G16(s+2);if(cov_(s+G16(s+6),g)<0)return 0;return rule(0,0,n,s+8,0,0,G16(s+4),s+6+2*n,&k);}
    int nb=G16(s+2);u32 i=s+4+2*nb;int ni=G16(i);u32 a=i+2+2*ni;int na=G16(a);u32 r=a+2+2*na;if(!ni||cov_(s+G16(i+2),g)<0)return 0;return rule(nb,s+4,ni,i+4,na,a+2,G16(r),r+2,&k);}
  int c=cov_(s+G16(s+2),g);if(c<0)return 0;
  if(f==1){if(c>=(int)G16(s+4))return 0;set=G16(s+6+2*c);}
  else if(f==2){if(chain){k=(Kinds){M_CLASS,M_CLASS,M_CLASS,s+G16(s+4),s+G16(s+6),s+G16(s+8)};c=cdef(k.bi,g);if(c>=(int)G16(s+10))return 0;set=G16(s+12+2*c);}
    else{k.ki=M_CLASS;k.bi=s+G16(s+4);c=cdef(k.bi,g);if(c>=(int)G16(s+6))return 0;set=G16(s+8+2*c);}}
  else return 0;
  if(!set)return 0;set+=s;int n=G16(set);for(int i=0;i<n&&C_.ops>0;i++){u32 r=set+G16(set+2+2*i);C_.ops--;
    if(!chain){int ni=G16(r);if(ni&&rule(0,0,ni,r+4,0,0,G16(r+2),r+2+2*ni,&k))return 1;continue;}
    int nb=G16(r);u32 q=r+2+2*nb;int ni=G16(q);if(!ni)continue;u32 a=q+2*ni;int na=G16(a);u32 z=a+2+2*na;if(rule(nb,r+2,ni,q+2,na,a+2,G16(z),z+2,&k))return 1;}
  return 0;
}
static int sub(int t,u32 s){ // GSUB, one subtable at C_.idx
  SG*b=sb+C_.idx;if(t==5||t==6)return context(s,t==6);int f=G16(s),c=cov_(s+G16(s+2),b->g);if(c<0)return 0;
  if(t==1){if(f==1)subst(b,(b->g+G16(s+4))&0xffff,0);else{if(f!=2||c>=(int)G16(s+4))return 0;subst(b,G16(s+6+2*c),0);}C_.idx++;return 1;}
  if(t==3){if(c>=(int)G16(s+4))return 0;u32 a=s+G16(s+6+2*c);if(!G16(a))return 0;subst(b,G16(a+2),0);C_.idx++;return 1;}
  if(t==2){if(c>=(int)G16(s+4))return 0;u32 q=s+G16(s+6+2*c);int n=G16(q);if(n==1){subst(b,G16(q+2),0);C_.idx++;return 1;}
    if(!n){gap(C_.idx,-1);return 1;}if(sn+n-1>SMAX){C_.ops=-1;return 0;}SG o=*b;gap(C_.idx+1,n-1);
    for(int i=0;i<n;i++){SG*x=sb+C_.idx+i;*x=o;if(!o.lid){x->lc=i;x->fl&=~F_LBASE;}subst(x,G16(q+2+2*i),o.k==K_LIG?K_BASE:0);x->fl|=F_MULT;}C_.idx+=n;return 1;}
  if(t==4){if(c>=(int)G16(s+4))return 0;u32 q=s+G16(s+6+2*c);int n=G16(q),mp[64],end,tot;for(int i=0;i<n&&C_.ops>0;i++){u32 l=q+G16(q+2+2*i);C_.ops--;int m=G16(l+2);
      if(m==1){subst(b,G16(l),0);C_.idx++;return 1;}if(input(m,l+4,M_GLYPH,0,mp,&end,&tot)){ligate(m,mp,G16(l),tot);return 1;}}return 0;}
  if(t==8){int nb=G16(s+4),j=C_.idx;for(int i=0;i<nb;i++){j=step(j,-1,1,M_COV,s,G16(s+6+2*i));if(j<0)return 0;}u32 a=s+6+2*nb;int na=G16(a);j=C_.idx;for(int i=0;i<na;i++){j=step(j,1,1,M_COV,s,G16(a+2+2*i));if(j<0)return 0;}
    a+=2+2*na;if(c>=(int)G16(a))return 0;subst(b,G16(a+2+2*c),0);return 1;}
  return 0;
}
static u32 value(u32 p,int f,SG*s){if(f&1){s->dx+=(int16_t)G16(p);p+=2;}if(f&2){s->dy+=(int16_t)G16(p);p+=2;}if(f&4){s->adv+=(int16_t)G16(p);p+=2;}return p;}
INL int bits(int f){return 2*__builtin_popcount(f&255);}
static int attach(u32 marr,int mi,u32 base,u32 row,int nc,int j){ // hang the current mark from glyph j; row = its anchors, offsets from base
  if(mi>=(int)G16(marr))return 0;u32 r=marr+2+4*mi;int c=G16(r);if(c>=nc)return 0;u32 b=G16(row+2*c),m=marr+G16(r+2);if(!b)return 0;b+=base;
  int y=sb[j].dy;for(int q=j,k=64;k--&&sb[q].ch&&sb[q].at==2;){q+=sb[q].ch;if(q<0||q>=sn)break;y+=sb[q].dy;} // height is fixed now, even if a later lookup moves j
  SG*o=sb+C_.idx++;o->dx=(int16_t)G16(b+2)-(int16_t)G16(m+2);o->dy=(int16_t)G16(b+4)-(int16_t)G16(m+4)+y;o->at=1;o->ch=j-(int)(o-sb);return 1;
}
static int baseof(u32 bcov){ // the glyph a mark sits on: back over marks and all but the first piece of a split glyph
  C_.flag=8;for(int j=C_.idx;j>0;j--){C_.ops--;SG*s=sb+j-1;int k=skip_(s,0);if(k)continue;
    int acc=!(s->fl&F_MULT)||!lcomp(s)||j==1||s[-1].k==K_MARK||!(s[-1].fl&F_MULT)||s->lid!=s[-1].lid||lcomp(s)!=lcomp(s-1)+1;
    if(!acc&&cov_(bcov,s->g)<0)continue;return j-1;}return -1;
}
static int place_(int t,u32 s){ // GPOS, one subtable at C_.idx
  if(t==7||t==8)return context(s,t==8);SG*b=sb+C_.idx;int f=G16(s),c=cov_(s+G16(s+2),b->g);if(c<0)return 0;
  if(t==1){int v=G16(s+4);if(f==2){if(c>=(int)G16(s+6))return 0;value(s+8+c*bits(v),v,b);}else value(s+6,v,b);C_.idx++;return 1;}
  if(t==2){int j=step(C_.idx,1,0,M_ANY,0,0);if(j<0)return 0;int f1=G16(s+4),f2=G16(s+6),z=bits(f1)+bits(f2);u32 r=0;
    if(f==1){if(c>=(int)G16(s+8))return 0;u32 q=s+G16(s+10+2*c);int lo=0,hi=(int)G16(q)-1;while(lo<=hi){int m=(lo+hi)/2;u32 p=q+2+m*(2+z),v=G16(p);if(v==sb[j].g){r=p+2;break;}if(v<sb[j].g)lo=m+1;else hi=m-1;}}
    else if(f==2){int c1=cdef(s+G16(s+8),b->g),c2=cdef(s+G16(s+10),sb[j].g),n2=G16(s+14);if(c1<(int)G16(s+12)&&c2<n2)r=s+16+(c1*n2+c2)*z;}
    if(!r)return 0;value(r,f1,b);value(r+bits(f1),f2,sb+j);C_.idx=j+(f2?1:0);return 1;}
  if(t==3){if(c>=(int)G16(s+4))return 0;u32 en=G16(s+6+4*c);if(!en)return 0;int i=step(C_.idx,-1,0,M_ANY,0,0),j=C_.idx;if(i<0)return 0;int p=cov_(s+G16(s+2),sb[i].g);if(p<0||p>=(int)G16(s+4))return 0;u32 ex=G16(s+8+4*p);if(!ex)return 0;
    en+=s;ex+=s;int nx=(int16_t)G16(en+2),ny=(int16_t)G16(en+4),xx=(int16_t)G16(ex+2),xy=(int16_t)G16(ex+4);
    if(C_.rtl){int d=xx+sb[i].dx;sb[i].adv-=d;sb[i].dx-=d;sb[j].adv=nx+sb[j].dx;}else{sb[i].adv=xx+sb[i].dx;int d=nx+sb[j].dx;sb[j].adv-=d;sb[j].dx-=d;}
    int ch=i,pa=j,dy=ny-xy;if(!(C_.flag&1)){ch=j;pa=i;dy=-dy;}
    // if the child already hung from something, turn that chain around so it all follows the new parent
    {int q=ch,oc=sb[q].ch;if(oc&&sb[q].at==2){sb[q].ch=0;int off=sb[q].dy,w=q+oc,lim=sn;while(w>=0&&w<sn&&lim--){if(w==pa)break;int nc=sb[w].ch,at=sb[w].at,no=sb[w].dy;sb[w].dy=-off;sb[w].ch=q-w;sb[w].at=2;if(!nc||at!=2)break;off=no;q=w;w=q+nc;}}}
    sb[ch].ch=pa-ch;sb[ch].at=2;sb[ch].dy=dy;if(sb[pa].ch==-sb[ch].ch){sb[pa].ch=0;sb[pa].dy=0;}C_.idx++;return 1;}
  int nc=G16(s+6);u32 ma=s+G16(s+8),ba=s+G16(s+10),bc=s+G16(s+4);
  if(t==4){int j=baseof(bc);if(j<0)return 0;int q=cov_(bc,sb[j].g);return q>=0&&q<(int)G16(ba)&&attach(ma,c,ba,ba+2+2*q*nc,nc,j);}
  if(t==5){int j=baseof(bc);if(j<0)return 0;int q=cov_(bc,sb[j].g);if(q<0||q>=(int)G16(ba))return 0;u32 la=ba+G16(ba+2+2*q);int n=G16(la);if(!n)return 0;SG*l=sb+j;int k=l->lid&&l->lid==b->lid&&lcomp(b)>0?MIN(n,(int)lcomp(b))-1:n-1;return attach(ma,c,la,la+2+2*k*nc,nc,j);}
  if(t==6){u32 fl=C_.flag;C_.flag&=~14u;int j=step(C_.idx,-1,0,M_ANY,0,0);C_.flag=fl;if(j<0||sb[j].k!=K_MARK)return 0;u32 i1=b->lid,i2=sb[j].lid,c1=lcomp(b),c2=lcomp(sb+j);
    if(i1==i2?(i1&&c1!=c2):!((i1&&!c1)||(i2&&!c2)))return 0;int q=cov_(bc,sb[j].g);return q>=0&&q<(int)G16(ba)&&attach(ma,c,ba,ba+2+2*q*nc,nc,j);}
  return 0;
}
static void lflag(u32 l){C_.flag=G16(l+2);C_.mset=0;if(C_.flag&16){int n=G16(l+4);u32 i=G16(l+6+2*n);C_.mset=gds&&i<G16(gds+2)?gds+g32(gds+4+4*i):FN;}}
LEAN int apply(u32 l){ // first subtable that applies wins
  lflag(l);u32 fl=C_.flag;int t=G16(l),n=G16(l+4),ext=C_.pos?9:7;for(int i=0;i<n&&C_.ops>0;i++){C_.ops--;C_.flag=fl;u32 s=l+G16(l+6+2*i);int u=t;if(t==ext){u=G16(s+2);s+=g32(s+4);if(u==ext)continue;}if(C_.pos?place_(u,s):sub(u,s))return 1;}
  C_.flag=fl;return 0;
}
static u64 bloom(u32 l,int pos){ // which glyph ids mod 64 can start this lookup, so most glyphs skip it outright
  int n=G16(l+4),t=G16(l),work=1<<15;u64 bl=0;for(int i=0;i<n&&~bl;i++){u32 s=l+G16(l+6+2*i);int u=t;if(G16(l)==(pos?9:7)){u=G16(s+2);s+=g32(s+4);}int cx=u==(pos?7:5)?1:u==(pos?8:6)?2:0;u32 c=s+G16(s+2);if(cx&&G16(s)==3)c=cx==1?s+G16(s+6):s+G16(s+4+2*G16(s+2)+2);
    int m=G16(c+2);if((work-=m+1)<0)return ~0ull;if(G16(c)==1){if(m>400)bl=~0ull;else for(int k=0;k<m;k++)bl|=1ull<<(G16(c+4+2*k)&63);}else for(int k=0;k<m&&~bl;k++){u32 a=G16(c+4+6*k),b=G16(c+6+6*k);if(b-a>=63)bl=~0ull;else for(;a<=b;a++)bl|=1ull<<(a&63);}}
  return bl?bl:1;
}
LEAN void run_lookup(PL*p){
  u32 ll=C_.tab+G16(C_.tab+8);if(p->lk>=G16(ll))return;u32 l=ll+G16(ll+2+2*p->lk);C_.act=p->act;C_.manual=p->manual;lflag(l);u32 fl=C_.flag,ms_=C_.mset;
  int t=G16(l),n=G16(l+4);if(t==(C_.pos?9:7)&&n)t=G16(l+G16(l+6)+2);
  u64 bl=p->bl;if(!bl)bl=p->bl=bloom(l,C_.pos);
  #define SEES(s) ((bl>>((s)->g&63)&1)&&(!C_.act||(s)->act==C_.act)&&skip_(s,1)!=1)
  if(!C_.pos&&t==8){for(C_.idx=sn-1;C_.idx>=0&&C_.ops>0;C_.idx--)if(SEES(sb+C_.idx)){apply(l);C_.flag=fl;C_.mset=ms_;}return;}
  for(C_.idx=0;C_.idx<sn&&C_.ops>0;){if(SEES(sb+C_.idx)){int ok=apply(l);C_.flag=fl;C_.mset=ms_;if(ok)continue;}C_.idx++;}
}
SMALL
// ---------- feature plan ----------
enum{SC_DFLT,SC_LATN,SC_GREK,SC_CYRL,SC_HEBR,SC_ARAB,SC_THAI,SC_LAO,SC_HAN,SC_NONE};
static const u32 sctag[]={0x44464c54,0x6c61746e,0x6772656b,0x6379726c,0x68656272,0x61726162,0x74686169,0x6c616f20,0x68616e69,0x44464c54};
static u32 langsys(u32 t,int sc){
  if(!t)return 0;u32 sl=t+g16(t+4);int n=g16(sl);u32 want[4]={sctag[sc],0x44464c54,0x64666c74,0x6c61746e};for(int w=0;w<4;w++)for(int i=0;i<n;i++)if(g32(sl+2+6*i)==want[w]){u32 s=sl+g16(sl+2+6*i+4);if(g16(s))return s+g16(s);return 0;}return 0;
}
static void feats(Plan*P,u32 t,u32 ls,const char*tags,int stage,int act,int manual,int pos){ // tags: "ccmploclrlig..."; same stage = merged in lookup order
  if(!t||!ls)return;u32 fl=t+g16(t+6);int nf=g16(fl),n=g16(ls+4),req=g16(ls+2);PL*v=pos?P->p:P->g;int*c=pos?&P->np:&P->ng;if(!pos&&(!*c||v[*c-1].stage!=stage))P->st=*c;int from=pos?0:P->st;
  for(int i=-1;i<n;i++){int f=i<0?req:(int)g16(ls+6+2*i);if(f>=nf||(i<0&&stage!=(pos?0:1)))continue;u32 tg=g32(fl+2+6*f);int hit=i<0;
    for(const char*q=tags;*q&&!hit;q+=4)hit=tg==((u32)q[0]<<24|q[1]<<16|q[2]<<8|q[3]);if(!hit)continue;
    u32 ft=fl+g16(fl+2+6*f+4);int m=g16(ft+2);for(int k=0;k<m;k++){int l=g16(ft+4+2*k),j=from;while(j<*c&&v[j].lk<l)j++;if(j<*c&&v[j].lk==l){v[j].manual|=manual;continue;}if(*c>=384)break;for(int z=(*c)++;z>j;z--)v[z]=v[z-1];v[j]=(PL){0,l,act,manual,stage};}}
}
static Plan*plan(int fi,int sc,int rtl){
  int key=1+(fi<<8|sc<<1|rtl);for(int i=0;i<8;i++)if(pkey[i]==key)return plans+i;
  int at=plann++&7;Plan*P=plans+at;pkey[at]=key;P->ng=P->np=0;P->gs=table(FD,TAG('G','S','U','B'));P->gp=table(FD,TAG('G','P','O','S'));u32 s=langsys(P->gs,sc),p=langsys(P->gp,sc);
  #define GS(t,st,a,m) feats(P,P->gs,s,t,st,a,m,0);
  GS("rvrn",0,0,0)
  if(sc==SC_ARAB){GS(rtl?"rtlastch":"ltraltrmstch",1,0,0)GS("ccmplocl",2,0,1)static const char a[7][5]={"isol","fina","fin2","fin3","medi","med2","init"};for(int i=0;i<7;i++)GS(a[i],3+i,i+1,1)
    GS("rlig",10,0,1)
    int rc=0;if(P->gs&&s){u32 fl=P->gs+g16(P->gs+6);int n=g16(s+4);for(int i=0;i<n;i++)rc|=g32(fl+2+6*g16(s+6+2*i))==TAG('r','c','l','t');}
    GS("calt",rc?12:11,0,1)GS("ligacligmset",12,0,1)GS("rcltabvmblwm",12,0,0)}
  else GS(rtl?"rtlaccmploclrligcaltcligligarcltabvmblwm":"ltraltrmccmploclrligcaltcligligarcltabvmblwm",1,0,0)
  feats(P,P->gp,p,"markmkmk",0,0,1,1);feats(P,P->gp,p,"kerncursdistabvmblwm",0,0,0,1);feats(P,P->gp,p,rtl?"rtlarcltcaltligacligrligccmploclrvrn":"ltraltrmrcltcaltligacligrligccmploclrvrn",0,0,sc==SC_ARAB,1);return P;
}
FAST
// ---------- one run: text in sb[].cp / sb[].cl, glyphs out in logical order ----------
static int gidx(u32 c){int g=gid(c);if(!g&&c==0xa0)g=gid(' ');if(!g&&c==0x2011)g=gid(0x2010);return g;}
LEAN void uni(SG*s){u32 c=s->cp;int m=umark(c);s->fl=(uign(c)?F_IGN:0)|(c==0x200d?F_ZWJ:0)|(c==0x200c?F_ZWNJ:0)|(c==0x34f?F_HID:0)|(m?F_UMARK:0)|(m&&!(m&512)?F_MN:0);s->cc=m?(m&511)-1:0;}
static int decomp(u32 c,u32*a,u32*b){int lo=0,hi=uc_n-1;while(lo<=hi){int m=(lo+hi)/2;if(uc_[m][0]==c){*a=uc_[m][1];*b=uc_[m][2];return 1;}if(uc_[m][0]<c)lo=m+1;else hi=m-1;}return 0;}
static int split(u32 c,int shortest,u32*o){u32 a,b;if(!decomp(c,&a,&b)||!gidx(b))return 0;int ha=gidx(a)!=0;if(shortest&&ha){o[0]=a;o[1]=b;return 2;}int n=split(a,shortest,o);if(n){o[n]=b;return n+1;}if(ha){o[0]=a;o[1]=b;return 2;}return 0;}
static void normalize(int sc){
  for(int i=0;i<sn;i++)uni(sb+i);
  if(sc==SC_THAI||sc==SC_LAO)for(int i=0;i<sn&&sn<SMAX;i++){u32 u=sb[i].cp;if((u&~0x80u)!=0xe33)continue;gap(i+1,1);sb[i+1]=sb[i];sb[i+1].cp=u-1;uni(sb+i+1);SG k=sb[i];k.cp=u-0xe33+0xe4d;uni(&k);int j=i;
      while(j>0){u32 x=sb[j-1].cp&~0x80u;if(!((x>=0xe34&&x<=0xe37)||(x>=0xe47&&x<=0xe4e)||x==0xe31||x==0xe3b))break;sb[j]=sb[j-1];j--;}sb[j]=k;i++;}
  int any=0;for(int i=0;i<sn;i++){int next=i+1<sn&&(sb[i+1].fl&F_UMARK),part=next||(sb[i].fl&F_UMARK);any|=part;if(!part&&gidx(sb[i].cp))continue;u32 o[8];int n=split(sb[i].cp,!part,o);if(!n||sn+n>SMAX)continue;any=1;gap(i+1,n-1);for(int k=n-1;k>=0;k--){sb[i+k]=sb[i];sb[i+k].cp=o[k];uni(sb+i+k);}i+=n-1;}
  if(!any)return;
  for(int i=0;i<sn;i++){if(!sb[i].cc)continue;int e=i+1;while(e<sn&&sb[e].cc)e++;if(e-i>32){i=e;continue;}
    for(int a=i+1;a<e;a++){SG t=sb[a];int j=a;for(;j>i&&sb[j-1].cc>t.cc;j--)sb[j]=sb[j-1];sb[j]=t;}
    if(sc==SC_HEBR)for(int k=i+2;k<e;k++){int a=sb[k-2].cc,b=sb[k-1].cc,c=sb[k].cc;if((a==20||a==21)&&(b==22||b==23)&&(c==25||c==220)){SG t=sb[k-1];sb[k-1]=sb[k];sb[k]=t;break;}}
    if(sc==SC_ARAB){int st=i,p=i;for(int cc=220;cc<=230;cc+=10){while(p<e&&sb[p].cc<cc)p++;if(p==e)break;if(sb[p].cc>cc)continue;int j=p;
        while(j<e&&sb[j].cc==cc){u32 x=sb[j].cp;if(!(x==0x654||x==0x655||x==0x658||x==0x6dc||x==0x6e3||x==0x6e7||x==0x6e8||x==0x8ca||x==0x8cb||(x>=0x8cd&&x<=0x8cf)||x==0x8d3||x==0x8f3))break;j++;}
        for(int k=p;k<j;k++){SG t=sb[k];for(int z=k;z>st;z--)sb[z]=sb[z-1];t.cc=cc==220?25:26;sb[st++]=t;}p=j;}}
    i=e;}
  for(int i=1;i+1<sn;i++)if(sb[i].cp==0x34f&&(!sb[i+1].cc||sb[i-1].cc<=sb[i+1].cc))sb[i].fl&=~F_HID;
  int st=0,w=1;for(int i=1;i<sn;i++){if((sb[i].fl&F_UMARK)&&(st==w-1||sb[w-1].cc<sb[i].cc)){u32 r=0;for(int k=0;k<uc_c;k++)if(uc_[k][1]==sb[st].cp&&uc_[k][2]==sb[i].cp)r=uc_[k][0];if(r&&gidx(r)){sb[st].cp=r;uni(sb+st);continue;}}
    sb[w]=sb[i];if(!sb[w].cc)st=w;w++;}
  sn=w;
}
static void joining(void){ // act: 1 isol 2 fina 3 fin2 4 fin3 5 medi 6 med2 7 init
  int pv=-1,will=0;for(int i=0;i<sn;i++){int t=ujoin(sb[i].cp);sb[i].act=0;if((sb[i].cp<0x600||sb[i].cp>=0x900)&&t!=4&&((sb[i].fl&F_MN)||(uign(sb[i].cp)&&sb[i].cp!=0x200c)))t=1;if(t==1)continue; // transparent
    if(t==0){will=0;pv=i;continue;}
    if(will&&t!=5){sb[i].act=2;sb[pv].act=sb[pv].act==1?7:5;}else sb[i].act=1;
    will=t>=3;pv=i;}
}
static void prop(int i,int rtl,int nest){int ch=sb[i].ch,at=sb[i].at;if(!ch)return;sb[i].ch=0;int j=i+ch;if(j<0||j>=sn||!nest)return;prop(j,rtl,nest-1);if(at!=1){sb[i].dy+=sb[j].dy;return;}sb[i].dx+=sb[j].dx;
  if(j<i){if(!rtl)for(int k=j;k<i;k++)sb[i].dx-=sb[k].adv;else for(int k=j+1;k<=i;k++)sb[i].dx+=sb[k].adv;}}
static void shape_run(int fi,int sc,int rtl){
  Font*f=font(fi);use(f);Plan*P=plan(fi,sc,rtl);u32 gd=table(FD,TAG('G','D','E','F'));gdc=gdm=gds=0;if(gd){u32 o=G16(gd+4);gdc=o?gd+o:0;o=G16(gd+10);gdm=o?gd+o:0;if(G16(gd+2)>=2){o=G16(gd+12);gds=o?gd+o:0;}}
  if(rtl)for(int i=0;i<sn;i++){u32 m=mirror(sb[i].cp);if(m!=sb[i].cp&&gid(m))sb[i].cp=m;}
  normalize(sc);if(sc==SC_ARAB)joining();else for(int i=0;i<sn;i++)sb[i].act=0;
  for(int i=0;i<sn;i++){SG*s=sb+i;s->g=gidx(s->cp);s->lid=s->lc=s->ln=0;s->mt=0;s->k=(s->fl&F_MN)&&!(s->fl&F_IGN)?K_MARK:K_BASE;setk(s);}
  C_.lid=0;C_.rtl=rtl;C_.depth=0;C_.ops=sn*1024+65536;C_.pos=0;C_.tab=P->gs;for(int i=0;i<P->ng;i++)run_lookup(P->g+i);
  for(int i=0;i<sn;i++){SG*s=sb+i;s->adv=advance(f,s->g);s->dx=s->dy=0;s->ch=0;s->at=0;}
  C_.pos=1;C_.tab=P->gp;C_.ops=sn*1024+65536;for(int i=0;i<P->np;i++)run_lookup(P->p+i);
  for(int i=0;i<sn;i++){SG*s=sb+i;if(s->k==K_MARK){if(!P->gp&&!rtl)s->dx-=s->adv;s->adv=0;}}
  for(int i=0;i<sn;i++)if(sb[i].fl&F_IGN)sb[i].adv=sb[i].dx=sb[i].dy=0;
  for(int i=0;i<sn;i++)prop(i,rtl,64);
}

// ---------- bidirectional levels for one paragraph (UAX #9 without explicit embeddings) ----------
static int bidi(const u32*cp,int n,u8*lv,u8*t){ // t: scratch, n bytes; returns the base level
  int base=0,first=0;for(int i=0;i<n;i++){t[i]=ubidi(cp[i]);if(!first&&t[i]<=2){first=1;base=t[i]!=0;}}
  int sor=base;int p=sor,st=sor;u8*o=lv;for(int i=0;i<n;i++)o[i]=t[i];
  for(int i=0;i<n;i++){if(t[i]==8)t[i]=i?t[i-1]:sor;else if(t[i]==9)t[i]=i?t[i-1]:10;}                      // W1
  for(int i=0;i<n;i++){if(t[i]<=2)st=t[i];else if(t[i]==3&&st==2)t[i]=4;}                                     // W2
  for(int i=0;i<n;i++)if(t[i]==2)t[i]=1;                                                                    // W3
  for(int i=1;i+1<n;i++){if(t[i]==5&&t[i-1]==3&&t[i+1]==3)t[i]=3;else if(t[i]==7&&t[i-1]==t[i+1]&&(t[i-1]==3||t[i-1]==4))t[i]=t[i-1];} // W4
  for(int i=0;i<n;){if(t[i]!=6){i++;continue;}int e=i;while(e<n&&t[e]==6)e++;if((i&&t[i-1]==3)||(e<n&&t[e]==3))for(int k=i;k<e;k++)t[k]=3;i=e;} // W5
  st=sor;for(int i=0;i<n;i++){if(t[i]>=5)t[i]=10;if(t[i]<=1)st=t[i];else if(t[i]==3&&!st)t[i]=0;}             // W6 W7
  #define DIR(x) ((x)==0?0:(x)==1||(x)==3||(x)==4?1:2)
  struct{u32 c;int i;}sk[63];static struct{int a,b;}pr[1024];int ns=0,np=0;                                  // N0
  for(int i=0;i<n;i++){if(t[i]!=10)continue;u32 c=cp[i];if(c==0x2329)c=0x3008;if(c==0x232a)c=0x3009;u32 m=mirror(c);if(m==c||c=='<'||c=='>'||c==0xab||c==0xbb||c==0x2039||c==0x203a||c==0x2264||c==0x2265)continue;
    if(c<m){if(ns==63)break;sk[ns].c=m;sk[ns++].i=i;}else for(int k=ns-1;k>=0;k--)if(sk[k].c==c){if(np<1024){int z=np++;for(;z>0&&pr[z-1].a>sk[k].i;z--)pr[z]=pr[z-1];pr[z].a=sk[k].i;pr[z].b=i;}ns=k;break;}}
  for(int k=0;k<np;k++){int e=0,op=0;for(int i=pr[k].a+1;i<pr[k].b;i++){int d=DIR(t[i]);if(d==base)e=1;else if(d<2)op=1;}int r=-1;if(e)r=base;else if(op){int c=sor;for(int i=pr[k].a-1;i>=0;i--)if(DIR(t[i])<2){c=DIR(t[i]);break;}r=c!=base?1-base:base;}
    if(r<0)continue;for(int q=0;q<2;q++){int i=q?pr[k].b:pr[k].a;t[i]=r;for(i++;i<n&&(o[i]==8||o[i]==9);i++)t[i]=r;}}
  for(int i=0;i<n;){if(t[i]!=10){i++;continue;}int e=i;while(e<n&&t[e]==10)e++;int a=i?DIR(t[i-1]):sor,b=e<n?DIR(t[e]):base,d=a==b?a:base;for(int k=i;k<e;k++)t[k]=d;i=e;} // N1 N2
  for(int i=0;i<n;i++)lv[i]=base?(t[i]==1?1:2):(t[i]==0?0:t[i]==1?1:2);(void)p;return base;                     // I1 I2
}
// ---------- itemising a text node ----------
typedef struct{u16 g;u8 f,lv,fl,st;float adv,dx,dy;}GL; // logical order; st: which style of the text; fl: 1 space 2 newline 4 no letter spacing 8 may break before 32 right-to-left paragraph
LEAN int script(u32 c){
  if(c<0x41||(c>0x5a&&c<0x61)||(c>0x7a&&c<0xc0)||c==0xd7||c==0xf7)return SC_DFLT;if(c<0x250||(c>=0x1e00&&c<0x1f00)||(c>=0xfb00&&c<0xfb07))return SC_LATN;if(umark(c)&&(c<0x370||(c>=0x1ab0&&c<0x2100)||c>=0xfe00))return SC_DFLT;
  if((c>=0x370&&c<0x400)||(c>=0x1f00&&c<0x2000))return SC_GREK;if((c>=0x400&&c<0x530)||(c>=0x1c80&&c<0x1c90)||(c>=0x2de0&&c<0x2e00)||(c>=0xa640&&c<0xa6a0))return SC_CYRL;
  if((c>=0x590&&c<0x600)||(c>=0xfb1d&&c<0xfb50))return SC_HEBR;if((c>=0x600&&c<0x700)||(c>=0x750&&c<0x780)||(c>=0x870&&c<0x900)||(c>=0xfb50&&c<0xfe00)||(c>=0xfe70&&c<0xfeff))return SC_ARAB;
  if(c>=0xe00&&c<0xe80)return SC_THAI;if(c>=0xe80&&c<0xf00)return SC_LAO;if((c>=0x2e80&&c<0x3000)||(c>=0x3040&&c<0xa000)||(c>=0xac00&&c<0xd7b0)||(c>=0xf900&&c<0xfb00)||(c>=0x20000&&c<0x40000))return SC_HAN;
  if((c>=0x700&&c<0x870)||(c>=0x900&&c<0xe00)||(c>=0xf00&&c<0x10a0)||(c>=0x1700&&c<0x1c80)||(c>=0xa800&&c<0xab30)||(c>=0xaa00&&c<0xac00))return SC_NONE;return SC_DFLT;
}
static int has(int fi,u32 c){use(font(fi));return gidx(c);}
static int incolour(u32 c){for(int i=5;i<nfonts;i++)if(fonts[i].colr&&!fonts[i].late&&has(i,c))return i;return offer(0,0,c,1);}
static u32 lack[8];static int nlack; // letters no font has, for the report
static int pick(int want,int wf,int last,int prev,u32 c){ // the node's font, else the previous letter's, else any that has it; last: the previous glyph's
  if(uign(c)||(umark(c)&&has(last,c)))return last;if(has(want,c)){return prev!=want&&script(c)==SC_DFLT&&has(prev,c)?prev:want;}if(has(prev,c))return prev;for(int i=5;i<nfonts;i++)if(!fonts[i].late&&!fonts[i].colr&&has(i,c))return i;if(has(wf,c))return wf;for(int i=0;i<5;i++)if(has(i,c))return i;
  for(int i=5;i<nfonts;i++)if(!fonts[i].late&&fonts[i].colr&&has(i,c))return i; // emoji fonts have empty digits: they come last
  int f=0;if(c>0x20){if(c>=0x1f000)f=offer(0,0,c,1);if(!f)f=offer(0,0,c,0);}return f?f:want;}
// Shapes one paragraph into o[] (room for 3n+8). Returns the glyph count; *flags: 1 missing glyph, 2 unsupported script.
// st says the style of each letter: its font and size start a new run, its colour does not.
LEAN int para(const Sty*S,const u8*st,const u32*cp,int n,GL*o,int cap,int*flags,u8*lv,u8*fo,u8*sc){
  int base=bidi(cp,n,lv,fo),k=0,pf=S[*st].font,ps=SC_DFLT;
  for(int i=0;i<n;i++){int s=script(cp[i]);if(s==SC_NONE)*flags|=2;if(s==SC_DFLT)s=ps;else if(ps==SC_DFLT)for(int j=i-1;j>=0&&sc[j]==SC_DFLT;j--)sc[j]=s;sc[i]=ps=s;const Sty*w=S+st[i];if(i&&w->font!=S[st[i-1]].font)pf=w->font;
    int em=i+1<n&&cp[i+1]==0xfe0f?incolour(cp[i]):0;int f=fo[i]=em?em:pick(w->font,w->wf,i?fo[i-1]:pf,pf,cp[i]);
    if(!em&&(cp[i]<0x2000||script(cp[i])!=SC_DFLT||f==w->font))pf=f;} // U+FE0F asks for the colour version; a sign borrowed from another font does not drag along what follows
  for(int i=0;i<n;){int e=i+1;while(e<n&&lv[e]==lv[i]&&fo[e]==fo[i]&&sc[e]==sc[i]&&S[st[e]].k==S[st[i]].k&&e-i<1800)e++;if(e-i==1800){int b=e;while(b>i+900&&cp[b-1]!=' ')b--;if(b>i+900)e=b;}
    sn=e-i;for(int j=0;j<sn;j++){sb[j].cp=cp[i+j];sb[j].cl=i+j;}shape_run(fo[i],sc[i],lv[i]&1);
    for(int j=0;j<sn&&k<cap;j++){SG*s=sb+j;u32 c=cp[s->cl];if((s->fl&F_IGN)&&c!=0x200b)continue;if(!s->g&&c!=0x200b){*flags|=1;int z=0;while(z<nlack&&lack[z]!=c)z++;if(z==nlack&&z<8)lack[nlack++]=c;}GL*q=o+k++;q->g=c==0x200b?0:s->g;q->f=fo[i];q->st=st[s->cl];q->lv=lv[i];q->adv=s->adv;q->dx=s->dx;q->dy=s->dy;
      int first=!j||sb[j-1].cl!=s->cl;u32 pc=s->cl?cp[s->cl-1]:0;
      q->fl=(c==' '||c==0x200b?1:0)|(s->k==K_MARK||sc[i]==SC_ARAB?4:0)|(base?32:0);
      if(first&&pc&&pc!=' '&&(script(c)==SC_HAN||script(pc)==SC_HAN||(pc>=0x3001&&pc<=0x3002))&&!(s->fl&F_UMARK)){static const u16 no[]={0x3001,0x3002,0x300d,0x300f,0x3011,0x3009,0x300b,0xff01,0xff09,0xff0c,0xff0e,0xff1a,0xff1b,0xff1f,0x30fc,0x3041,0x3043,0x3045,0x3047,0x3049,0x3063,0x3083,0x3085,0x3087,0x30a1,0x30a3,0x30a5,0x30a7,0x30a9,0x30c3,0x30e3,0x30e5,0x30e7,'.',',','!','?',')',0},op[]={0x300c,0x300e,0x3010,0x3008,0x300a,0xff08,'(',0};int bad=0;for(int z=0;no[z];z++)bad|=no[z]==c;for(int z=0;op[z];z++)bad|=op[z]==pc;if(!bad)q->fl|=8;}}
    i=e;}
  return k;
}
