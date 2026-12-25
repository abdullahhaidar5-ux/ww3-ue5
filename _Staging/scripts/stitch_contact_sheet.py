from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

SHOT_DIR = Path(r"C:\WW3_Build\_Staging\Logs\ViewportShots")
ICON_PREVIEW = Path(r"C:\WW3_Build\_Staging\ww3_icon_preview.png")
OUT_SHEET = Path(r"C:\WW3_Build\_Staging\Logs\coh3_contact_sheet.png")

tiles = sorted(SHOT_DIR.glob("*.png"))[:8]
if ICON_PREVIEW.exists():
    tiles.append(ICON_PREVIEW)

TW, TH = 340, 200
sheet = Image.new("RGB", (TW * 3, TH * 3), (14, 18, 22))
draw = ImageDraw.Draw(sheet)

for idx, p in enumerate(tiles[:9]):
    r, c = divmod(idx, 3)
    try:
        im = Image.open(p).convert("RGB")
        im = im.resize((TW - 4, TH - 22), Image.Resampling.LANCZOS)
        sheet.paste(im, (c * TW + 2, r * TH + 20))
        draw.rectangle((c * TW, r * TH, (c + 1) * TW, r * TH + 19), fill=(22, 28, 34))
        draw.text((c * TW + 6, r * TH + 4), p.stem[:34], fill=(235, 222, 175))
    except Exception as e:
        draw.text((c * TW + 10, r * TH + 80), f"ERR: {p.name}", fill=(255, 80, 80))

sheet.save(OUT_SHEET)
print(f"Saved 3x3 contact sheet ({sheet.size[0]}x{sheet.size[1]}): {OUT_SHEET}")
