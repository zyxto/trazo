import fs from 'fs';import {og,html,fonts} from './og.mjs';import satori from 'satori';import {Resvg} from '@resvg/resvg-js';import {Renderer} from '@takumi-rs/core';import {fromHtml} from '@takumi-rs/helpers/html';import {chromium} from 'playwright-core';
const out='/home/claude/trazo/out/';const med=a=>a.sort((x,y)=>x-y)[a.length>>1];
async function run(name,N,f){for(let i=0;i<Math.min(N,40);i++)await f();const t=[];let b;for(let i=0;i<N;i++){const a=performance.now();b=await f();t.push(performance.now()-a);}fs.writeFileSync(out+'cmp_'+name+'.png',b);console.log(name.padEnd(12),'mediana ms',med(t).toFixed(2),'min',t[0].toFixed(2),'bytes',b.length);}
const tree=og(),H=html(tree);
const r=new Renderer();for(const f of fonts)await r.registerFont(f).catch(async e=>{console.log(String(e));});
await run('takumi',150,async()=>{const {node,css}=fromHtml(H);return r.render(node,{width:1200,height:630,format:'png',css});});
await run('takumi_raw',150,async()=>{const {node,css}=fromHtml(H);return r.render(node,{width:1200,height:630,format:'raw',css});});
await run('satori',60,async()=>{const s=await satori(tree,{width:1200,height:630,fonts});return new Resvg(s,{font:{loadSystemFonts:false}}).render().asPng();});
const css=fonts.map(f=>`@font-face{font-family:'${f.name}';font-weight:${f.weight};src:url(data:font/ttf;base64,${f.data.toString('base64')})}`).join('');
const br=await chromium.launch({executablePath:process.env.CH});const pg=await br.newPage({viewport:{width:1200,height:630}});
await pg.setContent(`<style>${css}*{box-sizing:border-box}body{margin:0}</style><main>${H}</main>`);await pg.evaluate(()=>document.fonts.ready);
let i=0;await run('chromium',60,async()=>{await pg.evaluate(([h])=>{document.querySelector('main').innerHTML=h},[H]);return pg.screenshot({type:'png'});});
await br.close();
