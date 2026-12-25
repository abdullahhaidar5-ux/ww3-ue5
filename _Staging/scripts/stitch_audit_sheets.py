"""
Stitches Pass 2 isolated 3/4 unit renders into labeled 4x4 grid contact sheets (_AuditSheets\batch_XX.png).
"""
import json
import math
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(r"C:\WW3_Build")
SHEETS_DIR = ROOT / "_AuditSheets"
INDEX_PATH = SHEETS_DIR / "pass2_capture_index.json"

COLS = 4
ROWS = 4
TILE_W = 384
TILE_H = 384
HEADER_H = 54
PER_SHEET = COLS * ROWS

def main():
    data = json.loads(INDEX_PATH.read_text(encoding="utf-8"))
    entries = data.get("entries", [])
    if not entries:
        print("ERROR: No captured entries found in pass2_capture_index.json")
        return

    try:
        font_title = ImageFont.truetype("arialbd.ttf", 17)
        font_sub = ImageFont.truetype("arial.ttf", 13)
    except Exception:
        font_title = ImageFont.load_default()
        font_sub = ImageFont.load_default()

    # Clean old batch sheets
    for old in SHEETS_DIR.glob("batch_*.png"):
        old.unlink()

    num_sheets = math.ceil(len(entries) / PER_SHEET)
    created = []
    for s_idx in range(num_sheets):
        chunk = entries[s_idx * PER_SHEET : (s_idx + 1) * PER_SHEET]
        sheet_w = COLS * TILE_W
        sheet_h = ROWS * (TILE_H + HEADER_H)
        sheet = Image.new("RGB", (sheet_w, sheet_h), (22, 26, 30))
        draw = ImageDraw.Draw(sheet)

        for idx, item in enumerate(chunk):
            r = idx // COLS
            c = idx % COLS
            x0 = c * TILE_W
            y0 = r * (TILE_H + HEADER_H)

            # Header bar
            draw.rectangle([x0, y0, x0 + TILE_W - 1, y0 + HEADER_H - 1], fill=(32, 38, 46), outline=(72, 82, 92))
            aid = item["id"]
            arch = item.get("archetype", "")
            tris = item.get("triangles", 0)
            nanite = "NANITE" if item.get("nanite") else "NO-NAN"
            tc = item.get("target_cm", {})
            dim_str = f"{tc.get('length', 0)}x{tc.get('width', 0)}x{tc.get('height', 0)}cm"

            draw.text((x0 + 8, y0 + 6), f"{aid}  [{arch}]", fill=(235, 200, 90), font=font_title)
            draw.text((x0 + 8, y0 + 29), f"Tris:{tris} | {dim_str} | {nanite}", fill=(205, 215, 220), font=font_sub)

            png_path = Path(item["png"])
            if png_path.exists():
                im = Image.open(png_path).convert("RGB").resize((TILE_W - 2, TILE_H - 2), Image.Resampling.LANCZOS)
                sheet.paste(im, (x0 + 1, y0 + HEADER_H + 1))
            draw.rectangle([x0, y0 + HEADER_H, x0 + TILE_W - 1, y0 + HEADER_H + TILE_H - 1], outline=(72, 82, 92))

        out_path = SHEETS_DIR / f"batch_{s_idx + 1:02d}.png"
        sheet.save(out_path, format="PNG")
        created.append(str(out_path))
        print(f"Created contact sheet: {out_path} ({len(chunk)} units)")

    print(f"Total contact sheets generated: {len(created)} covering {len(entries)} assets.")

if __name__ == "__main__":
    main()
