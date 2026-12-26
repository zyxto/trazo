import fs from 'fs';
export const h=(style,...kids)=>({type:'div',props:{style,children:kids.length==1&&typeof kids[0]=='string'?kids[0]:kids}});
const svg={type:'svg',props:{width:26,height:26,viewBox:'0 0 24 24',children:{type:'path',props:{d:'M4 20C8 20 9 4 13 4S15 14 20 14',fill:'none',stroke:'#fff',strokeWidth:2.6,strokeLinecap:'round',strokeLinejoin:'round'}}}};
const card=(a,b)=>h({display:'flex',flexDirection:'column',flexGrow:1,flexBasis:0,backgroundColor:'#ffffff14',borderRadius:18,padding:22,gap:6,border:'1px solid #ffffff26',boxShadow:'0 10px 30px #00000055'},h({fontSize:17,color:'#9fb0ff',lineHeight:1.25},a),h({fontSize:26,fontWeight:600,color:'#fff',lineHeight:1.25},b));
export const og=(n='')=>h({display:'flex',position:'relative',overflow:'hidden',flexDirection:'column',justifyContent:'space-between',width:1200,height:630,padding:64,backgroundImage:'linear-gradient(135deg,#0b1020,#1a2350)',fontFamily:'Inter',color:'#fff'},
 h({display:'flex',position:'absolute',right:-140,top:-180,width:520,height:520,borderRadius:260,backgroundImage:'radial-gradient(circle closest-side,#ff5a1f55,#ff5a1f00)'}),
 h({display:'flex',alignItems:'center',gap:14},h({display:'flex',width:44,height:44,borderRadius:12,alignItems:'center',justifyContent:'center',backgroundImage:'linear-gradient(160deg,#ff8a4c,#ff3d1f)'},svg),h({fontSize:28,fontWeight:600,lineHeight:1.25},'trazo'),h({display:'flex',flexGrow:1}),h({fontSize:18,fontFamily:'JetBrains Mono',color:'#9fb0ff',lineHeight:1.25},'v0.1 · x86-64 + wasm')),
 h({display:'flex',flexDirection:'column',gap:18},h({fontSize:76,fontWeight:800,letterSpacing:-2.4,lineHeight:1.04,maxWidth:840},'Diseño 2D que compila en milisegundos'+n),h({fontSize:26,color:'#c3cdf5',lineHeight:1.4},'Un motor chico, escrito para agentes: recibe texto, mide su propio resultado y devuelve la imagen.')),
 h({display:'flex',gap:16},card('Binario','0 dependencias'),card('Navegador','mismo código'),card('Agentes','se corrige solo')));
const px=new Set(['width','height','borderRadius','padding','gap','fontSize','right','top','letterSpacing','maxWidth']);
const k=s=>s.replace(/[A-Z]/g,c=>'-'+c.toLowerCase());
export const html=t=>{if(typeof t=='string')return t;const{style,children,...a}=t.props;const at=Object.entries(a).map(([x,v])=>` ${x=='viewBox'?x:k(x)}="${v}"`).join('');const st=style?` style="${Object.entries(style).map(([x,v])=>k(x)+':'+(typeof v=='number'&&px.has(x)?v+'px':v)).join(';')}"`:'';return `<${t.type}${at}${st}>${[children].flat().map(c=>c?html(c):'').join('')}</${t.type}>`};
const F='/home/claude/trazo/fonts/';
export const fonts=[['Inter',400,'inter400'],['Inter',600,'inter600'],['Inter',800,'inter800'],['JetBrains Mono',400,'mono']].map(([name,weight,f])=>({name,weight,style:'normal',data:fs.readFileSync(F+f+'.ttf')}));
