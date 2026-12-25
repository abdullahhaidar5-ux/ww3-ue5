import urllib.request, json, math, random
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

OUT_DIR = Path(r"C:\WW3_Build\_Staging\Downloads\PBRTextures")
OUT_DIR.mkdir(parents=True, exist_ok=True)
LOG_CSV = Path(r"C:\WW3_Build\_Staging\THIRD_PARTY_LOG.csv")

# Try downloading CC0 1K/2K PBR texture maps from Poly Haven API (no login, CC0, 15s timeout)
POLYHAVEN_ASSETS = {
    "desert_sand": "aerial_beach_01",
    "dry_earth": "brown_mud_dry",
    "asphalt_road": "asphalt_02",
    "concrete_wall": "concrete_wall_008",
}

downloaded = {}
headers = {"User-Agent": "WW3-UE58-AssetPipeline/1.0"}

def fetch_json(url):
    req = urllib.request.Request(url, headers=headers)
    with urllib.request.urlopen(req, timeout=12) as r:
        return json.loads(r.read().decode("utf-8"))

def fetch_file(url, dest: Path):
    if dest.exists() and dest.stat().st_size > 10000:
        return True
    req = urllib.request.Request(url, headers=headers)
    with urllib.request.urlopen(req, timeout=15) as r:
        dest.write_bytes(r.read())
    return True

for local_name, ph_id in POLYHAVEN_ASSETS.items():
    try:
        info = fetch_json(f"https://api.polyhaven.com/files/{ph_id}")
        got = {}
        for map_key, suffix in [("Diffuse", "D"), ("nor_dx", "N"), ("Rough", "R")]:
            node = info.get(map_key, {}).get("1k", {})
            url = (node.get("png") or node.get("jpg") or {}).get("url")
            if url:
                ext = ".png" if url.endswith(".png") else ".jpg"
                dest = OUT_DIR / f"T_{local_name}_{suffix}{ext}"
                fetch_file(url, dest)
                got[suffix] = str(dest)
        if "D" in got:
            downloaded[local_name] = got
            print(f"[PolyHaven CC0] Downloaded {local_name} ({ph_id}): {list(got.keys())}")
    except Exception as e:
        print(f"[PolyHaven] Fallback needed for {local_name} ({ph_id}): {e}")

# Fallback / supplemental procedural high-detail tileable PBR textures if any missed
def make_procedural_pbr(name, base_rgb, var_rgb, rough_val, is_road=False):
    S = 1024
    rng = random.Random(hash(name) & 0xFFFFFFFF)
    # Build multi-scale heightfield
    small = Image.new("L", (64, 64))
    sp = small.load()
    for y in range(64):
        for x in range(64):
            sp[x, y] = rng.randint(40, 220)
    h1 = small.resize((S, S), Image.Resampling.BICUBIC)

    med = Image.new("L", (256, 256))
    mp = med.load()
    for y in range(256):
        for x in range(256):
            mp[x, y] = rng.randint(60, 200)
    h2 = med.resize((S, S), Image.Resampling.BICUBIC)

    diff = Image.new("RGB", (S, S))
    norm = Image.new("RGB", (S, S))
    rough = Image.new("L", (S, S))
    dp, npix, rp = diff.load(), norm.load(), rough.load()
    h1p, h2p = h1.load(), h2.load()

    heights = [[0.0] * S for _ in range(S)]
    for y in range(S):
        for x in range(S):
            hv = (h1p[x, y] * 0.65 + h2p[x, y] * 0.35) / 255.0
            heights[y][x] = hv
            r = int(base_rgb[0] + (var_rgb[0] - base_rgb[0]) * hv)
            g = int(base_rgb[1] + (var_rgb[1] - base_rgb[1]) * hv)
            b = int(base_rgb[2] + (var_rgb[2] - base_rgb[2]) * hv)
            if is_road:
                # Dusty shoulders & worn dashed yellow tactical center line
                u = x / float(S)
                if u < 0.12 or u > 0.88:
                    blend = min(1.0, (0.12 - u) / 0.12 if u < 0.12 else (u - 0.88) / 0.12)
                    r = int(r * (1 - blend) + 158 * blend)
                    g = int(g * (1 - blend) + 134 * blend)
                    b = int(b * (1 - blend) + 96 * blend)
                elif 0.485 < u < 0.515 and (y % 128) < 68:
                    r, g, b = int(r * 0.35 + 195 * 0.65), int(g * 0.35 + 165 * 0.65), int(b * 0.35 + 78 * 0.65)
            dp[x, y] = (max(0, min(255, r)), max(0, min(255, g)), max(0, min(255, b)))
            rp[x, y] = max(120, min(248, int((rough_val + (hv - 0.5) * 0.18) * 255)))

    # Sobel normal map
    strength = 4.2
    for y in range(S):
        ym = (y - 1) % S
        yp = (y + 1) % S
        for x in range(S):
            xm = (x - 1) % S
            xp = (x + 1) % S
            dx = (heights[y][xp] - heights[y][xm]) * strength
            dy = (heights[yp][x] - heights[ym][x]) * strength
            nx, ny, nz = -dx, -dy, 1.0
            l = math.sqrt(nx*nx + ny*ny + nz*nz)
            npix[x, y] = (int((nx/l*0.5+0.5)*255), int((ny/l*0.5+0.5)*255), int((nz/l*0.5+0.5)*255))

    dpath = OUT_DIR / f"T_{name}_D.png"
    npath = OUT_DIR / f"T_{name}_N.png"
    rpath = OUT_DIR / f"T_{name}_R.png"
    diff.save(dpath); norm.save(npath); rough.save(rpath)
    downloaded[name] = {"D": str(dpath), "N": str(npath), "R": str(rpath)}
    print(f"[Procedural PBR] Generated 1024x1024 {name} (D/N/R)")

if "desert_sand" not in downloaded:
    make_procedural_pbr("desert_sand", (164, 138, 102), (118, 96, 68), 0.88)
if "dry_earth" not in downloaded:
    make_procedural_pbr("dry_earth", (112, 92, 68), (74, 62, 46), 0.90)
if "asphalt_road" not in downloaded:
    make_procedural_pbr("asphalt_road", (62, 60, 58), (92, 86, 78), 0.82, is_road=True)
if "concrete_wall" not in downloaded:
    make_procedural_pbr("concrete_wall", (152, 146, 136), (108, 102, 94), 0.86)
# Always generate tactical paved road with worn center stripe & dusty shoulders
make_procedural_pbr("ww3_highway", (58, 56, 54), (84, 78, 70), 0.84, is_road=True)
# Always generate CoH3 military grime/weathering normal + roughness overlay
make_procedural_pbr("military_grime", (118, 114, 104), (62, 58, 52), 0.78)

(OUT_DIR / "pbr_index.json").write_text(json.dumps(downloaded, indent=2), encoding="utf-8")
print("PBR texture set ready:", list(downloaded.keys()))
