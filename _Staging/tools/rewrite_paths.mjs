// Rewrites root-relative asset/module URLs ("/assets/x", "/js/x", ...) to "./" relative URLs so the
// build works under a sub-path (github.io/ww3/) and at a domain root (workers.dev).
import fs from 'node:fs';
import path from 'node:path';

const root = process.argv[2];
if (!root) { console.error('usage: rewrite_paths.mjs <dir>'); process.exit(2); }
const exts = new Set(['.html', '.htm', '.css', '.js', '.mjs', '.webmanifest', '.json']);
const skipDirs = new Set(['.git', 'node_modules']);
// Only touch URL-ish contexts: src=/href=/content= attributes, url(...), and quoted strings that begin with a
// known asset directory or a file sitting in the web root. Emscripten FS paths like '/userfs' are untouched.
const dirs = '(?:assets|js|css|img|images|fonts|audio|mus|vo|sfx|models|art|trailer|media|data)';
const rootFiles = '(?:index\\.(?:js|wasm|pck|png|icon\\.png|apple-touch-icon\\.png|audio\\.worklet\\.js|audio\\.position\\.worklet\\.js)|ww3sim\\.js|ww3bridge\\.js|ww3audio\\.js|manifest\\.webmanifest|menu-world\\.webp|sw\\.js|og-image\\.jpg|og-invite\\.jpg|trailer_poster\\.jpg|ww3_trailer\\.mp4|apple-touch-icon\\.png|icon-[0-9a-z-]+\\.png)';
const patterns = [
  new RegExp(`((?:src|href|content|poster|data)\\s*=\\s*["'])/(?!/)(?=${dirs}/|${rootFiles})`, 'g'),
  new RegExp(`(url\\(\\s*["']?)/(?!/)(?=${dirs}/|${rootFiles})`, 'g'),
  new RegExp(`(["'\`])/(?!/)(?=${dirs}/|${rootFiles}(?:[?"'\`]))`, 'g'),
];
let filesChanged = 0, total = 0;
const log = [];
function walk(d) {
  for (const e of fs.readdirSync(d, { withFileTypes: true })) {
    const p = path.join(d, e.name);
    if (e.isDirectory()) { if (!skipDirs.has(e.name)) walk(p); continue; }
    if (!exts.has(path.extname(e.name).toLowerCase())) continue;
    const src = fs.readFileSync(p, 'utf8');
    let out = src, n = 0;
    for (const re of patterns) out = out.replace(re, (m, pre) => { n++; return pre + './'; });
    if (n) { fs.writeFileSync(p, out); filesChanged++; total += n; log.push(`${path.relative(root, p)}: ${n}`); }
  }
}
walk(root);
console.log(JSON.stringify({ filesChanged, rewrites: total, detail: log }, null, 1));
