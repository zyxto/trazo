# Compares src/img.c with Pillow (libjpeg-turbo, libpng): python3 img_test.py img.so photo...
import ctypes,sys,io,random
import numpy as np
from PIL import Image,ImageOps
L=ctypes.CDLL(sys.argv[1]);CAP=1<<28;mem=ctypes.create_string_buffer(CAP)
def dec(b,sh=0):
    p=ctypes.c_void_p();w=ctypes.c_int();h=ctypes.c_int();r=L.img_decode(b,len(b),sh,mem,ctypes.c_uint64(CAP),ctypes.byref(p),ctypes.byref(w),ctypes.byref(h))
    if r: return r
    return np.ctypeslib.as_array(ctypes.cast(p,ctypes.POINTER(ctypes.c_ubyte)),(h.value,w.value,4)).copy()
def premul(a):
    a=a.astype(int);r=a.copy();t=a[...,:3]*a[...,3:]+128;r[...,:3]=(t+(t>>8))>>8;return r
random.seed(1);np.random.seed(1);st={}
def rep(k,d):
    s=st.setdefault(k,[0,0,0]);s[0]+=1;s[1]=max(s[1],int(d.max()));s[2]+=float(d.mean())
src=[Image.open(f).convert('RGB') for f in sys.argv[2:]]
for it in range(400):
    im=random.choice(src);w,h=im.size;cw,ch=random.randint(1,min(w,300)),random.randint(1,min(h,300));x,y=random.randint(0,w-cw),random.randint(0,h-ch);im=im.crop((x,y,x+cw,y+ch));b=io.BytesIO()
    k=random.choice(['jpg','jpg','png']);
    if k=='jpg':
        m=random.choice(['RGB','RGB','RGB','L','CMYK']);im=im.convert(m);o=dict(quality=random.choice([20,60,90,100]),progressive=random.random()<.5,optimize=random.random()<.5)
        if m=='RGB':o['subsampling']=random.choice([0,1,2])
        if random.random()<.3:o['restart_marker_blocks']=random.randint(1,9)
        ex=random.randint(1,8)
        if m!='CMYK' and random.random()<.4:e=Image.Exif();e[0x112]=ex;o['exif']=e
        im.save(b,'JPEG',**o);b=b.getvalue();r=ImageOps.exif_transpose(Image.open(io.BytesIO(b)));name=f"jpg {m} {o.get('subsampling','')} {'prog' if o['progressive'] else 'base'}"
        if m=='CMYK':c=np.asarray(r).astype(int);t=(255-c[...,:3])*(255-c[...,3:])//255
        else:t=np.asarray(r.convert('RGB')).astype(int)
        a=dec(b)
        if isinstance(a,int):print('ERROR',a,name,o);continue
        if a.shape[:2]!=t.shape[:2]:print('TAMANO',a.shape,t.shape,name,o);continue
        rep(name,abs(a[...,:3].astype(int)-t))
    else:
        m=random.choice(['RGB','RGBA','L','LA','P','1','I;16','P2','P4','Pt']);a=np.asarray(im.convert('RGBA')).copy();a[...,3]=np.random.randint(0,256,a.shape[:2]);kw={}
        if m=='RGBA':im=Image.fromarray(a)
        elif m=='LA':im=Image.fromarray(a).convert('LA')
        elif m in('P','P2','P4','Pt'):n={'P':200,'P2':3,'P4':14,'Pt':50}[m];im=im.quantize(n);kw=dict(bits={'P':8,'P2':2,'P4':4,'Pt':8}[m]);kw.update(transparency=bytes(random.randint(0,255) for _ in range(20)) if m=='Pt' else b'\xff')
        elif m=='I;16':im=Image.fromarray(np.asarray(im.convert('L')).astype('uint16')*257)
        else:im=im.convert(m)
        im.save(b,'PNG',compress_level=random.choice([0,1,6,9]),**kw);b=b.getvalue()
        r=Image.open(io.BytesIO(b));t=(np.asarray(r).astype(int)>>8)[...,None].repeat(3,2) if m=='I;16' else None
        t=premul(np.asarray(r.convert('RGBA'))) if t is None else np.concatenate([t,np.full(t.shape[:2]+(1,),255)],2)
        a=dec(b)
        if isinstance(a,int):print('ERROR',a,'png',m);continue
        rep('png '+m,abs(a.astype(int)-t))
for k,v in sorted(st.items()):print(f'{k:26s} {v[0]:4d} casos, dif. max {v[1]}, media {v[2]/v[0]:.3f}')
im=src[0];b=io.BytesIO();im.save(b,'JPEG',quality=92);b=b.getvalue()
for s,d in ((1,2),(2,4),(3,8)):
    a=dec(b,s)[...,:3].astype(int);w,h=im.size;t=np.asarray(im.crop((0,0,w//d*d,h//d*d)).reduce(d)).astype(int);print('reducido 1/%d'%d,a.shape,'dif media con promedio exacto',abs(a[:t.shape[0],:t.shape[1]]-t).mean().round(2))
