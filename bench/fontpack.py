# Makes src/fonts.c, the five built-in fonts, and checks that src/type.c reads back just what the files say (see font_test.py).
#   python3 bench/fontpack.py bench/ttf/{inter-400,inter-600,inter-800,jetbrains-mono,instrument-serif}.ttf     (needs fontTools, clang and out/pack, which build.sh makes)
# The three Inter must come from the same variable font, with the same letters and tables of kerning.
import sys,os,re,array,math,logging,subprocess,tempfile
from fontTools.ttLib import TTFont
logging.disable(50)
K6,K8,NONE=23593,49827,0x7fffffff
def part(d,k):return (d*k+32768)>>16
def master(a,b,c): # the change that gives both weights; b None: not known
  d0=round((c-a)*65536/K8);return min(range(d0-3,d0+4),key=lambda d:(abs(a+part(d,K8)-c)*3+(abs(a+part(d,K6)-b) if b is not None else 0),abs(d-(c-a)*65536/K8),d))
# The order in which letters are drawn: texts draw up to the last one they need
FIRST="abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,:;-'\"!?()/%$áéíóúñÁÉÍÓÚÑ¡¿·’&+−×°€•–—…“”«»→←↑↓✓✗★●#@=*_<>|{}[]\\~^`‘ºªüÜçÇãõâêôàÀèùîïëöäßÃÕÂÊÔÖÄ©®™"
FIRST={ord(c):i for i,c in enumerate(FIRST)}
class Font:
  def __init__(s,path,inter=None):
    f=s.f=TTFont(path);g=s.g=f['glyf'];cm=f.getBestCmap();s.cps=sorted(cm);s.cm=cm;o=[];seen=set()
    def put(n):
      if n in seen:return
      seen.add(n)
      if g[n].isComposite():
        for c in g[n].components:put(c.glyphName)
      o.append(n)
    put('.notdef')
    for c in sorted(s.cps,key=lambda c:FIRST.get(c,1000+c)):put(cm[c])
    s.o=o;s.ix={n:i for i,n in enumerate(o)};s.adv=[f['hmtx'][n][0] for n in o]
    s.kind=[len(g[n].components) if g[n].isComposite() else 0 if g[n].numberOfContours>0 else -1 for n in o]
    s.comp=[[(s.ix[c.glyphName],c.x,c.y,hasattr(c,'transform')) for c in g[n].components] if g[n].isComposite() else [] for n in o]
    s.pts=[([x&1 for x in g[n].flags],[tuple(p) for p in g[n].coordinates],list(g[n].endPtsOfContours)) if s.kind[i]==0 else None for i,n in enumerate(o)]
    t=f['GPOS'].table;s.kern=[]
    for l in (t.LookupList.Lookup if t.LookupList else []):
      a,b=[getattr(x,'ExtSubTable',x) for x in l.SubTable];assert a.Format==1 and b.Format==2 and l.LookupFlag==8
      s.kern.append(({s.ix[n]:[(s.ix[r.SecondGlyph],r.Value1.XAdvance) for r in p.PairValueRecord] for n,p in zip(a.Coverage.glyphs,a.PairSet) if n in s.ix},
        {s.ix[n]:b.ClassDef1.classDefs.get(n,0) for n in b.Coverage.glyphs if n in s.ix},{s.ix[n]:c for n,c in b.ClassDef2.classDefs.items() if c and n in s.ix},
        [[(r.Value1.XAdvance if r.Value1 else 0) for r in q.Class2Record] for q in b.Class1Record]))
      for k in s.kern[-1][0].values():k.sort()
class List(bytearray): # numbers for entry() and as()
  def n(o,v):
    z=2*v if v>=0 else -2*v-1;assert z<65536
    o+=bytes([z]) if z<250 else bytes([250+(z>>8),z&255]) if z<1280 else bytes([255,z>>8,z&255])
  def a(o,guess,v):o.n(0) if v==guess else o.n(v+1 if v>=0 else v)
