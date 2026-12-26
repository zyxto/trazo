// Transforms, clipping and paints against Chromium's transform / matrix() / matrix3d() / overflow / clip-path / backdrop-filter.
// node xf_chrome.mjs N SEED   (CH = path to chrome-headless-shell, TRAZO = folder of the engine)
import fs from 'fs';import {chromium} from 'playwright-core';import {execFileSync} from 'child_process';
const R=process.env.TRAZO||'/home/claude/trazo',T='/tmp/xfc';fs.mkdirSync(T,{recursive:true});let sd=+process.argv[3]||1;const rnd=()=>{sd=(sd*1103515245+12345)&0x7fffffff;return sd/0x7fffffff},ri=(a,b)=>a+Math.floor(rnd()*(b-a+1)),rf=(a,b,d=3)=>+(a+rnd()*(b-a)).toFixed(d),pick=a=>a[ri(0,a.length-1)];
const br=await chromium.launch({executablePath:process.env.CH}),pg=await br.newPage({viewport:{width:1200,height:900}}),mk=await br.newPage();
const photo='data:image/jpeg;base64,'+fs.readFileSync(R+'/fotos/gata.jpg').toString('base64'),f8=fs.readFileSync(process.env.INTER||'node_modules/@fontsource/inter/files/inter-latin-800-normal.woff').toString('base64');
const col=()=>'#'+[0,0,0].map(()=>ri(0,255).toString(16).padStart(2,'0')).join('');
function xf(){ // [trazo, css]
  const k=pick(['rot','rot','scale','skew','m6','m16','m16','mix']),o=rnd()<.3?[rf(0,1,2),rf(0,1,2)]:null,O=o?` origin=${o}`:'',C=o?`transform-origin:${o[0]*100}% ${o[1]*100}%;`:'';
  if(k=='rot'){const a=rf(-180,180,1);return[`rot=${a}`+O,`${C}transform:rotate(${a}deg)`]}
  if(k=='scale'){const a=pick([rf(.4,1.5),-1]),b=rf(.4,1.5);return[`scale=${a},${b}`+O,`${C}transform:scale(${a},${b})`]}
  if(k=='skew'){const a=rf(-35,35,1),b=pick([0,rf(-20,20,1)]);return[`skew=${a},${b}`+O,`${C}transform:skew(${a}deg,${b}deg)`]}
  if(k=='mix'){const a=rf(-90,90,1),b=rf(.5,1.3),c=rf(-20,20,1);return[`rot=${a} scale=${b} skew=${c}`+O,`${C}transform:rotate(${a}deg) skewX(${c}deg) scale(${b})`]}
  if(k=='m6'){const m=[rf(.5,1.2),rf(-.5,.5),rf(-.5,.5),rf(.5,1.2),rf(-20,20),rf(-20,20)];return[`matrix=${m}`+O,`${C}transform:matrix(${m})`]}
  const ax=rf(-55,55)*Math.PI/180,ay=rf(-55,55)*Math.PI/180,p=ri(400,1200),cx=Math.cos(ax),sx=Math.sin(ax),cy=Math.cos(ay),sy=Math.sin(ay);
  let m=[cy,sx*sy,-cx*sy,0, 0,cx,sx,0, sy,-sx*cy,cx*cy,0, 0,0,0,1];for(let c=0;c<4;c++)m[c*4+3]=-m[c*4+2]/p+(c==3?1:0);m=m.map(v=>+v.toFixed(7));return[`matrix=${m}`+O,`${C}transform:matrix3d(${m})`]}
