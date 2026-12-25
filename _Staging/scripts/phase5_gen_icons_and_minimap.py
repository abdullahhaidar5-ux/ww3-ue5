r"""
Phase 5A: Generates crisp 256x256 tactical military Command Card icons (all 28 unit/building/stance/power icons)
AND a 1024x1024 shaded orthographic top-down terrain render of STRAITS OF THUNDER (T_Minimap_StraitsOfThunder.png)
using the exact heightfield + roads + bridges + sea strait + high-ground hillshade matching WorldExtentUU=36000!
"""
import math
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(r"C:\WW3_Build")
sys.path.insert(0, str(ROOT / "_Staging" / "scripts"))
from phase3_build_terrain_mesh import sample_terrain, strait_center_x

ICON_DIR = ROOT / "_Staging" / "UI_Processed" / "CommandIcons"
ICON_DIR.mkdir(parents=True, exist_ok=True)
MINIMAP_OUT = ROOT / "_Staging" / "UI_Processed" / "T_Minimap_StraitsOfThunder.png"


def make_icon_base(accent_rgb):
    """Creates a crisp 256x256 CoH3-style metallic brushed plate with subtle radial vignette."""
    img = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    # Subtle inner radial glow
    for r in range(118, 10, -4):
        t = 1.0 - (r / 118.0)
        a = int(28 * t + 6)
        d.ellipse([128 - r, 128 - r, 128 + r, 128 + r], fill=(accent_rgb[0], accent_rgb[1], accent_rgb[2], a))
    return img


def finish_icon(img: Image.Image, path: Path):
    # Subtle drop shadow behind crisp foreground silhouette
    alpha = img.split()[3]
    shadow = Image.new("RGBA", img.size, (0, 0, 0, 0))
    sh_a = alpha.filter(ImageFilter.GaussianBlur(4.0))
    shadow.paste((0, 0, 0, 145), (4, 6), sh_a)
    out = Image.alpha_composite(shadow, img)
    out.save(path, format="PNG")


def draw_star(d, cx, cy, r_out, r_in, fill, outline=None):
    pts = []
    for i in range(10):
        ang = -math.pi / 2 + i * math.pi / 5
        r = r_out if i % 2 == 0 else r_in
        pts.append((cx + math.cos(ang) * r, cy + math.sin(ang) * r))
    d.polygon(pts, fill=fill, outline=outline)