def letters(o,F):
  o.n(len(F.o));first={};cp=31
  for c in F.cps:first.setdefault(F.ix[F.cm[c]],c)
  for g in range(1,len(F.o)):
    if g not in first:o.n(1);continue
    d=first[g]-cp;assert d;o.n(0 if d==1 else d);cp=first[g]
  twice=[c for c in F.cps if first[F.ix[F.cm[c]]]!=c];o.n(len(twice))
  for c in twice:o.n(c);o.n(F.ix[F.cm[c]])
  assert max(F.cps)<0x3000
  for g,k in enumerate(F.kind):o.n(5 if k==1 and F.comp[g][0][3] else k);assert k<5 and (k==1 or not any(c[3] for c in F.comp[g]))
  for j in range(4):
    p=0
    for c in F.comp:
      if len(c)>j:o.n(c[j][0]-p);p=c[j][0]
  p=0
  for g,w in enumerate(F.adv):p=F.adv[F.comp[g][0][0]] if F.comp[g] else p;o.a(p,w);p=w
  last={}
  for s in(0,1):
    for c in F.comp:
      for j,q in enumerate(c):
        z=0 if s else F.adv[c[0][0]]//2;o.a(last.get(q[0],0)+z if j else 0,q[1+s])
        if j:last[q[0]]=q[1+s]-z
def kerning(o,F,slots,zeros,at):
  ng=len(F.o);o.n(len(F.kern))
  for L,(one,c1,c2,mat) in enumerate(F.kern):
    maps=[]
    for c in(c1,c2):
      m={};p=0;mine=[]
      for g in range(ng):
        k=F.kind[g];guess=mine[F.comp[g][0][0]] if k>0 else p
        if g in c and c[g] not in m:v=m[c[g]]=len(m)+1;o.a(guess,-1)
        else:v=m[c[g]] if g in c else 0;o.a(guess,v)
        mine.append(v)
        if k<=0:p=v
      maps.append(m)
    r1=sorted(maps[0],key=maps[0].get);r2=[0]+sorted(maps[1],key=maps[1].get);vals=[]
    for i,x in enumerate(r1):
      p=-1
      for j,y in enumerate(r2):
        if mat[x][y]:o.n(j-p);p=j;vals.append(mat[x][y]);slots.append(('m',L,(x,y)))
        else:zeros.append((L,i*len(r2)+j,(x,y)))
      o.n(0)
    for v in vals:o.n(v)
    kept={};e=[]
    for g in range(ng):
      t=tuple(one.get(g,()));b=F.comp[g][0][0] if F.kind[g]>0 else None
      v=0 if not t else 2 if b is not None and tuple(one.get(b,()))==t else 2+g-kept[t] if t in kept else 1
      if t:kept[t]=g
      if b is not None:o.a(2 if e[b] else 0,v)
      else:o.n(v)
      e.append(v)
    for g in range(ng):
      if e[g]==1:
        p=0
        for x,v in one[g]:o.n(x-p);p=x
        o.n(0)
    for g in range(ng):
      if e[g]==1:
        for x,v in one[g]:o.n(v);slots.append(('p',L,(g,x)))
