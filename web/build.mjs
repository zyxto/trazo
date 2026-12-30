// Makes out/demo.html: every example and a playground, in one file that opens with a double click.
// Usage: node web/build.mjs [fonts folder]     (after ./build.sh)
// Fonts are not part of the project: whatever .ttf the folder has (fonts/extra by default) is put inside the page.
import fs from 'fs';import path from 'path';import {fileURLToPath} from 'url';
const R=path.join(path.dirname(fileURLToPath(import.meta.url)),'..'),at=(...p)=>path.join(R,...p),b64=f=>fs.readFileSync(f).toString('base64');
const fonts=process.argv[2]?path.resolve(process.argv[2]):at('fonts/extra'),ls=(d,re)=>fs.existsSync(d)?fs.readdirSync(d).filter(f=>re.test(f)).sort():[];
const data={
  wasm:b64(at('out/trazo.wasm')),spec:fs.readFileSync(at('src/spec.txt'),'utf8'),
  examples:Object.fromEntries(ls(at('ejemplos'),/\.tz$/).map(f=>[f.slice(0,-3),fs.readFileSync(at('ejemplos',f),'utf8')])),
  tables:Object.fromEntries(ls(at('ejemplos'),/\.csv$/).map(f=>[f.slice(0,-4),fs.readFileSync(at('ejemplos',f),'utf8')])),
  images:Object.fromEntries(ls(at('fotos'),/\.(jpe?g|png)$/i).map(f=>[f,b64(at('fotos',f))])),
  fonts:Object.fromEntries(ls(fonts,/\.ttf$/i).map(f=>[f,b64(path.join(fonts,f))])),
};
const out=fs.readFileSync(at('web/demo.html'),'utf8').replace('/*@GUIDE@*/',()=>fs.readFileSync(at('web/guia.js'),'utf8')).replace('"@DATA@"',()=>JSON.stringify(data).replace(/</g,'\\u003c'));
fs.mkdirSync(at('out'),{recursive:true});fs.writeFileSync(at('out/demo.html'),out);
console.log(`out/demo.html ${(out.length/1e6).toFixed(1)} MB, ${Object.keys(data.examples).length} examples, fonts: ${Object.keys(data.fonts).join(' ')||'none'}`);