const N=+process.argv[2]||10,tot={};let worst=0;
const KIND=['liso','degradado','radial','borde','sombra','foto','anidado','clip','clip triángulo','vidrio','texto'];
for(let t=0;t<N;t++){let tz='canvas 1200x900 #f4f1ea\n',ht=`<!DOCTYPE html><style>@font-face{font-family:I;src:url(data:font/woff;base64,${f8})}*{box-sizing:border-box;margin:0}body{background:#f4f1ea;overflow:hidden}div,img{position:absolute;display:block}.c{overflow:hidden;width:300px;height:300px;isolation:isolate}</style>`;const bx=[];
 for(let i=0;i<12;i++){const X=(i%4)*300,Y=(i/4|0)*300,w=ri(80,180),h=ri(80,180),x=(300-w>>1),y=(300-h>>1),k=KIND[(t*12+i)%KIND.length],r=pick([0,ri(4,40),500]),[a,c]=xf(),c1=col(),c2=col(),c3=col();bx.push([X,Y,k,a]);
  tz+=`col 300x300 at=${X},${Y} clip\n`;ht+=`<div class="c" style="left:${X}px;top:${Y}px">`;const B=`left:${x}px;top:${y}px;width:${w}px;height:${h}px;border-radius:${r}px;`,A=`${w}x${h} at=${x},${y} r=${r}`;
  if(k=='liso'){tz+=`  col ${A} ${c1} ${a}\n`;ht+=`<div style="${B}background:${c1};${c}"></div>`}
  else if(k=='degradado'){const g=ri(0,359);tz+=`  col ${A} ${c1}>${c2}>${c3}@${g} ${a}\n`;ht+=`<div style="${B}background:linear-gradient(${g}deg,${c1},${c2},${c3});${c}"></div>`}
  else if(k=='radial'){tz+=`  col ${A} ${c1}>${c2}@r ${a}\n`;ht+=`<div style="${B}background:radial-gradient(closest-side,${c1},${c2});${c}"></div>`}
  else if(k=='borde'){const s=ri(2,14);tz+=`  col ${A} ${c1} stroke=${s},${c2} ${a}\n`;ht+=`<div style="${B}background:${c1};border:${s}px solid ${c2};${c}"></div>`}
  else if(k=='sombra'){const s=ri(0,20),b=ri(4,40);tz+=`  col ${A} #ffffff80 shadow=${s},${b},#000000b0 ${a}\n`;ht+=`<div style="${B}background:#ffffff80;box-shadow:0 ${s}px ${b}px #000000b0;${c}"></div>`}
  else if(k=='foto'){tz+=`  col ${A} @gata.jpg ${a}\n`;ht+=`<img src="${photo}" style="${B}object-fit:cover;${c}">`}
  else if(k=='anidado'){const[a2,cc]=xf();tz+=`  col ${A} ${c1} ${a}\n    col 60x50 at=15,10 r=8 ${c2} ${a2}\n`;ht+=`<div style="${B}background:${c1};${c}"><div style="left:15px;top:10px;width:60px;height:50px;border-radius:8px;background:${c2};${cc}"></div></div>`}
  else if(k=='clip'){const[a2,cc]=xf();tz+=`  col ${A} ${c1} clip ${a}\n    col 100x90 at=-20,-15 ${c2} ${a2}\n    col 90x90 at=60,50 r=45 ${c3}\n`;ht+=`<div style="${B}background:${c1};overflow:hidden;${c}"><div style="left:-20px;top:-15px;width:100px;height:90px;background:${c2};${cc}"></div><div style="left:60px;top:50px;width:90px;height:90px;border-radius:45px;background:${c3}"></div></div>`}
  else if(k=='clip triángulo'){tz+=`  triangle ${w}x${h} at=${x},${y} ${c1} clip ${a}\n    col 100x90 at=-20,20 ${c2}\n    img @gata.jpg 90x90 at=60,50\n`;ht+=`<div style="left:${x}px;top:${y}px;width:${w}px;height:${h}px;background:${c1};clip-path:polygon(50% 0,100% 100%,0 100%);${c}"><div style="left:-20px;top:20px;width:100px;height:90px;background:${c2}"></div><img src="${photo}" style="left:60px;top:50px;width:90px;height:90px;object-fit:cover"></div>`}
  else if(k=='vidrio'){const b=ri(2,14);tz+=`  col 300x300 at=0,0 ${c1}>${c2}@90\n  col 120x300 at=90,0 ${c3}\n  col ${A} blur=${b} #ffffff40 ${a}\n`;ht+=`<div style="left:0;top:0;width:300px;height:300px;background:linear-gradient(90deg,${c1},${c2})"></div><div style="left:90px;top:0;width:120px;height:300px;background:${c3}"></div><div style="${B}backdrop-filter:blur(${b}px);background:#ffffff40;${c}"></div>`}
  else{tz+=`  text "Hola gHx" 44 w=800 #111 lh=1.25 at=50,120 ${a}\n`;ht+=`<div style="left:50px;top:120px;font:800 44px/1.25 I;text-rendering:geometricPrecision;font-feature-settings:'liga' 0,'calt' 0;white-space:nowrap;color:#111;${c}">Hola gHx</div>`}
  ht+='</div>'}
 fs.writeFileSync(T+'/a.tz',tz);execFileSync(R+'/out/trazo',['-q','-i',R+'/fotos',T+'/a.tz',T+'/o.png'],{stdio:'inherit'});await pg.setContent(ht);await pg.evaluate(()=>document.fonts.ready);const buf=await pg.screenshot(),shot='data:image/png;base64,'+buf.toString('base64'),our='data:image/png;base64,'+fs.readFileSync(T+'/o.png').toString('base64');
 const res=await mk.evaluate(async([a,b,bx])=>{const g=async u=>{const i=new Image;i.src=u;await i.decode();const c=new OffscreenCanvas(1200,900),x=c.getContext('2d');x.drawImage(i,0,0);return x.getImageData(0,0,1200,900).data};const A=await g(a),B=await g(b);return bx.map(([x,y])=>{let big=0,s=0;for(let j=y;j<y+300;j++)for(let i=x;i<x+300;i++){const k=(j*1200+i)*4,d=Math.max(Math.abs(A[k]-B[k]),Math.abs(A[k+1]-B[k+1]),Math.abs(A[k+2]-B[k+2]));s+=d;if(d>40)big++}return[s/9e4,big/900]})},[shot,our,bx]);
 let hit=0;res.forEach((r,i)=>{const o=tot[bx[i][2]]??={n:0,m:0,b:0,w:0};o.n++;o.m+=r[0];o.b+=r[1];if(r[1]>o.w){o.w=r[1];o.what=bx[i][3];o.at=`${t}:${i}`}if(r[1]>worst){worst=r[1];hit=1}});if(hit){fs.copyFileSync(T+'/a.tz',T+'/worst.tz');fs.copyFileSync(T+'/o.png',T+'/worst_t.png');fs.writeFileSync(T+'/worst_c.png',buf)}}
for(const k of KIND){const o=tot[k];if(o)console.log(k.padEnd(15),'n',String(o.n).padStart(3),' media',(o.m/o.n).toFixed(2),' px>40:',(o.b/o.n).toFixed(2)+'%  peor',o.w.toFixed(2)+'%',o.at,o.what.slice(0,70))}
await br.close();
