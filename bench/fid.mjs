import fs from 'fs';import {fonts,og,html} from './og.mjs';import {chromium} from 'playwright-core';import {encode} from 'gpt-tokenizer/encoding/o200k_base';import {fromHtml} from '@takumi-rs/helpers/html';
const D='/home/claude/trazo/';
for(const s of ['og','panel'])console.log('tokens',s,'trazo',encode(fs.readFileSync(D+`ejemplos/${s}.tz`,'utf8')).length,'html',encode(fs.readFileSync(D+`bench/${s}.html`,'utf8')).length);console.log('tokens spec',encode(fs.readFileSync(D+'src/spec.txt','utf8')).length);
fonts[3].data=fs.readFileSync('node_modules/@fontsource/jetbrains-mono/files/jetbrains-mono-latin-500-normal.woff');const css=fonts.map(f=>`@font-face{font-family:'${f.name}';font-weight:${f.weight};src:url(data:font/ttf;base64,${f.data.toString('base64')})}`).join('');
const br=await chromium.launch({executablePath:process.env.CH});
for(const [s,w,h] of [['og',1200,630],['panel',1280,800]]){const pg=await br.newPage({viewport:{width:w,height:h}});await pg.setContent(`<!DOCTYPE html><style>${css}</style>`+fs.readFileSync(D+`bench/${s}.html`,'utf8'));await pg.evaluate(()=>document.fonts.ready);fs.writeFileSync(D+`out/chrome_${s}.png`,await pg.screenshot());await pg.close();}
await br.close();
