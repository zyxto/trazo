// Ends, corners, dashes and sides of a stroke, against Chromium's SVG strokes: CH=chrome-headless-shell node bench/stroke_chrome.mjs [pages] [seed]
// Trazo fits the dashes to the line; the page gets the same lengths, already fitted.
import fs from 'fs';import os from 'os';import path from 'path';import zlib from 'zlib';import {execFileSync} from 'child_process';import {fileURLToPath} from 'url';
const R=path.join(path.dirname(fileURLToPath(import.meta.url)),'..'),T=fs.mkdtempSync(path.join(os.tmpdir(),'stroke')),N=+process.argv[2]||10;let sd=+process.argv[3]||1;
const rnd=()=>{sd=sd+0x6d2b79f5|0;let t=Math.imul(sd^sd>>>15,1|sd);t=t+Math.imul(t^t>>>7,61|t)^t;return((t^t>>>14)>>>0)/2**32},ri=(a,b)=>a+Math.floor(rnd()*(b-a+1)),hex=()=>'#'+[0,0,0].map(()=>ri(0,255).toString(16).padStart(2,'0')).join('');
function png(f){const b=fs.readFileSync(f),w=b.readUInt32BE(16),h=b.readUInt32BE(20),n=b[25]===6?4:3,z=[];for(let p=8;p<b.length;){const l=b.readUInt32BE(p);if(b.toString('latin1',p+4,p+8)==='IDAT')z.push(b.subarray(p+8,p+8+l));p+=l+12}
  const d=zlib.inflateSync(Buffer.concat(z)),s=w*n,o=new Uint8Array(s*h);for(let y=0;y<h;y++){const t=d[y*(s+1)];for(let x=0;x<s;x++){const v=d[y*(s+1)+1+x],a=x>=n?o[y*s+x-n]:0,u=y?o[(y-1)*s+x]:0,c=x>=n&&y?o[(y-1)*s+x-n]:0;let q=0;if(t===1)q=a;else if(t===2)q=u;else if(t===3)q=a+u>>1;else if(t===4){const p=a+u-c,i=Math.abs(p-a),j=Math.abs(p-u),k=Math.abs(p-c);q=i<=j&&i<=k?a:j<=k?u:c}o[y*s+x]=v+q}}return{w,h,n,o}}
