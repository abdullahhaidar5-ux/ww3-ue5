import fs from 'node:fs'; import vm from 'node:vm';
const src = fs.readFileSync('C:/WW3_Build/_BrowserSource/ww3sim.js', 'utf8');
const sb = { console, performance, setTimeout, clearTimeout }; sb.globalThis = sb;
vm.createContext(sb); vm.runInContext(src, sb);
const W = sb.WW3; const t = JSON.parse(W.tables());
for (const k of Object.keys(t)) { const v=t[k]; console.log(k, Array.isArray(v)?'array['+v.length+']':typeof v, JSON.stringify(Array.isArray(v)?v[0]:(typeof v==='object'?Object.keys(v).slice(0,30):v)).slice(0,900)); }
const r = W.rules('IR'); console.log('RULES IR', String(r).slice(0,3000));
