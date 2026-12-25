from pathlib import Path
from PIL import Image, ImageDraw, ImageFont, ImageFilter

OUT_PATHS = [
    Path(r"C:\WW3_Build\Build\Windows\Application.ico"),
    Path(r"C:\WW3_Build\_Staging\ww3.ico"),
    Path(r"C:\WW3_Build\ww3.ico"),
]

# Render crisp 512x512 master tactical military emblem, then downsample to all ICO resolutions
S = 512
img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
draw = ImageDraw.Draw(img)

# Outer tactical octagonal/shield badge
cx, cy = S // 2, S // 2
shield = [
    (64, 52), (448, 52), (472, 92), (472, 290),
    (420, 390), (256, 476), (92, 390), (40, 290), (40, 92)
]
# Dark gunmetal rim + gold brass bevel
draw.polygon(shield, fill=(18, 22, 26, 255), outline=(218, 172, 62, 255))
for inset, col in [(10, (218, 172, 62, 255)), (20, (28, 35, 40, 255)), (28, (20, 26, 30, 255))]:
    poly = [(int(cx + (x - cx) * (1 - inset / 256.0)), int(cy + (y - cy) * (1 - inset / 256.0))) for x, y in shield]
    draw.polygon(poly, fill=col)

# Tactical radar/reticle rings inside shield
draw.ellipse((116, 108, 396, 388), outline=(72, 130, 88, 160), width=5)
draw.ellipse((166, 158, 346, 338), outline=(72, 130, 88, 110), width=3)
# Crosshair ticks
draw.line((256, 86, 256, 146), fill=(218, 172, 62, 220), width=6)
draw.line((256, 350, 256, 420), fill=(218, 172, 62, 220), width=6)
draw.line((88, 248, 148, 248), fill=(218, 172, 62, 220), width=6)
draw.line((364, 248, 424, 248), fill=(218, 172, 62, 220), width=6)

# Crimson chevron stripes (command rank)
for offset_y in (330, 366):
    pts = [(164, offset_y), (256, offset_y + 34), (348, offset_y), (348, offset_y + 18), (256, offset_y + 52), (164, offset_y + 18)]
    draw.polygon(pts, fill=(196, 44, 34, 245))

# Bold "WW3" stencil emblem across center
try:
    font = ImageFont.truetype(r"C:\Windows\Fonts\impact.ttf", 148)
except Exception:
    font = ImageFont.load_default()

text = "WW3"
bbox = draw.textbbox((0, 0), text, font=font)
tw, th = bbox[2] - bbox[0], bbox[3] - bbox[1]
tx, ty = cx - tw // 2, 150

# Drop shadow + gold/ivory military stencil fill
draw.text((tx + 6, ty + 8), text, font=font, fill=(0, 0, 0, 235))
draw.text((tx - 2, ty - 2), text, font=font, fill=(235, 192, 82, 255))
draw.text((tx, ty), text, font=font, fill=(246, 242, 226, 255))

# Top star emblem
star_cx, star_cy, r_out, r_in = 256, 108, 26, 11
import math
star_pts = []
for i in range(10):
    ang = math.radians(-90 + i * 36)
    r = r_out if i % 2 == 0 else r_in
    star_pts.append((star_cx + r * math.cos(ang), star_cy + r * math.sin(ang)))
draw.polygon(star_pts, fill=(232, 186, 68, 255))

sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
for out in OUT_PATHS:
    out.parent.mkdir(parents=True, exist_ok=True)
    img.save(out, format="ICO", sizes=sizes)
    print(f"Saved multi-res icon: {out} ({out.stat().st_size} bytes)")

# Also save PNG preview for contact sheet / verification
preview = Path(r"C:\WW3_Build\_Staging\ww3_icon_preview.png")
img.resize((256, 256), Image.Resampling.LANCZOS).save(preview)