def places(F): # where the values of each table of classes start, in 16-bit words: kerning() in type.c lays them out like this
  r=[];ng=len(F.o);o=48+2+2*len(F.kern)
  for one,c1,c2,mat in F.kern:
    n1,n2=len(set(c1.values())),1+len(set(c2.values()));r.append((o+10+16)//2);o+=10+16+2*n1*n2+2*(6+2*ng)+4+2*len(c1)
    kept=set();n=0
    for g,t in one.items():
      t=tuple(t);n+=0 if t in kept else 2+4*len(t);kept.add(t)
    o+=10+2*len(one)+n+4+2*len(one)
  return r
def kernvals(F,slots): # the same values, in the same order, in another weight
  one=[{g:dict(v) for g,v in k[0].items()} for k in F.kern];return [F.kern[L][3][w[0]][w[1]] if t=='m' else one[L][w[0]][w[1]] for t,L,w in slots]
def outline(o,P):
  on,pt,end=P;o.append(len(end));s=x=y=0
  for e in end:
    o.append(e+1-s)
    for i in range(s,e+1):o+=[on[i],pt[i][0]-x,pt[i][1]-y];x,y=pt[i]
    s=e+1
def bits(v):return .4 if v==0 else 3+1.6*math.log2(abs(v))
class Ref:
  def __init__(s,P):
    s.on,s.pt,s.end=P;s.np=len(s.on);s.nxt=[i+1 for i in range(s.np)];s.st=[0]+[e+1 for e in s.end]
    for a,e in zip(s.st,s.end):s.nxt[e]=a
def align(R,P,k,known): # for each point of P, the one of R it comes from (None: new). Dynamic programming over the price of each choice
  on,pt,end=P;res=[None]*len(on);s=0
  for c,e in enumerate(end):
    start=R.st[c] if c<len(R.end) else R.np
    lay=[({(-1,start):(0,(0,0),None)})];  # state: (last used, next expected) -> cost, change, back
    for i in range(s,e+1):
      new={};px,py=pt[i-1] if i else (0,0);srt=min(v[0] for v in lay[-1].values());bestk=min(lay[-1],key=lambda q:lay[-1][q][0])
      ds={}
      for r in range(R.np):
        a=R.pt[r]
        if r in known:ds[r]=(known[r],bits(pt[i][0]-a[0]-part(known[r][0],k))+bits(pt[i][1]-a[1]-part(known[r][1],k)))
        else:ds[r]=((master1(pt[i][0]-a[0],k),master1(pt[i][1]-a[1],k)),None)
      def go(q,r,extra):
        co,D,_=lay[-1][q];d,cc=ds[r];w=co+extra+(0 if on[i]==R.on[r] else 6)+(cc if cc is not None else bits(d[0]-D[0])+bits(d[1]-D[1]));ky=(r,R.nxt[r])
        if ky not in new or w<new[ky][0]:new[ky]=(w,d,q,r)
      for q in lay[-1]:
        if q[1]<R.np:go(q,q[1],.3)
        co,D,_=lay[-1][q][:3];w=co+7+bits(pt[i][0]-px)+bits(pt[i][1]-py);ky=q
        if ky not in new or w<new[ky][0]:new[ky]=(w,D,q,None)
      for r in range(R.np):go(bestk,r,9)
      lay.append({k_:v[:3] for k_,v in new.items()});lay[-1]={k_:(v[0],v[1],None) for k_,v in new.items()};back.setdefault(id(res),{})[i]={k_:(v[2],v[3]) for k_,v in new.items()}
    q=min(lay[-1],key=lambda z:lay[-1][z][0])
    for i in range(e,s-1,-1):q,res[i]=back[id(res)][i][q]
    s=e+1
  back.clear();return res
back={}
def master1(v,k):
  d0=round(v*65536/k);return min(range(d0-3,d0+4),key=lambda d:(abs(part(d,k)-v),abs(d-v*65536/k)))
def morph(o,R,P,k,refs,known,target,same,exact):
  on,pt,end=P;p=X=Y=x=y=0
  if not same:o.append(len(end)-len(R.end))
  for c,e in enumerate(end):
    st=R.st[c] if c<=len(R.end) and c<len(R.st) else R.np;n=(R.end[c]-st+1) if c<len(R.end) else 0;nx=st
    if not same:o.append(e+1-p-n)
    while p<=e:
      r=p if same else refs[p];px,py=x,y;x,y=pt[p]
      if r is None:o+=[1,on[p],x-px,y-py]
      else:
        if not same:
          q=0 if r==nx else (r-nx if r<nx else r-nx+1);o.append(q);o.append(on[p]^R.on[r])
        nx=R.nxt[r];a=R.pt[r]
        if r not in known:
          d=[]
          for j in(0,1):
            w=pt[p][j]-a[j];b=target.get(r)
            d.append(master(0,b[j]-a[j],w) if b is not None and k==K8 else master1(w,k))
            assert part(d[j],k)==w
          o+=[d[0]-X,d[1]-Y];known[r]=d
        elif not exact:o+=[x-a[0]-part(known[r][0],k),y-a[1]-part(known[r][1],k)]
        else:assert (x,y)==(a[0]+part(known[r][0],k),a[1]+part(known[r][1],k))
        X,Y=known[r]
      p+=1
def lists(o,A,B,C,slots,zeros,at,C_): # what the other two weights change, besides the drawings
  assert A.o==B.o==C.o and A.kind==B.kind==C.kind;wrong=([],[]);da=[]
  def d(a,b,c,where): # where: what type.c calls it
    m=master(a,b,c)
    for t,k,v in((0,K6,b),(1,K8,c)):
      if v!=a+part(m,k):wrong[t].append((where,v-a-part(m,k)))
    return m
  for g,a in enumerate(A.adv):da.append(d(a,B.adv[g],C.adv[g],C_['NG']*8+C_['KATS']+C_['HMTX']+4*g));o.a(da[A.comp[g][0][0]] if A.comp[g] else 0,da[-1])
  for g,q in enumerate(zip(A.comp,B.comp,C.comp)):
    for j,(a,b,c) in enumerate(zip(*q)):
      assert a[0]==b[0]==c[0]
      for s in(1,2):o.n(d(a[s],b[s],c[s],8*g+2*j+s-1))
  for i,v in enumerate(zip(*[kernvals(F,slots) for F in(A,B,C)])):o.n(d(*v,C_['NG']*8+i))
  p=0
  for L,k,(i,j) in zeros: # where only the others have a value
    b,c=B.kern[L][3][i][j],C.kern[L][3][i][j]
    if b or c:o.n(at[L]+k-p);p=at[L]+k;o.n(d(0,b,c,C_['NG']*8+C_['KATS']+C_['KERN']+2*p))
  o.n(0);print('rounding left out',len(wrong[0]),len(wrong[1]))
  return wrong
def drawings(o,A,B,C):
  for g in range(len(A.o)):
    if A.kind[g]:continue
    a,b,c=A.pts[g],B.pts[g],C.pts[g];R=Ref(a);same=a[0]==b[0]==c[0] and a[2]==b[2]==c[2];o.append(int(same));known={}
    if same:
      morph(o,R,c,K8,None,known,dict(enumerate(b[1])),1,1);ex=all((x,y)==(p[0]+part(d[0],K6),p[1]+part(d[1],K6)) for (x,y),p,d in zip(b[1],a[1],(known[i] for i in range(R.np))));o.append(int(ex))
      morph(o,R,b,K6,None,known,{},1,ex)
    else:
      r6=align(R,b,K6,{});r8=align(R,c,K8,{});morph(o,R,c,K8,r8,known,{r:b[1][i] for i,r in enumerate(r6) if r is not None},0,0)
      morph(o,R,b,K6,align(R,b,K6,known),known,{},0,0)
def constants():
  t=open(HERE+'/../src/type.h').read()+open(HERE+'/../src/type.c').read();C={k:int(v) for k,v in re.findall(r'#define (NG|NCP|KATS) (\d+)',t)}
  for k,v in re.findall(r'(\w+)=([\w+*]+)',re.search(r'enum\{(CMAP.*?)\}',t)[1]):C[k]=eval(v,{},C)
  return C
def main():
  global HERE;HERE=os.path.dirname(os.path.abspath(__file__));K=constants();tmp=tempfile.TemporaryDirectory();T=tmp.name;P=lambda x:os.path.join(T,x)
  F=[Font(p) for p in sys.argv[1:6]];I=F[0];slots=[];zeros=[];L=[List() for _ in range(4)];D=[[] for _ in range(4)]
  for s,x in((0,I),(2,F[3]),(3,F[4])):
    letters(L[s],x);kerning(L[s],x,*((slots,zeros) if s==0 else ([],[])),None)
    for g,k in enumerate(x.kind):
      if k==0:outline(D[s],x.pts[g])
  wrong=lists(L[1],I,F[1],F[2],slots,zeros,places(I),K);drawings(D[1],I,F[1],F[2])
  for t in wrong:
    p=0
    for w,v in sorted(t):L[1].n(w-p);L[1].n(v);p=w
    L[1].n(0)
  a=array.array('i',[len(d) for d in D])
  for x in(I,F[3],F[4]):a.append(len(x.o));a.extend(x.kind)
  for d in D:a.extend(d)
  a.tofile(open(P('nums'),'wb'));run=lambda *c:subprocess.run(c,check=True);cc=lambda src,*o:run('clang','-O2','-fwrapv','-ffp-contract=off','-fno-math-errno','-w',HERE+'/'+src,'-lm',*o)
  cc('fontpack.c','-o',P('fp'));run(P('fp'),P('nums'),P('draw'));names=['400','600','mono','serif'];out='// The five fonts (SIL OFL): lists, packed with pack.c, and drawings. Made by bench/fontpack.py, read by type.c\n';total=0
  for n,l in zip(names,L):
    open(P('l'),'wb').write(l);run(HERE+'/../out/pack','c','list_'+n,P('l'),P('p'));t=open(P('p')).read();total+=t.count(',');print('list',n,len(l),'->',t.count(','));out+=t
  t=open(P('draw')).read();total+=t.count(',');out+=t
  assert max(map(len,L))<=int(re.search(r'#define LISTS (\d+)',open(HERE+'/../src/type.c').read())[1]),'LISTS is too small'
  dest=HERE+'/../src/fonts.c';open(P('fonts.c'),'w').write(out);cc('font_test.c',P('fonts.c'),HERE+'/../src/type.c',HERE+'/../src/unpack.c','-o',P('ft'));run(P('ft'),P('img'));run(sys.executable,HERE+'/font_test.py',P('img'),*sys.argv[1:6])
  open(dest,'w').write(out);print('src/fonts.c:',total,'bytes')
main()
