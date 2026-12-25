import struct, json, shutil
from pathlib import Path

conv = Path(r"C:\WW3_Build\_Staging\Converted\Models")
imported = set(d.name for d in Path(r"C:\WW3_Build\Content\ImportedFromBrowser\Models").iterdir() if d.is_dir())
missing = sorted([p for p in conv.glob("*.glb") if p.stem not in imported])
print(f"Skipped GLBs ({len(missing)}):", [p.stem for p in missing])

for p in missing[:10]:
    data = p.read_bytes()
    if data[:4] == b"glTF":
        jlen = struct.unpack("<I", data[12:16])[0]
        j = json.loads(data[20:20+jlen].decode("utf-8"))
        print(f"  {p.stem}: exts={j.get('extensionsUsed')}, meshes={len(j.get('meshes',[]))}, skins={len(j.get('skins',[]))}")

print("\n=== SOLDIER SKELETAL MESHES ===")
sol = Path(r"C:\WW3_Build\Content\ImportedFromBrowser\Models\soldier")
for f in sol.rglob("*.uasset"):
    print(" ", f.relative_to(sol))

print("\n=== IMPORTED TEXTURES ===")
tex = Path(r"C:\WW3_Build\Content\ImportedFromBrowser\Textures")
for f in sorted(tex.rglob("*.uasset"))[:15]:
    print(" ", f.relative_to(tex))

print("\n=== BROWSER TERRAIN/ART TEXTURES ===")
art = Path(r"C:\WW3_Build\_BrowserSource\art")
if art.exists():
    for f in sorted(art.rglob("*.*"))[:25]:
        print(" ", f.relative_to(art), f.stat().st_size)

print("\n=== TOOLS ===")
for t in ["node", "npx", "blender", "curl", "ffmpeg"]:
    print(f"  {t}: {shutil.which(t)}")
