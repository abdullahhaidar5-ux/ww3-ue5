// Converts _BrowserSource media into _Staging/Converted (read-only against _BrowserSource):
//   .webp -> lossless .png ; .mp3/.ogg -> 44.1 kHz s16 stereo .wav (skipped when the stem already exists in Content/Audio)
// Emits _Staging/asset_manifest.json.
import fs from 'node:fs';
import path from 'node:path';
import { spawnSync } from 'node:child_process';

const SRC = 'C:/WW3_Build/_BrowserSource';
const OUT = 'C:/WW3_Build/_Staging/Converted';
const AUDIO = 'C:/WW3_Build/Content/Audio';
const FFMPEG = process.env.FFMPEG || 'ffmpeg';
const SKIP_DIRS = new Set(['.git', 'node_modules', '__pycache__']);

const existingAudio = new Set();
(function walk(d) { for (const e of fs.readdirSync(d, { withFileTypes: true })) { const p = path.join(d, e.name); if (e.isDirectory()) walk(p); else existingAudio.add(path.parse(e.name).name.toLowerCase()); } })(AUDIO);

const files = [];
(function walk(d) { for (const e of fs.readdirSync(d, { withFileTypes: true })) { const p = path.join(d, e.name); if (e.isDirectory()) { if (!SKIP_DIRS.has(e.name)) walk(p); } else files.push(p); } })(SRC);

const ueSafe = s => s.replace(/[^A-Za-z0-9_\/]/g, '_');
const manifest = { generated_at: new Date().toISOString(), ffmpeg: FFMPEG, textures: [], audio: [], skipped_audio_existing: [], failures: [] };
for (const f of files) {
  const ext = path.extname(f).toLowerCase();
  const rel = path.relative(SRC, f).replace(/\\/g, '/');
  const relNoExt = rel.slice(0, -ext.length);
  if (ext === '.webp') {
    const dst = path.join(OUT, 'Textures', relNoExt + '.png');
    fs.mkdirSync(path.dirname(dst), { recursive: true });
    const r = spawnSync(FFMPEG, ['-y', '-v', 'error', '-i', f, '-frames:v', '1', '-compression_level', '9', '-pix_fmt', 'rgba', dst], { encoding: 'utf8' });
    if (r.status !== 0 || !fs.existsSync(dst)) { manifest.failures.push({ src: rel, err: (r.stderr || '').trim() }); continue; }
    manifest.textures.push({ src: rel, file: dst.replace(/\\/g, '/'), ue_path: `/Game/ImportedFromBrowser/Textures/${ueSafe(relNoExt)}`, bytes: fs.statSync(dst).size });
  } else if (ext === '.mp3' || ext === '.ogg') {
    const stem = path.parse(f).name;
    if (existingAudio.has(stem.toLowerCase())) { manifest.skipped_audio_existing.push(rel); continue; }
    const dst = path.join(OUT, 'Audio', relNoExt + '.wav');
    fs.mkdirSync(path.dirname(dst), { recursive: true });
    const r = spawnSync(FFMPEG, ['-y', '-v', 'error', '-i', f, '-ar', '44100', '-ac', '2', '-sample_fmt', 's16', '-c:a', 'pcm_s16le', dst], { encoding: 'utf8' });
    if (r.status !== 0 || !fs.existsSync(dst)) { manifest.failures.push({ src: rel, err: (r.stderr || '').trim() }); continue; }
    manifest.audio.push({ src: rel, file: dst.replace(/\\/g, '/'), ue_path: `/Game/ImportedFromBrowser/Audio/${ueSafe(relNoExt)}`, bytes: fs.statSync(dst).size });
  }
}
manifest.counts = { textures: manifest.textures.length, audio: manifest.audio.length, skipped_audio_existing: manifest.skipped_audio_existing.length, failures: manifest.failures.length };
fs.writeFileSync('C:/WW3_Build/_Staging/asset_manifest.json', JSON.stringify(manifest, null, 1));
console.log(JSON.stringify(manifest.counts), manifest.failures.slice(0, 5));
