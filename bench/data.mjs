// Random tables, read and drawn by the program (-D) and by the page (csv() in web/demo.html and trazo.wasm): the pictures must be the same.
// Usage: node bench/data.mjs [tables] [seed]     (after ./build.sh)
import fs from 'fs';import os from 'os';import path from 'path';import {spawnSync} from 'child_process';
const R=path.join(import.meta.dirname,'..'),N=+process.argv[2]||150;let k=+process.argv[3]||1;const r=n=>(k=k*48271%2147483647)%n,P=(...a)=>a[r(a.length)];
const src=fs.readFileSync(R+'/web/demo.html','utf8'),a=src.indexOf('function csv(t)'),csv=Function(src.slice(a,src.indexOf('\nconst pairs',a))+';return csv')();
const X=(await WebAssembly.instantiate(fs.readFileSync(R+'/out/trazo.wasm'),{})).instance.exports,enc=new TextEncoder(),room=X.memory.grow(4)*65536,T=fs.mkdtempSync(os.tmpdir()+'/trazo-');
const word=()=>Array.from({length:r(9)},()=>P('a','ñ','B','9',' ','  ','"',"'",'{','}','|','\\','\\n','$','$n0',',',';','\t','\n','\r\n','-','{x|gold}','“','€','//','#','@','=')).join('');
let pics=0,bad=0,none=0;
for(let i=0;i<N;i++){const sep=P(',',';','\t'),nl=P('\n','\r\n'),c=1+r(4),cell=()=>{const v=word();return r(5)&&(/["\n\r]/.test(v)||v.includes(sep)||!r(4))?P('',' ')+'"'+v.replace(/"/g,'""')+'"'+P('',' '):r(12)?v.replace(/[\n\r,;\t]/g,'').replace(/^ *"/,''):v};
  const head=Array.from({length:c},(_,j)=>P('n','N')+j+P('',' ')),t=P('','\ufeff')+[head.join(sep),...Array.from({length:1+r(5)},()=>Array.from({length:c},cell).join(sep)+(r(9)?'':nl))].join(nl)+P('',nl);
  const tz=`let n0 "sample"\ncanvas 500x${c*70+70} white pad=9\ntext $n0 20 #345\n`+head.map((_,j)=>`text "[$n${j}] {$n${j}|w=800}" 18 black\n`).join('');fs.writeFileSync(T+'/t.csv',t);fs.writeFileSync(T+'/t.tz',tz);fs.rmSync(T+'/o',{recursive:true,force:true});
  const p=spawnSync(R+'/out/trazo',['-j','2','-q','-D',T+'/t.csv','-d',T+'/o',T+'/t.tz'],{encoding:'utf8'}),rows=csv(t),fine=rows.length>1&&rows.every(x=>x.length===rows[0].length)&&!(t.replace(/""/g,'').match(/"/g)?.length%2&&/quote opens/.test(p.stderr));
  if(!fine||p.stderr){none++;if(p.signal||(fine&&!/quote opens/.test(p.stderr))||(!fine&&!p.stderr)){bad++;console.log('they do not agree on whether it is a table',JSON.stringify(t),p.stderr,p.signal)}continue}
  for(let y=1;y<rows.length;y++){X.setvalue(0,0,0,0,0);let q=room;const put=s=>{const b=enc.encode(s);new Uint8Array(X.memory.buffer).set(b,q);q+=b.length;return[q-b.length,b.length]};rows[0].forEach((n,j)=>X.setvalue(...put(n),...put(rows[y][j]),0));
    const b=enc.encode(tz);new Uint8Array(X.memory.buffer).set(b,X.input());const z=X.png(X.input(),b.length,0),w=z?Buffer.from(new Uint8Array(X.memory.buffer,z,X.outlen())):Buffer.alloc(0),f=T+`/o/t-${y}.png`,g=fs.existsSync(f)?fs.readFileSync(f):Buffer.alloc(0);
    pics++;if(!z||!w.equals(g)){bad++;if(bad<4)console.log('different, row',y,JSON.stringify(t))}}}
fs.rmSync(T,{recursive:true});console.log(`${N} tables, ${pics} pictures, ${none} refused by both, ${bad} different`);process.exit(bad?1:0);