const tot={};
for(let t=0;t<N;t++){let tz='canvas 1200x810 #e9edf2\n',ht='<!DOCTYPE html><style>*{box-sizing:border-box;margin:0}body{background:#e9edf2}svg{position:absolute;overflow:visible}</style>';const cells=[];
  for(let i=0;i<12;i++){const x=(i%4)*300+70,y=(i/4|0)*270+60,k=['open','closed','curve','dashed','box dashed','box side'][ri(0,5)],c=hex()+(rnd()<.5?'':ri(60,255).toString(16).padStart(2,'0')),sw=ri(2,26),cap=['round','butt','square'][ri(0,2)],join=['round','miter','bevel'][ri(0,2)];cells.push(k);
    let d,o='',e='';if(k.startsWith('box')){const w=ri(60,160),h=ri(60,150),s=k==='box side'?ri(0,2):0,z=(1-s)*sw/2,X=z,Y=z,A=w-2*z,B=h-2*z; // s: in, center, out
      if(k==='box dashed'){const a=ri(sw+2,sw+24),g=ri(4,20),p=a+g,f=l=>l/Math.max(1,Math.round(l/p))/p;if(A<p||B<p||sw>Math.min(w,h)/2){cells[i]='skipped';continue}
        const side=(x0,y0,x1,y1,l)=>{const q=f(l),n=Math.round(l/p/q),ux=(x1-x0)/l,uy=(y1-y0)/l;let r='';for(let j=0;j<n;j++){const m=j*p*q+a*q/2,M=(j+1)*p*q-a*q/2;r+=`M${x0+ux*m} ${y0+uy*m}L${x0+ux*M} ${y0+uy*M}`}return r}; // the gaps, cut out of a whole frame
        const gaps=side(X,Y,X+A,Y,A)+side(X+A,Y,X+A,Y+B,B)+side(X+A,Y+B,X,Y+B,A)+side(X,Y+B,X,Y,B);
        tz+=`col ${w}x${h} at=${x},${y} stroke=${sw},${c.slice(0,7)} dash=${a},${g}\n`;ht+=`<svg style="left:${x}px;top:${y}px" width="${w}" height="${h}"><rect x="${X}" y="${Y}" width="${A}" height="${B}" fill="none" stroke="${c.slice(0,7)}" stroke-width="${sw}"/><path d="${gaps}" stroke="#e9edf2" stroke-width="${sw}"/></svg>`;continue}
      if(sw>Math.min(w,h)/2){cells[i]='skipped';continue}
      const r=rnd()<.4?0:ri(sw,Math.min(w,h)/2|0),R=r&&Math.max(r-z,0);tz+=`col ${w}x${h} at=${x},${y} r=${r} stroke=${sw},${c} side=${['in','center','out'][s]}\n`;ht+=`<svg style="left:${x}px;top:${y}px" width="${w}" height="${h}"><rect x="${X}" y="${Y}" width="${A}" height="${B}" rx="${R}" fill="none" stroke="${c}" stroke-width="${sw}"/></svg>`;continue}
    const P=Array.from({length:ri(3,4)},()=>[ri(0,160),ri(0,150)]);d=k==='curve'?`M${P[0].join(' ')}C${[P[1],P[2],[ri(0,160),ri(0,150)]].flat().join(' ')}`:'M'+P.map(p=>p.join(' ')).join('L')+(k==='closed'?'Z':'');
    if(k==='dashed'){const L=P.slice(1).reduce((s,p,j)=>s+Math.hypot(p[0]-P[j][0],p[1]-P[j][1]),0),a=ri(4,40),g=ri(4,30),n=Math.round((L-a)/(a+g)),q=n>0?L/(n*(a+g)+a):1;o=` dash=${a},${g}`;e=` stroke-dasharray="${a*q} ${g*q}"`}
    tz+=`path "${d}" 160 at=${x},${y} vb=160 stroke=${sw},${c} cap=${cap} join=${join}${o}\n`;ht+=`<svg style="left:${x}px;top:${y}px" width="160" height="160"><path d="${d}" fill="none" stroke="${c}" stroke-width="${sw}" stroke-linecap="${cap}" stroke-linejoin="${join}"${e}/></svg>`}
  const L=tz.split('\n'),at={};let q=1;cells.forEach((k,i)=>{if(k!=='skipped')at[i]=L[q++]});
  fs.writeFileSync(T+'/a.tz',tz);fs.writeFileSync(T+'/a.html',ht);execFileSync(R+'/out/trazo',['-q',T+'/a.tz',T+'/a.png'],{stdio:'inherit'});
  execFileSync(process.env.CH,['--headless','--no-sandbox','--disable-gpu','--hide-scrollbars','--force-color-profile=srgb','--window-size=1200,810','--screenshot='+T+'/b.png','file://'+T+'/a.html'],{stdio:'ignore'});
  const A=png(T+'/a.png'),B=png(T+'/b.png');cells.forEach((k,i)=>{if(k==='skipped')return;const X=(i%4)*300,Y=(i/4|0)*270,o=tot[k]??={n:0,sum:0,big:0,worst:0};let s=0,g=0;for(let y=Y;y<Y+270;y++)for(let x=X;x<X+300;x++){let m=0;for(let c=0;c<3;c++)m=Math.max(m,Math.abs(A.o[(y*A.w+x)*A.n+c]-B.o[(y*B.w+x)*B.n+c]));s+=m;g+=m>24}
    s/=81000;o.n++;o.sum+=s;o.big+=g/810;if(s>=o.worst){o.worst=s;o.at=at[i]}})}
for(const k of Object.keys(tot).sort()){const o=tot[k];console.log(k.padEnd(13),'n',o.n,'mean',(o.sum/o.n).toFixed(2),'/255  px off >24:',(o.big/o.n).toFixed(2)+'%','worst',o.worst.toFixed(2),o.at)}
fs.rmSync(T,{recursive:true});
