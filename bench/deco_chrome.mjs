// Outer and inner shadows, several at a time, and arcs, against Chromium's box-shadow and SVG arcs: CH=chrome-headless-shell node bench/deco_chrome.mjs [pages] [seed]
import fs from 'fs';import os from 'os';import path from 'path';import zlib from 'zlib';import {execFileSync} from 'child_process';import {fileURLToPath} from 'url';
const R=path.join(path.dirname(fileURLToPath(import.meta.url)),'..'),T=fs.mkdtempSync(path.join(os.tmpdir(),'deco')),N=+process.argv[2]||10;let sd=+process.argv[3]||1;
const rnd=()=>{sd=sd+0x6d2b79f5|0;let t=Math.imul(sd^sd>>>15,1|sd);t=t+Math.imul(t^t>>>7,61|t)^t;return((t^t>>>14)>>>0)/2**32},ri=(a,b)=>a+Math.floor(rnd()*(b-a+1)),hex=()=>'#'+[0,0,0].map(()=>ri(0,255).toString(16).padStart(2,'0')).join('');
function png(f){const b=fs.readFileSync(f),w=b.readUInt32BE(16),h=b.readUInt32BE(20),n=b[25]===6?4:3,z=[];for(let p=8;p<b.length;){const l=b.readUInt32BE(p);if(b.toString('latin1',p+4,p+8)==='IDAT')z.push(b.subarray(p+8,p+8+l));p+=l+12}
  const d=zlib.inflateSync(Buffer.concat(z)),s=w*n,o=new Uint8Array(s*h);for(let y=0;y<h;y++){const t=d[y*(s+1)];for(let x=0;x<s;x++){const v=d[y*(s+1)+1+x],a=x>=n?o[y*s+x-n]:0,u=y?o[(y-1)*s+x]:0,c=x>=n&&y?o[(y-1)*s+x-n]:0;let q=0;if(t===1)q=a;else if(t===2)q=u;else if(t===3)q=a+u>>1;else if(t===4){const p=a+u-c,i=Math.abs(p-a),j=Math.abs(p-u),k=Math.abs(p-c);q=i<=j&&i<=k?a:j<=k?u:c}o[y*s+x]=v+q}}return{w,h,n,o}}
const tot={};
for(let t=0;t<N;t++){let tz='canvas 1200x810 #e9edf2\n',ht='<!DOCTYPE html><style>*{box-sizing:border-box;margin:0}body{background:#e9edf2}div,svg{position:absolute;overflow:visible}</style>';const cells=[];
  for(let i=0;i<12;i++){const x=(i%4)*300+80,y=(i/4|0)*270+70,w=ri(60,140),h=ri(60,130),k=['outer','inner','both','inner+border','slice','ring','line'][ri(0,6)];cells.push(k);
    if(['slice','ring','line'].includes(k)){const a=ri(-360,360),s=ri(5,355),c=hex(),sw=ri(2,24),inner=ri(2,9)/10,rx=w/2-(k==='line'?sw/2:0),ry=h/2-(k==='line'?sw/2:0),P=(d,q)=>`${w/2+rx*q*Math.sin(d*Math.PI/180)} ${h/2-ry*q*Math.cos(d*Math.PI/180)}`,big=s>180?1:0,arc=(d,q,f)=>`A${rx*q} ${ry*q} 0 ${big} ${f} ${P(d,q)}`;
      tz+=`arc ${w}x${h} at=${x},${y} from=${a} to=${a+s} ${k==='line'?`stroke=${sw},${c}`:k==='ring'?`inner=${inner} ${c}`:c}\n`;
      const d=k==='line'?`M${P(a,1)}${arc(a+s,1,1)}`:k==='ring'?`M${P(a,1)}${arc(a+s,1,1)}L${P(a+s,inner)}${arc(a,inner,0)}Z`:`M${w/2} ${h/2}L${P(a,1)}${arc(a+s,1,1)}Z`;
      ht+=`<svg style="left:${x}px;top:${y}px" width="${w}" height="${h}"><path d="${d}" ${k==='line'?`fill="none" stroke="${c}" stroke-width="${sw}" stroke-linecap="round"`:`fill="${c}"`}/></svg>`;continue}
    const r=rnd()<.3?0:ri(2,70),f=hex(),bw=k==='inner+border'?ri(1,12):0,bc=hex(),sh=[];for(let j=k==='both'?ri(2,4):1;j--;)sh.push([k==='outer'?0:k==='both'?ri(0,1):1,ri(-20,20),ri(0,40),hex()+ri(60,255).toString(16).padStart(2,'0')]);
    tz+=`col ${w}x${h} at=${x},${y} r=${r} ${f} ${bw?`stroke=${bw},${bc} `:''}${sh.map(([q,o,b,c])=>`shadow=${q?'inset,':''}${o},${b},${c}`).join(' ')}\n`;
    ht+=`<div style="left:${x}px;top:${y}px;width:${w}px;height:${h}px;border-radius:${r}px;background:${f};${bw?`border:${bw}px solid ${bc};`:''}box-shadow:${sh.map(([q,o,b,c])=>`${q?'inset ':''}0 ${o}px ${b}px ${c}`).join(',')}"></div>`}
  fs.writeFileSync(T+'/a.tz',tz);fs.writeFileSync(T+'/a.html',ht);execFileSync(R+'/out/trazo',['-q',T+'/a.tz',T+'/a.png'],{stdio:'inherit'});
  execFileSync(process.env.CH,['--headless','--no-sandbox','--disable-gpu','--hide-scrollbars','--force-color-profile=srgb','--window-size=1200,810','--screenshot='+T+'/b.png','file://'+T+'/a.html'],{stdio:'ignore'});
  const A=png(T+'/a.png'),B=png(T+'/b.png');cells.forEach((k,i)=>{const X=(i%4)*300,Y=(i/4|0)*270,o=tot[k]??={n:0,sum:0,big:0,worst:0};let s=0,g=0;for(let y=Y;y<Y+270;y++)for(let x=X;x<X+300;x++){let m=0;for(let c=0;c<3;c++)m=Math.max(m,Math.abs(A.o[(y*A.w+x)*A.n+c]-B.o[(y*B.w+x)*B.n+c]));s+=m;g+=m>24}
    s/=81000;o.n++;o.sum+=s;o.big+=g/810;if(s>o.worst){o.worst=s;o.at=tz.split('\n')[i+1]}})}
for(const k of Object.keys(tot).sort()){const o=tot[k];console.log(k.padEnd(13),'n',o.n,'mean',(o.sum/o.n).toFixed(2),'/255  px off >24:',(o.big/o.n).toFixed(2)+'%','worst',o.worst.toFixed(2),o.at)}
fs.rmSync(T,{recursive:true});
