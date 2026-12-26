# Across first, then down, as the engine does (Pillow swaps the order in some cases). Scaling against Pillow (bicubic). Whole-pixel boxes, PNG sources, so only the resampler is compared.
import subprocess,random,sys,os,numpy as np
from PIL import Image
random.seed(int(sys.argv[2]) if len(sys.argv)>2 else 1);T='/tmp/fitt';os.makedirs(T,exist_ok=True);R=os.path.dirname(os.path.abspath(__file__))+'/..';src=Image.open(R+'/fotos/gata.jpg').convert('RGB');worst={False:0,True:0};tot={False:[],True:[]}
for k in range(int(sys.argv[1]) if len(sys.argv)>1 else 100):
    w,h=random.randint(1,400),random.randint(1,300);im=src.crop((0,0,w,h)) if random.random()<.5 else src.resize((w,h));al=random.random()<.4
    if al:im=im.convert('RGBA');im.putalpha(Image.fromarray((np.random.RandomState(k).rand(h,w)*255).astype('u1')))
    im.save(T+'/a.png');W,H=random.randint(16,600),random.randint(16,500);bg=(20,120,200);open(T+'/a.tz','w').write(f'canvas {W}x{H} #1478c8\ncol *x* @a.png fit=fill\n')
    p=subprocess.run([R+'/out/trazo','-q','-i',T,T+'/a.tz',T+'/o.png'],capture_output=True,text=True);assert p.returncode==0,p.stdout+p.stderr
    o=np.asarray(Image.open(T+'/o.png').convert('RGB')).astype(int)
    if al: # premultiplied, then over the background
        q=np.asarray(im.convert('RGBa').resize((W,h),3).resize((W,H),3)).astype(float);q[...,:3]=np.minimum(q[...,:3],q[...,3:]);e=q[...,:3]+np.array(bg)*(255-q[...,3:])/255
    else: e=np.asarray(im.resize((W,H),3)).astype(float)
    d=np.abs(o-e);tot[al].append(d.mean());worst[al]=max(worst[al],d.max())
for al in tot:print('with transparency' if al else 'opaque',len(tot[al]),'cases, mean diff %.3f'%np.mean(tot[al]),'max %.1f'%worst[al])
