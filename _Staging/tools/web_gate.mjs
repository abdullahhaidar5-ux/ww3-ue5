// Static server on 127.0.0.1 + headless Edge/Chrome check via raw CDP (no npm deps).
// usage: node web_gate.mjs <rootDir> [port] [screenshotPath]
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { spawn } from 'node:child_process';
import os from 'node:os';

const root = path.resolve(process.argv[2] || '.');
const port = Number(process.argv[3] || 8765);
const shot = process.argv[4] || path.join(root, '..', 'gate1b_screenshot.png');
const MIME = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.mjs': 'text/javascript', '.wasm': 'application/wasm',
  '.pck': 'application/octet-stream', '.png': 'image/png', '.jpg': 'image/jpeg', '.webp': 'image/webp', '.mp3': 'audio/mpeg',
  '.ogg': 'audio/ogg', '.wav': 'audio/wav', '.mp4': 'video/mp4', '.json': 'application/json', '.webmanifest': 'application/manifest+json',
  '.css': 'text/css', '.glb': 'model/gltf-binary', '.gltf': 'model/gltf+json', '.svg': 'image/svg+xml', '.ico': 'image/x-icon' };
const served = [];
const server = http.createServer((req, res) => {
  let u = decodeURIComponent(new URL(req.url, 'http://x').pathname);
  if (u.endsWith('/')) u += 'index.html';
  const p = path.join(root, u);
  if (!p.startsWith(root) || !fs.existsSync(p) || fs.statSync(p).isDirectory()) { served.push([404, u]); res.writeHead(404); return res.end('404'); }
  served.push([200, u]);
  res.writeHead(200, { 'Content-Type': MIME[path.extname(p).toLowerCase()] || 'application/octet-stream', 'Content-Length': fs.statSync(p).size,
    'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp' });
  fs.createReadStream(p).pipe(res);
});
await new Promise(r => server.listen(port, '127.0.0.1', r));
console.log(`serving ${root} on http://127.0.0.1:${port}/`);

const browsers = ['C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe', 'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe'];
const exe = browsers.find(b => fs.existsSync(b));
const dbgPort = 9400 + Math.floor(Math.random() * 400);
const udd = fs.mkdtempSync(path.join(os.tmpdir(), 'ww3gate-'));
const br = spawn(exe, ['--headless=new', `--remote-debugging-port=${dbgPort}`, `--user-data-dir=${udd}`, '--no-first-run', '--no-default-browser-check',
  '--enable-unsafe-swiftshader', '--use-angle=swiftshader', '--ignore-gpu-blocklist', '--autoplay-policy=no-user-gesture-required', '--window-size=1600,900', 'about:blank'], { stdio: 'ignore' });
const sleep = ms => new Promise(r => setTimeout(r, ms));
let ver;
for (let i = 0; i < 60 && !ver; i++) { try { ver = await (await fetch(`http://127.0.0.1:${dbgPort}/json/version`)).json(); } catch { await sleep(250); } }
if (!ver) { console.error('browser did not start'); process.exit(3); }
const ws = new WebSocket(ver.webSocketDebuggerUrl);
await new Promise(r => ws.addEventListener('open', r, { once: true }));
let nextId = 1; const pending = new Map(); const handlers = [];
ws.addEventListener('message', ev => { const m = JSON.parse(ev.data); if (m.id && pending.has(m.id)) { pending.get(m.id)(m); pending.delete(m.id); } else handlers.forEach(h => h(m)); });
const send = (method, params = {}, sessionId) => new Promise(r => { const id = nextId++; pending.set(id, r); ws.send(JSON.stringify({ id, method, params, sessionId })); });
const { result: { targetId } } = await send('Target.createTarget', { url: 'about:blank' });
const { result: { sessionId } } = await send('Target.attachToTarget', { targetId, flatten: true });
const S = (m, p) => send(m, p, sessionId);
const errors = [], consoleErrors = [], bad = [], reqUrl = new Map(), ok = [];
handlers.push(m => {
  if (m.sessionId !== sessionId) return;
  const p = m.params;
  if (m.method === 'Runtime.exceptionThrown') errors.push(p.exceptionDetails.exception?.description || p.exceptionDetails.text);
  if (m.method === 'Runtime.consoleAPICalled' && p.type === 'error') consoleErrors.push(p.args.map(a => a.value ?? a.description).join(' '));
  if (m.method === 'Network.requestWillBeSent') reqUrl.set(p.requestId, p.request.url);
  if (m.method === 'Network.responseReceived') { if (p.response.status >= 400) bad.push(`${p.response.status} ${p.response.url}`); else ok.push(p.response.url); }
  if (m.method === 'Network.loadingFailed' && !p.canceled) bad.push(`FAILED(${p.errorText}) ${reqUrl.get(p.requestId)}`);
});
await S('Runtime.enable'); await S('Network.enable'); await S('Page.enable');
await S('Network.setCacheDisabled', { cacheDisabled: true });
await S('Page.navigate', { url: `http://127.0.0.1:${port}/index.html` });
const evalJS = async expr => (await S('Runtime.evaluate', { expression: expr, returnByValue: true })).result?.result?.value;
let state;
const t0 = Date.now();
while (Date.now() - t0 < 120000) {
  await sleep(2000);
  state = await evalJS(`(()=>{const c=document.getElementById('canvas');const st=document.getElementById('status');
    return {canvas:!!c,w:c?c.width:0,h:c?c.height:0,bootHidden:!!st&&(st.classList.contains('fade')||st.style.display==='none'),
      notice:(document.getElementById('status-notice')||{}).textContent,pct:(document.getElementById('status-pct')||{}).textContent,
      ww3:!!window.WW3, audio:!!window.WW3Audio}})()`);
  if (state && state.bootHidden && state.w > 0) break;
  if (state && /ERROR/.test(state.notice || '')) break;
}
await sleep(6000); // let the Godot main menu render a few frames
const ctxInfo = await evalJS(`(()=>{const c=document.getElementById('canvas');let gl=null;try{gl=c.getContext('webgl2')||c.getContext('webgl')}catch(e){};return {glContextExists:!!gl}})()`);
const shotRes = await S('Page.captureScreenshot', { format: 'png' });
if (shotRes.result?.data) fs.writeFileSync(shot, Buffer.from(shotRes.result.data, 'base64'));
const report = { url: `http://127.0.0.1:${port}/index.html`, browser: exe, state, ctxInfo, okResponses: ok.length,
  serverHits: served.length, server404: served.filter(s => s[0] === 404).map(s => s[1]), badResponses: bad,
  uncaughtErrors: errors, consoleErrors, screenshot: shot,
  pass: !!state && state.canvas && state.w > 0 && state.bootHidden && bad.length === 0 && errors.length === 0 };
console.log(JSON.stringify(report, null, 1));
try { await send('Browser.close'); } catch {}
br.kill(); server.close();
setTimeout(() => process.exit(report.pass ? 0 : 1), 500);
