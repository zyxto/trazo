# Compares what font_test.c wrote with the original fonts: every letter, width, outline (point by point) and kerning pair.
#   python3 bench/font_test.py FACES.img 400.ttf 600.ttf 800.ttf mono.ttf serif.ttf      (needs fontTools)
import sys,struct,logging,re,os
from fontTools.ttLib import TTFont
logging.disable(50)
src=''.join(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'../src',f)).read() for f in('type.h','type.c'))
C={k:int(v) for k,v in re.findall(r'#define (NG|NCP|KATS) (\d+)',src)};g_=dict(re.findall(r'(\w+)=([\w+*]+)',re.search(r'enum\{(CMAP.*?)\}',src)[1]))
def ev(k):return C[k] if k in C else eval(re.sub(r'[A-Z]+',lambda m:str(ev(m[0])),g_[k]))
CMAP,HMTX,LOCA,KERN,GLYF,FACE=map(ev,('CMAP','HMTX','LOCA','KERN','GLYF','FACE'))
img=open(sys.argv[1],'rb').read();bad=0;assert len(img)==5*FACE
for fi,path in enumerate(sys.argv[2:7]):
  m=img[fi*FACE:(fi+1)*FACE];f=TTFont(path);G=f['glyf'];cm=f.getBestCmap();U=lambda o:struct.unpack('>H',m[o:o+2])[0];I=lambda o:struct.unpack('>h',m[o:o+2])[0];L=lambda o:struct.unpack('>I',m[o:o+4])[0]
  mine={}
  for i in range(L(CMAP+12)):
    a,b,g=struct.unpack('>III',m[CMAP+16+12*i:CMAP+28+12*i])
    for c in range(a,b+1):mine[c]=g+c-a
  def draw(g): # flat list of what is drawn, in order
    a,b=L(LOCA+4*g),L(LOCA+4*g+4)
    if a>=b:return []
    q=GLYF+a;nc=I(q);q+=10
    if nc<0:
      r=[]
      while 1:
        fl,p,x,y=U(q),U(q+2),I(q+4),I(q+6);q+=8;s=1
        if fl&8:s=I(q)/16384;q+=2
        r+=[(('scaled',s,x,y,tuple(draw(p))) if s!=1 else ('at',x,y,tuple(draw(p))))]
        if not fl&32:return r
    end=[U(q+2*i) for i in range(nc)];q+=2*nc;assert U(q)==0;q+=2;n=end[-1]+1;x=y=0;r=[tuple(end)]
    for i in range(n):x+=I(q+n+2*i);y+=I(q+3*n+2*i);r.append((m[q+i]&1,x,y))
    return r
  def orig(n):
    g=G[n]
    if g.isComposite():return [(('scaled',c.transform[0][0],c.x,c.y,tuple(orig(c.glyphName))) if hasattr(c,'transform') else ('at',c.x,c.y,tuple(orig(c.glyphName)))) for c in g.components]
    if g.numberOfContours<=0:return []
    return [tuple(g.endPtsOfContours)]+[(k&1,x,y) for k,(x,y) in zip(g.flags,g.coordinates)]
  if set(mine)!=set(cm):bad+=1;print(path,'letters differ',len(mine),len(cm))
  gl=[(-1,0,'.notdef')]+[(c,mine[c],cm[c]) for c in sorted(cm)]
  for c,g,n in gl:
    if U(HMTX+4*g)!=f['hmtx'][n][0]:bad+=1;print(path,'width',c,n)
    if draw(g)!=orig(n):bad+=1;print(path,'drawing',c,n)
  # kerning as the engine applies it: in each table, the first part that has the pair
  T=[]
  if U(4):
    ll=KERN+U(KERN+8)
    for i in range(U(ll)):
      l=ll+U(ll+2+2*i);a,b=l+U(l+6),l+U(l+8);cov=lambda t:[U(t+U(t+2)+4+2*k) for k in range(U(t+U(t+2)+2))];one={}
      for k,g in enumerate(cov(a)):
        s=a+U(a+10+2*k);p=[(U(s+2+4*z),I(s+4+4*z)) for z in range(U(s))];one[g]=dict(p);assert [x for x,_ in p]==sorted(x for x,_ in p)
      cv=cov(b);assert cv==sorted(cv);d1,d2=b+U(b+8),b+U(b+10);n1,n2=U(b+12),U(b+14);T.append((one,set(cv),lambda g,d=d1:U(d+6+2*g),lambda g,d=d2:U(d+6+2*g),lambda i,j,b=b,n2=n2:I(b+16+2*(i*n2+j))))
  O=[]
  for l in (f['GPOS'].table.LookupList.Lookup if f['GPOS'].table.LookupList else []):
    a,b=[getattr(x,'ExtSubTable',x) for x in l.SubTable];O.append(({n:{r.SecondGlyph:r.Value1.XAdvance for r in p.PairValueRecord} for n,p in zip(a.Coverage.glyphs,a.PairSet)},set(b.Coverage.glyphs),b.ClassDef1.classDefs,b.ClassDef2.classDefs,[[(r.Value1.XAdvance if r.Value1 else 0) for r in q.Class2Record] for q in b.Class1Record]))
  assert len(T)==len(O);np=0
  for (o1,cv,k1,k2,val),(p1,pc,q1,q2,mat) in zip(T,O):
    A=[(g,o1.get(g),g in cv,k1(g) if g in cv else 0,p1.get(n),n in pc,mat[q1.get(n,0)]) for _,g,n in gl];B=[(g,n,k2(g),q2.get(n,0)) for _,g,n in gl]
    for g,a1,c1,r,b1,c2,row in A:
      for h,n,kc,qc in B:
        x=a1[h] if a1 and h in a1 else val(r,kc) if c1 else None;y=b1[n] if b1 and n in b1 else row[qc] if c2 else None;np+=y is not None
        if (x is None)!=(y is None) or x!=y:bad+=1;bad<20 and print(path,'pair',g,h,x,y)
  print('%-10s %d letters, %d pairs compared'%(os.path.basename(path),len(gl),np))
print('all the same' if not bad else 'DIFFERENT: %d'%bad);sys.exit(bad>0)