def generate_command_icons():
    FG = (238, 240, 232, 255)
    HI = (248, 214, 102, 255)
    DK = (34, 42, 48, 255)
    MD = (176, 186, 182, 255)
    RD = (242, 92, 68, 255)
    CY = (92, 206, 246, 255)
    GN = (98, 232, 134, 255)

    def make(name, accent, draw_fn):
        img = make_icon_base(accent)
        d = ImageDraw.Draw(img)
        draw_fn(d)
        finish_icon(img, ICON_DIR / f"T_Cmd_{name}.png")

    # 1. Barracks (quonset military bunker + tent roof + rifle emblem)
    def ic_barracks(d):
        d.polygon([(36, 168), (52, 96), (128, 66), (204, 96), (220, 168)], fill=FG, outline=DK)
        d.rectangle([30, 168, 226, 198], fill=MD, outline=DK)
        d.rectangle([106, 132, 150, 198], fill=DK)
        d.rectangle([62, 126, 90, 148], fill=DK)
        d.rectangle([166, 126, 194, 148], fill=DK)
        draw_star(d, 128, 102, 18, 7, HI)
    make("barracks", (84, 168, 96), ic_barracks)

    # 2. War Factory (sawtooth heavy factory roof + tank door + smokestacks)
    def ic_factory(d):
        d.rectangle([162, 46, 182, 110], fill=MD, outline=DK)
        d.rectangle([190, 58, 208, 110], fill=MD, outline=DK)
        d.polygon([(34, 114), (84, 78), (84, 114), (134, 78), (134, 114), (222, 114), (222, 198), (34, 198)], fill=FG, outline=DK)
        d.rectangle([64, 138, 152, 198], fill=DK)
        # Mini tank silhouette inside bay
        d.rectangle([76, 166, 140, 186], fill=HI)
        d.rectangle([94, 152, 124, 166], fill=HI)
        d.rectangle([120, 156, 148, 162], fill=HI)
    make("factory", (196, 162, 74), ic_factory)

    # 3. Diesel Generator / Power Plant (lightning bolt + industrial turbine)
    def ic_gen(d):
        d.rectangle([42, 112, 214, 196], fill=MD, outline=DK)
        d.rectangle([58, 94, 198, 112], fill=FG, outline=DK)
        for x in (62, 86, 164, 188):
            d.rectangle([x, 126, x + 12, 182], fill=DK)
        # Crisp high-voltage bolt center
        d.polygon([(136, 48), (98, 132), (126, 132), (114, 204), (160, 118), (132, 118)], fill=HI, outline=DK)
    make("gen", (76, 198, 240), ic_gen)

    # 4. Airfield (runway strip + radar tower + fighter jet silhouette)
    def ic_airfield(d):
        d.polygon([(26, 188), (66, 132), (190, 132), (230, 188)], fill=MD, outline=DK)
        for y in (142, 158, 174):
            d.rectangle([124, y, 132, y + 8], fill=HI)
        # Swept delta jet overhead
        d.polygon([(128, 42), (144, 84), (206, 114), (206, 124), (142, 108), (138, 136), (156, 148), (128, 142), (100, 148), (118, 136), (114, 108), (50, 124), (50, 114), (112, 84)], fill=FG, outline=DK)
    make("airfield", (92, 174, 232), ic_airfield)

    # 5. Defense Gun / Turret (armored bunker cupola + twin autocannon)
    def ic_turret(d):
        d.polygon([(40, 198), (58, 152), (198, 152), (216, 198)], fill=MD, outline=DK)
        d.pieslice([68, 92, 188, 190], 180, 360, fill=FG, outline=DK)
        d.polygon([(148, 114), (226, 78), (232, 92), (154, 128)], fill=HI, outline=DK)
        d.polygon([(146, 100), (218, 66), (223, 76), (150, 110)], fill=FG, outline=DK)
    make("turret", (224, 148, 68), ic_turret)

    # 6. Bavar-373 / SAM Battery (angled quad missile launcher tubes + radar dish)
    def ic_sam(d):
        d.rectangle([40, 174, 216, 202], fill=MD, outline=DK)
        d.rectangle([74, 148, 166, 176], fill=FG, outline=DK)
        # Angled SAM launch canisters
        for off in (-18, 0, 18):
            d.polygon([(92 + off, 146), (168 + off, 60), (186 + off, 74), (110 + off, 160)], fill=FG, outline=DK)
            d.polygon([(168 + off, 60), (190 + off, 52), (186 + off, 74)], fill=RD)
        # Radar arc
        d.arc([38, 60, 102, 124], 200, 340, fill=CY, width=6)
        d.arc([50, 72, 90, 112], 200, 340, fill=CY, width=5)
    make("sam", (232, 110, 62), ic_sam)

    # 7. Saffron Bazaar / Econ (market domes + gold supply emblem)
    def ic_econ(d):
        d.pieslice([64, 58, 192, 160], 180, 360, fill=FG, outline=DK)
        d.rectangle([42, 112, 214, 196], fill=MD, outline=DK)
        for ax in (68, 112, 156):
            d.pieslice([ax, 136, ax + 32, 188], 180, 360, fill=DK)
            d.rectangle([ax, 162, ax + 32, 196], fill=DK)
        d.ellipse([100, 74, 156, 130], fill=HI, outline=DK)
        d.rectangle([123, 84, 133, 120], fill=DK)
    make("econ", (238, 194, 58), ic_econ)

    # 8. Strike Center / Uplink / Superweapon Building (missile silo + radar spire)
    def ic_uplink(d):
        d.polygon([(46, 200), (66, 140), (190, 140), (210, 200)], fill=MD, outline=DK)
        # Vertical ICBM missile rising
        d.polygon([(128, 36), (148, 76), (148, 168), (108, 168), (108, 76)], fill=FG, outline=DK)
        d.polygon([(128, 36), (148, 76), (108, 76)], fill=RD, outline=DK)
        d.polygon([(108, 140), (86, 174), (108, 168)], fill=RD)
        d.polygon([(148, 140), (170, 174), (148, 168)], fill=RD)
    make("uplink", (242, 68, 52), ic_uplink)

    # 9. Command HQ (fortified command center + antenna + star)
    def ic_hq(d):
        d.rectangle([38, 118, 218, 198], fill=FG, outline=DK)
        d.rectangle([68, 86, 188, 122], fill=MD, outline=DK)
        d.line([(168, 86), (168, 42)], fill=HI, width=6)
        d.ellipse([160, 36, 176, 52], fill=HI)
        draw_star(d, 128, 158, 28, 11, HI, DK)
    make("hq", (222, 184, 72), ic_hq)

    # 10. Shipyard / Coastal / Depot / Radar
    def ic_shipyard(d):
        d.polygon([(34, 156), (222, 156), (196, 192), (56, 192)], fill=FG, outline=DK)
        d.rectangle([82, 114, 168, 156], fill=MD, outline=DK)
        d.rectangle([108, 82, 134, 116], fill=FG, outline=DK)
        d.line([(26, 202), (230, 202)], fill=CY, width=8)
    make("shipyard", (64, 174, 212), ic_shipyard)

    def ic_depot(d):
        for (x, y) in [(48, 126), (128, 126), (88, 66)]:
            d.rectangle([x, y, x + 76, y + 62], fill=FG, outline=DK)
            d.line([(x, y), (x + 76, y + 62)], fill=MD, width=4)
            d.line([(x + 76, y), (x, y + 62)], fill=MD, width=4)
    make("depot", (192, 168, 86), ic_depot)

    # 11. Unit Icons: Infantry, Tank, AT, Artillery, AA, Heli, Jet, Dozer, Truck, Hero
    def ic_inf(d):
        # 3-soldier tactical squad silhouettes
        for cx, cy, sc in [(128, 84, 1.0), (74, 102, 0.85), (182, 102, 0.85)]:
            r = int(20 * sc)
            d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=FG, outline=DK)
            d.polygon([(cx - int(24*sc), cy + int(22*sc)), (cx + int(24*sc), cy + int(22*sc)),
                       (cx + int(30*sc), cy + int(98*sc)), (cx - int(30*sc), cy + int(98*sc))], fill=FG, outline=DK)
            d.line([(cx - int(18*sc), cy + int(42*sc)), (cx + int(42*sc), cy + int(26*sc))], fill=HI, width=int(7*sc))
    make("inf", (82, 210, 114), ic_inf)

    def ic_tank(d):
        # Classic side-profile MBT silhouette
        d.rounded_rectangle([34, 146, 206, 188], radius=18, fill=MD, outline=DK)
        for wx in range(52, 192, 26):
            d.ellipse([wx - 9, 158, wx + 9, 176], fill=DK)
        d.polygon([(46, 146), (68, 116), (192, 116), (206, 146)], fill=FG, outline=DK)
        d.polygon([(78, 116), (94, 84), (156, 84), (168, 116)], fill=FG, outline=DK)
        d.rectangle([156, 94, 232, 106], fill=HI, outline=DK)
    make("tank", (214, 178, 72), ic_tank)

    def ic_at(d):
        d.line([(46, 134), (196, 96)], fill=FG, width=22)
        d.polygon([(190, 82), (228, 88), (198, 112)], fill=RD)
        d.polygon([(36, 122), (56, 122), (48, 152), (28, 148)], fill=HI)
        d.ellipse([104, 142, 152, 190], outline=HI, width=6)
        d.line([(128, 130), (128, 202)], fill=HI, width=4)
        d.line([(92, 166), (164, 166)], fill=HI, width=4)
    make("at", (236, 122, 58), ic_at)

    def ic_arty(d):
        d.rounded_rectangle([38, 152, 198, 188], radius=14, fill=MD, outline=DK)
        d.rectangle([62, 118, 152, 154], fill=FG, outline=DK)
        d.polygon([(112, 122), (218, 52), (228, 66), (124, 138)], fill=HI, outline=DK)
    make("arty", (240, 140, 56), ic_arty)

    def ic_heli(d):
        d.line([(36, 76), (220, 76)], fill=HI, width=8)
        d.rectangle([122, 76, 134, 108], fill=MD)
        d.polygon([(70, 112), (164, 104), (206, 134), (186, 156), (92, 156), (34, 128)], fill=FG, outline=DK)
        d.polygon([(34, 128), (24, 96), (44, 118)], fill=MD)
        d.line([(86, 176), (186, 176)], fill=MD, width=8)
    make("heli", (84, 192, 232), ic_heli)

    def ic_jet(d):
        d.polygon([(128, 34), (146, 92), (222, 136), (222, 152), (146, 130), (142, 176), (174, 200), (128, 188),
                   (82, 200), (114, 176), (110, 130), (34, 152), (34, 136), (110, 92)], fill=FG, outline=DK)
    make("jet", (102, 188, 246), ic_jet)

    def ic_dozer(d):
        d.rounded_rectangle([42, 148, 176, 188], radius=14, fill=MD, outline=DK)
        d.rectangle([62, 92, 142, 150], fill=HI, outline=DK)
        d.rectangle([80, 104, 126, 132], fill=DK)
        d.polygon([(176, 112), (216, 104), (224, 188), (184, 188)], fill=FG, outline=DK)
    make("dozer", (234, 188, 52), ic_dozer)

    def ic_harv(d):
        d.rectangle([38, 92, 148, 162], fill=FG, outline=DK)
        d.polygon([(152, 104), (194, 104), (216, 134), (216, 162), (152, 162)], fill=HI, outline=DK)
        for wx in (68, 122, 186):
            d.ellipse([wx - 20, 148, wx + 20, 188], fill=DK, outline=MD, width=5)
    make("harv", (112, 212, 118), ic_harv)

    def ic_hero(d):
        draw_star(d, 128, 124, 78, 32, HI, DK)
        draw_star(d, 128, 124, 42, 18, FG)
    make("hero", (246, 204, 62), ic_hero)

    # 12. Tactical Stances: DIG IN, RETREAT, HOLD
    def ic_digin(d):
        # Stacked sandbag fortification wall + protective shield arc
        for row, y in enumerate([164, 134, 106]):
            xs = [54, 106, 158] if row % 2 == 0 else [80, 132]
            for x in xs:
                d.rounded_rectangle([x, y, x + 52, y + 28], radius=12, fill=FG, outline=DK, width=3)
        d.arc([44, 42, 212, 178], 200, 340, fill=CY, width=10)
    make("digin", (74, 198, 246), ic_digin)

    def ic_retreat(d):
        # Bold curved tactical withdrawal arrow back to base
        d.polygon([(40, 128), (112, 66), (112, 102), (196, 102), (214, 124), (214, 188), (176, 188), (176, 140), (112, 140), (112, 190)], fill=(246, 168, 62, 255), outline=DK)
    make("retreat", (242, 158, 56), ic_retreat)

    def ic_hold(d):
        # Armored tactical shield + crisp stop cross/octagon
        d.polygon([(128, 38), (204, 68), (194, 158), (128, 212), (62, 158), (52, 68)], fill=MD, outline=DK)
        d.polygon([(128, 58), (184, 80), (176, 148), (128, 190), (80, 148), (72, 80)], fill=FG, outline=DK)
        d.rectangle([98, 92, 118, 152], fill=DK)
        d.rectangle([138, 92, 158, 152], fill=DK)
    make("hold", (162, 178, 192), ic_hold)

    # 13. General's Powers: LEADER, BARRAGE, STRIKE, UPGRADE
    def ic_leader(d):
        # Radiant commander star + laurel/aura rings
        d.ellipse([36, 36, 220, 220], outline=HI, width=7)
        d.ellipse([54, 54, 202, 202], outline=(246, 214, 104, 150), width=4)
        draw_star(d, 128, 128, 64, 26, HI, DK)
    make("leader", (248, 204, 58), ic_leader)

    def ic_barrage(d):
        # Three incoming artillery shells + blast rings
        for (sx, sy) in [(76, 54), (128, 42), (180, 58)]:
            d.polygon([(sx, sy), (sx + 16, sy + 12), (sx - 20, sy + 72), (sx - 36, sy + 60)], fill=FG, outline=DK)
            d.polygon([(sx - 20, sy + 72), (sx - 34, sy + 88), (sx - 36, sy + 60)], fill=RD)
        d.ellipse([48, 146, 208, 208], outline=(252, 128, 48, 255), width=8)
        d.ellipse([78, 160, 178, 196], fill=(252, 148, 54, 180))
    make("barrage", (250, 114, 42), ic_barrage)

    def ic_strike(d):
        # Strategic superweapon targeting reticle + impact burst
        d.ellipse([44, 44, 212, 212], outline=RD, width=10)
        d.ellipse([78, 78, 178, 178], outline=HI, width=6)
        d.line([(128, 24), (128, 92)], fill=RD, width=8)
        d.line([(128, 164), (128, 232)], fill=RD, width=8)
        d.line([(24, 128), (92, 128)], fill=RD, width=8)
        d.line([(164, 128), (232, 128)], fill=RD, width=8)
        d.ellipse([112, 112, 144, 144], fill=HI)
    make("strike", (248, 54, 44), ic_strike)

    def ic_upgrade(d):
        # Double upward military chevron + tech star
        for y0 in (118, 162):
            d.polygon([(52, y0), (128, y0 - 44), (204, y0), (204, y0 + 26), (128, y0 - 18), (52, y0 + 26)], fill=CY, outline=DK)
        draw_star(d, 128, 62, 24, 10, HI, DK)
    make("upgrade", (102, 184, 250), ic_upgrade)

    print(f"Generated {len(list(ICON_DIR.glob('*.png')))} crisp 256x256 Command Card icons in {ICON_DIR}")


