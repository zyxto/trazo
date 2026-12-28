// Random nested layouts (row, wrap, col, grid) laid out by Trazo (wasm) and by Chromium; compares every box.
// usage: CH=path/to/chrome node layout_test.mjs N SEED [depth]     LIM=1 adds minw= maxw= minh= maxh=
import fs from 'fs';import {chromium} from 'playwright-core';
const N=+process.argv[2]||2000,depth=+process.argv[4]||3;let sd=+process.argv[3]||1;const R=n=>{sd=(sd+0x6d2b79f5)|0;let t=Math.imul(sd^sd>>>15,1|sd);t=t+Math.imul(t^t>>>7,61|t)^t;return ((t^t>>>14)>>>0)%n},P=(...a)=>a[R(a.length)];
const e=(await WebAssembly.instantiate(fs.readFileSync(process.env.WASM||'/home/claude/trazo/out/trazo.wasm'),{})).instance.exports;
const AL={start:'flex-start',center:'center',end:'flex-end',stretch:'stretch',between:'space-between'};
function gen(d,par){ // -> [trazo lines, html]
  const leaf=d==0||R(3)==0,t=leaf?'col':P('row','row','col','grid'),A=[],S=['display:'+(t=='grid'?'grid':'flex')];if(t=='col')S.push('flex-direction:column');
  let w=leaf?P('n','n','n','f','w'):P('a','a','n','f','w'),h=leaf?P('n','n','n','f'):P('a','a','a','n','f');if(!leaf&&h=='f'&&par=='col')h='a';const nw=20+R(depth>1?90:140),nh=10+R(depth>1?40:70),wt=1+R(3);
  const dw=w=='n'?nw:w=='f'?'*':w=='w'?wt+'*':'_',dh=h=='n'?nh:h=='f'?'*':'_';if(dw!='_'||dh!='_')A.push(dw+'x'+dh);
  const fw=w=='f'?1:w=='w'?wt:0;
  if(par=='row'){S.push(w=='n'?`flex:none;width:${nw}px`:fw?`flex:${fw} 1 0`:'flex:0 1 auto');if(h=='n')S.push(`height:${nh}px`)}
  else if(par=='col'){S.push(h=='n'?`flex:none;height:${nh}px`:h=='f'?'flex:1 1 0':'flex:none');if(w=='n')S.push(`width:${nw}px`)}
  else{if(w=='n')S.push(`width:${nw}px`);if(h=='n')S.push(`height:${nh}px`)}
  if(R(5)==0&&!(fw&&par=='col')&&h!='f'){const a=P('start','center','end','stretch');A.push('self='+a);S.push('align-self:'+AL[a])}
  const Q=process.env.LIM;if(fw&&par=='col')S.push(Q?'width:100%':'align-self:stretch');if(fw&&par=='grid')S.push(Q?'width:100%':'justify-self:stretch'); // with a limit, * keeps the parent's align=
 if(h=='f'&&par!='col'){S.push('align-self:stretch');if(Q)A.push('self=stretch')}
  if(par=='grid')S.push('min-width:auto;min-height:auto');
  if(par=='grid'){let c=P(1,1,1,2,3),r=P(1,1,1,2);const at=R(8)==0;if(at&&c==3)c=1;const x=1+R(4-c),y=1+R(3);if(c>1||r>1){A.push(`span=${c}x${r}`)}if(at){A.push(`cell=${x},${y}`);S.push(`grid-column:${x}/span ${c};grid-row:${y}/span ${r}`)}else S.push(`grid-column:span ${c};grid-row:span ${r}`)}
  if(Q&&R(2))for(let i=0,k=1+R(2);i<k;i++){const m=P('min','max'),z=P('w','w','h'),v=30+R(z=='w'?220:120);A.push(m+z+'='+v);S.push(`${m}-${z=='w'?'width':'height'}:${v}px`)}
  const tz=[],html=[];if(!leaf){const pad=fw||h=='f'||(h=='n'&&nh<30)||(w=='n'&&nw<30)?0:P(0,0,8,14),g=P(0,6,10),g2=P(g,12);if(pad){A.push('pad='+pad);S.push(`padding:${pad}px`)}A.push(`gap=${g},${g2}`);S.push(`gap:${g}px ${g2}px`);
    const al=P(null,null,'start','center','end','stretch'),ju=P(null,null,'start','center','end',t=='grid'?'stretch':'between');if(al){A.push('align='+al);S.push('align-items:'+AL[al])}if(ju){A.push('justify='+ju);S.push((t=='grid'?'justify-items:':'justify-content:')+AL[ju])}
    if(t=='row'&&R(2)){A.push('wrap');S.push('flex-wrap:wrap')}
    if(t=='grid'){const T=()=>P(['*','minmax(0,1fr)'],['*','minmax(0,1fr)'],['2*','minmax(0,2fr)'],['_','auto'],[String(30+R(90)),0]).slice(),mk=n=>{const v=[];for(let i=0;i<n;i++){const q=T();if(!q[1])q[1]=q[0]+'px';v.push(q)}return v};
      const c=mk(3);A.push('cols='+c.map(x=>x[0]));S.push('grid-template-columns:'+c.map(x=>x[1]).join(' '));if(R(3)==0){const r=mk(1+R(2));A.push('rows='+r.map(x=>x[0])+(r.length==1?',_':''));S.push('grid-template-rows:'+r.map(x=>x[1]).join(' ')+(r.length==1?' auto':''))}}
    for(let i=0,n=1+R(6);i<n;i++){const[a,b]=gen(d-1,t);tz.push(...a.map(l=>' '+l));html.push(b)}}
  return [[t+' '+A.join(' '),...tz],`<div style="${S.join(';')}">${html.join('')}</div>`]}
