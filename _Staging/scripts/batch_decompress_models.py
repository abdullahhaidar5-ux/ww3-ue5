import gzip, shutil, json
from pathlib import Path

SRC_DIR = Path(r"C:\WW3_Build\_BrowserSource\models")
OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Models")
OUT_DIR.mkdir(parents=True, exist_ok=True)

count = 0
manifest = []
for f in sorted(SRC_DIR.glob("*.glb.gz")):
    clean = f.name.split(".")[0]
    out_glb = OUT_DIR / f"{clean}.glb"
    with gzip.open(f, "rb") as gz, open(out_glb, "wb") as dst:
        shutil.copyfileobj(gz, dst)
    manifest.append({"key": clean, "glb": str(out_glb), "size": out_glb.stat().st_size})
    count += 1

(OUT_DIR / "models_index.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
print(f"Decompressed {count} GLB models to {OUT_DIR}")
