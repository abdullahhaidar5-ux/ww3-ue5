import fs from 'node:fs'; import vm from 'node:vm';
const src = fs.readFileSync('C:/WW3_Build/_BrowserSource/ww3sim.js', 'utf8');
const sb = { console, performance, setTimeout, clearTimeout }; sb.globalThis = sb;
vm.createContext(sb); vm.runInContext(src, sb);
const W = sb.WW3; const ev = e => { try { return W.ev(`(()=>{try{return JSON.stringify(${e})}catch(x){return 'ERR '+x.message}})()`); } catch (x) { return 'ERR ' + x.message; } };
for (const k of ['DIFF','PERS','SW_NAME','TOD_DAY','TOD_HA','TOD_TA','typeof SUPER','Object.keys(FACTIONS.IR.sup)','FACTIONS.IR.sup','FACTIONS.EU.name','FACTIONS.EU.doctrine','FACTIONS.IR.mods','FACTIONS.IR.moraleStyle','FACTIONS.IR.doctrineName','FACTIONS.IR.docShort','FACTIONS.IR.special','BATTLE','STRUCT.hq']) console.log(k, '=>', String(ev(k)).slice(0,900));
try { const r = JSON.parse(W.rules('EU')); console.log('EU rules ok', r.name, Object.keys(r.units).length); } catch (e) { console.log('EU rules ERR', e.message); }
const r = JSON.parse(W.rules('IR')); const doms = {}; for (const [k,u] of Object.entries(r.units)) doms[u.dom+'/'+u.cls] = (doms[u.dom+'/'+u.cls]||[]).concat(k); console.log(JSON.stringify(doms));
console.log(JSON.stringify(Object.fromEntries(Object.entries(r.blds).map(([k,b])=>[k,[b.name,b.cost,b.time,b.req]]))));
const s=src; for (const k of ['suppress','SUPP','pinned','PIN_']) { let i=s.indexOf(k); let n=0; while(i>=0&&n<3){ console.log('--',k,s.slice(Math.max(0,i-150),i+250).replace(/\n/g,' ')); i=s.indexOf(k,i+1); n++; } }