const br=await chromium.launch({executablePath:process.env.CH}),pg=await br.newPage({viewport:{width:900,height:700}});await pg.setContent('<!DOCTYPE html><style>*{box-sizing:border-box;margin:0;min-width:0;min-height:0}</style><main></main>');
let fitN=0,fitBad=0,bad=0,boxes=0,off=0,shown=0;
for(let i=0;i<N;i+=100){const L=[];for(let j=0;j<100&&i+j<N;j++){const dirs=P('col','row'),[a,b]=gen(depth,dirs);L.push([[`canvas 800x600`,`${dirs} *x*`,...a.map(l=>' '+l)].join('\n'),`<div style="width:800px;height:600px;position:relative;display:flex;flex-direction:${dirs=='col'?'column':'row'}">${b}</div>`])}
  const got=await pg.evaluate(L=>L.map(h=>{const m=document.querySelector('main');m.innerHTML=h;const o=m.firstChild.getBoundingClientRect();return [...m.firstChild.querySelectorAll('div')].map(x=>{const r=x.getBoundingClientRect();const p=x.parentElement.getBoundingClientRect();return [r.x-o.x,r.y-o.y,r.width,r.height,r.x<p.x-1||r.y<p.y-1||r.right>p.right+1||r.bottom>p.bottom+1]})}),L.map(x=>x[1]));
  L.forEach(([s],j)=>{const b=new TextEncoder().encode(s);new Uint8Array(e.memory.buffer,e.input(),b.length).set(b);const p=e.render(e.input(),b.length,0);const q=e.nodes()>>2,f=new Float32Array(e.memory.buffer),n=f[q];let w=0;const ex=got[j];if(!p||n-1!=ex.length){console.log('?',n,ex.length,s);bad++;return}
    let first=-1;const fits=!ex.some(v=>v[4]);fitN+=fits;for(let k=1;k<n;k++){const d=Math.max(...[0,1,2,3].map(z=>Math.abs(f[q+1+k*6+1+z]-ex[k-1][z])));boxes++;if(d>.75){off++;if(first<0)first=k}}if(first>=0){bad++;fitBad+=fits;if((fits||!process.env.FIT)&&shown++<(+process.env.V||0)){const k=first;console.log(s.split('\n').map((l,z)=>(z-1==k?'>> ':'   ')+l+(z>1?'   # tz '+[0,1,2,3].map(y=>+f[q+1+(z-1)*6+1+y].toFixed(1))+'  cr '+ex[z-2].slice(0,4).map(v=>+v.toFixed(1)):'')).join('\n')+'\n')}}})}
console.log(`${N} composiciones, ${boxes} cajas: ${bad} composiciones y ${off} cajas distintas. Sin desbordes: ${fitBad} de ${fitN}`);await br.close();