def generate_orthographic_minimap():
    """Renders a true 512x512->1024x1024 top-down shaded satellite-orthographic terrain map of STRAITS OF THUNDER."""
    # Must match FWW3MinimapRenderer::WorldExtentUU = 36000.f ([-18000 .. +18000] in X and Y!)
    EXTENT = 36000.0
    SZ = 512
    img = Image.new("RGB", (SZ, SZ))
    px = img.load()

    # Sun direction (matching Phase 1 DirectionalLight Yaw=-42, Pitch=-38)
    sx, sy, sz_sun = 0.58, -0.52, 0.62

    step_cm = EXTENT / SZ
    for py in range(SZ):
        y_cm = -EXTENT * 0.5 + (py + 0.5) * step_cm
        for pxx in range(SZ):
            x_cm = -EXTENT * 0.5 + (pxx + 0.5) * step_cm
            z, r_dirt, g_asph, b_wet, a_rub = sample_terrain(x_cm, y_cm)

            # Hillshade normal from finite differences
            zx = sample_terrain(x_cm + 140.0, y_cm)[0]
            zy = sample_terrain(x_cm, y_cm + 140.0)[0]
            nx = -(zx - z) / 140.0
            ny = -(zy - z) / 140.0
            nz = 1.0
            nl = math.sqrt(nx * nx + ny * ny + nz * nz)
            ndotl = max(0.38, min(1.22, (nx * sx + ny * sy + nz * sz_sun) / nl * 0.95 + 0.38))

            # Check if inside bridge deck (exact 3 causeway bridges!)
            scx = strait_center_x(y_cm)
            on_bridge = False
            for by in (-4800.0, 0.0, 4800.0):
                if abs(y_cm - by) < 460.0 and abs(x_cm - scx) < 1720.0:
                    on_bridge = True
                    break

            if z < -65.0 and not on_bridge:
                # Shimmering Persian Gulf sea strait water (depth-shaded turquoise -> deep navy!)
                depth01 = max(0.0, min(1.0, (-65.0 - z) / 180.0))
                cr = int(34 * (1.0 - depth01) + 14 * depth01)
                cg = int(96 * (1.0 - depth01) + 46 * depth01)
                cb = int(112 * (1.0 - depth01) + 74 * depth01)
                # Subtle shoreline foam highlight
                if z > -82.0:
                    cr, cg, cb = int(cr * 0.6 + 150 * 0.4), int(cg * 0.6 + 155 * 0.4), int(cb * 0.6 + 148 * 0.4)
            else:
                # 5-layer desert sand + packed dirt + rubble + wet shore + cracked asphalt roads
                # Base desert sand
                cr, cg, cb = 148.0, 128.0, 96.0
                # Blend packed dirt
                cr = cr * (1 - r_dirt * 0.6) + 112.0 * (r_dirt * 0.6)
                cg = cg * (1 - r_dirt * 0.6) + 94.0 * (r_dirt * 0.6)
                cb = cb * (1 - r_dirt * 0.6) + 68.0 * (r_dirt * 0.6)
                # Blend rocky high-ground rubble/scree
                cr = cr * (1 - a_rub * 0.65) + 124.0 * (a_rub * 0.65)
                cg = cg * (1 - a_rub * 0.65) + 112.0 * (a_rub * 0.65)
                cb = cb * (1 - a_rub * 0.65) + 94.0 * (a_rub * 0.65)
                # Blend cracked asphalt roads / bridge decks
                rw = 1.0 if on_bridge else g_asph
                cr = cr * (1 - rw * 0.78) + 68.0 * (rw * 0.78)
                cg = cg * (1 - rw * 0.78) + 67.0 * (rw * 0.78)
                cb = cb * (1 - rw * 0.78) + 64.0 * (rw * 0.78)
                # Darken wet shoreline bank
                if b_wet > 0.01 and not on_bridge:
                    cr *= (1.0 - b_wet * 0.34)
                    cg *= (1.0 - b_wet * 0.34)
                    cb *= (1.0 - b_wet * 0.34)

                # Apply directional hillshade for 3D ridge & escarpment readability!
                cr = int(max(24, min(205, cr * ndotl)))
                cg = int(max(22, min(195, cg * ndotl)))
                cb = int(max(18, min(175, cb * ndotl)))

            px[pxx, py] = (cr, cg, cb)

    # Subtle urban compound footprint accents matching Phase 3 villages/depots
    d = ImageDraw.Draw(img)
    def w2p(wx, wy):
        return (int((wx / EXTENT + 0.5) * SZ), int((wy / EXTENT + 0.5) * SZ))

    for ux, uy in [(-4800, 2200), (4600, -2100), (-5600, -2600), (5400, 2800), (-2800, 6400), (2900, -6300)]:
        cx, cy = w2p(ux, uy)
        d.rectangle([cx - 6, cy - 5, cx + 6, cy + 5], fill=(122, 114, 98), outline=(56, 52, 46))

    out = img.resize((1024, 1024), Image.Resampling.LANCZOS)
    out.save(MINIMAP_OUT, format="PNG")
    print(f"Generated 1024x1024 orthographic terrain minimap: {MINIMAP_OUT}")


if __name__ == "__main__":
    generate_command_icons()
    generate_orthographic_minimap()
