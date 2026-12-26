"""
Pure-Python photorealistic PBR texture generator (zero PIL dependency, uses zlib + struct).
Generates:
  - T_ww3_bridge_deck_D.png & T_ww3_bridge_deck_R.png (blends real Poly Haven T_asphalt_road_D + T_concrete_wall_D)
  - T_ww3_foliage_leaf_D.png & T_ww3_foliage_leaf_N.png (layered Mediterranean olive/cypress/palm foliage)
  - T_ww3_bark_D.png & T_ww3_bark_N.png (weathered fibrous tree bark)
"""
import math
import random
import struct
import zlib
from pathlib import Path

PBR_DIR = Path(r"C:\WW3_Build\_Staging\Downloads\PBRTextures")


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def write_png(path: Path, w: int, h: int, channels: int, buf: bytearray):
    """Write 8-bit grayscale(1), RGB(3), or RGBA(4) PNG."""
    color_type = {1: 0, 3: 2, 4: 6}[channels]
    stride = w * channels
    raw = bytearray()
    for y in range(h):
        raw.append(0)  # Filter None
        off = y * stride
        raw.extend(buf[off:off + stride])
    ihdr = struct.pack(">IIBBBBB", w, h, 8, color_type, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=6)
    data = b"\x89PNG\r\n\x1a\n" + _png_chunk(b"IHDR", ihdr) + _png_chunk(b"IDAT", idat) + _png_chunk(b"IEND", b"")
    path.write_bytes(data)


def read_png_rgb(path: Path):
    """Minimal pure-Python 8-bit non-interlaced PNG reader returning (w, h, channels, bytearray)."""
    raw_bytes = path.read_bytes()
    assert raw_bytes[:8] == b"\x89PNG\r\n\x1a\n", f"Not a PNG: {path}"
    pos = 8
    w = h = bit_depth = color_type = 0
    idat_chunks = []
    while pos < len(raw_bytes):
        length = struct.unpack(">I", raw_bytes[pos:pos + 4])[0]
        ctype = raw_bytes[pos + 4:pos + 8]
        cdata = raw_bytes[pos + 8:pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            w, h, bit_depth, color_type, comp, filt, interlace = struct.unpack(">IIBBBBB", cdata)
            if bit_depth not in (8, 16) or interlace != 0 or color_type not in (0, 2, 6):
                raise ValueError(f"Unsupported PNG format in {path}: bd={bit_depth} ct={color_type} int={interlace}")
        elif ctype == b"IDAT":
            idat_chunks.append(cdata)
        elif ctype == b"IEND":
            break
    ch = {0: 1, 2: 3, 6: 4}[color_type]
    bpp = ch * (2 if bit_depth == 16 else 1)
    decomp = zlib.decompress(b"".join(idat_chunks))
    stride = w * bpp
    out = bytearray(h * w * ch)
    prev = bytearray(stride)
    idx = 0
    for y in range(h):
        ftype = decomp[idx]
        idx += 1
        row = bytearray(decomp[idx:idx + stride])
        idx += stride
        if ftype == 1:  # Sub
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif ftype == 2:  # Up
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif ftype == 3:  # Average
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                b = prev[i]
                row[i] = (row[i] + ((a + b) >> 1)) & 0xFF
        elif ftype == 4:  # Paeth
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                p = a + b - c
                pa = abs(p - a)
                pb = abs(p - b)
                pc = abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                row[i] = (row[i] + pr) & 0xFF
        if bit_depth == 16:
            # Take high byte of each 16-bit big-endian sample
            out[y * w * ch:(y + 1) * w * ch] = row[0::2]
        else:
            out[y * w * ch:(y + 1) * w * ch] = row
        prev = row
    return w, h, ch, out


def _hash2(ix: int, iy: int, seed: int = 0) -> float:
    n = (ix * 374761393 + iy * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0


def _vnoise(x: float, y: float, period_x: int, period_y: int, seed: int = 0) -> float:
    ix = int(math.floor(x))
    iy = int(math.floor(y))
    fx = x - ix
    fy = y - iy
    ux = fx * fx * (3.0 - 2.0 * fx)
    uy = fy * fy * (3.0 - 2.0 * fy)
    x0 = ix % period_x
    x1 = (ix + 1) % period_x
    y0 = iy % period_y
    y1 = (iy + 1) % period_y
    a = _hash2(x0, y0, seed)
    b = _hash2(x1, y0, seed)
    c = _hash2(x0, y1, seed)
    d = _hash2(x1, y1, seed)
    return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy


def _fbm(u: float, v: float, base_px: int, base_py: int, octaves: int = 4, seed: int = 0) -> float:
    val = 0.0
    amp = 0.5
    norm = 0.0
    px, py = base_px, base_py
    for o in range(octaves):
        val += amp * _vnoise(u * px, v * py, px, py, seed + o * 31)
        norm += amp
        amp *= 0.5
        px *= 2
        py *= 2
    return val / norm


def _clamp8(v: float) -> int:
    return 0 if v < 0.0 else (255 if v > 255.0 else int(v))


def _height_to_normal(hmap, w: int, h: int, strength: float = 2.6) -> bytearray:
    out = bytearray(w * h * 3)
    for y in range(h):
        ym = (y - 1) % h
        yp = (y + 1) % h
        for x in range(w):
            xm = (x - 1) % w
            xp = (x + 1) % w
            tl = hmap[ym * w + xm]
            tc = hmap[ym * w + x]
            tr = hmap[ym * w + xp]
            ml = hmap[y * w + xm]
            mr = hmap[y * w + xp]
            bl = hmap[yp * w + xm]
            bc = hmap[yp * w + x]
            br = hmap[yp * w + xp]
            dx = (tr + 2.0 * mr + br - tl - 2.0 * ml - bl) * strength
            dy = (bl + 2.0 * bc + br - tl - 2.0 * tc - tr) * strength
            nx, ny, nz = -dx, -dy, 1.0
            inv = 1.0 / math.sqrt(nx * nx + ny * ny + nz * nz)
            off = (y * w + x) * 3
            out[off] = _clamp8((nx * inv * 0.5 + 0.5) * 255.0)
            out[off + 1] = _clamp8((ny * inv * 0.5 + 0.5) * 255.0)
            out[off + 2] = _clamp8((nz * inv * 0.5 + 0.5) * 255.0)
    return out


def generate_bridge_deck():
    """Photorealistic weathered asphalt & concrete bridge deck using Poly Haven source textures."""
    w, h = 1024, 512
    asph_path = PBR_DIR / "T_asphalt_road_D.png"
    conc_path = PBR_DIR / "T_concrete_wall_D.png"
    sand_path = PBR_DIR / "T_desert_sand_D.png"

    asph = read_png_rgb(asph_path) if asph_path.exists() else None
    conc = read_png_rgb(conc_path) if conc_path.exists() else None
    sand = read_png_rgb(sand_path) if sand_path.exists() else None

    def sample_img(img, u: float, v: float, default_rgb):
        if img is None:
            return default_rgb
        iw, ih, ich, ibuf = img
        sx = int((u % 1.0) * iw) % iw
        sy = int((v % 1.0) * ih) % ih
        off = (sy * iw + sx) * ich
        if ich >= 3:
            return ibuf[off], ibuf[off + 1], ibuf[off + 2]
        g = ibuf[off]
        return g, g, g

    diff = bytearray(w * h * 3)
    rough = bytearray(w * h)

    for y in range(h):
        vn = y / h
        # Tire track darkening along the two driving lanes
        rut_l = math.exp(-((vn - 0.31) / 0.068) ** 2)
        rut_r = math.exp(-((vn - 0.69) / 0.068) ** 2)
        rut = max(rut_l, rut_r)
        # Curb / pedestrian sidewalk zones at outer edges
        is_curb = vn < 0.115 or vn > 0.885
        curb_seam = (0.110 <= vn <= 0.123) or (0.877 <= vn <= 0.890)
        # Subtle sand drift near curbs
        edge_dist = min(abs(vn - 0.125), abs(vn - 0.875))
        sand_edge = max(0.0, 1.0 - edge_dist / 0.11) ** 1.8 if not is_curb else 0.25

        for x in range(w):
            un = x / w
            n_macro = _fbm(un, vn, 6, 4, 3, seed=11)
            n_chip = _fbm(un, vn, 28, 14, 3, seed=29)

            if is_curb:
                cr, cg, cb = sample_img(conc, un * 2.0, vn * 4.0, (132, 128, 120))
                # Slightly warm weathered concrete sidewalk
                r = cr * 0.84 + 12.0
                g = cg * 0.82 + 10.0
                b = cb * 0.78 + 6.0
                rv = 0.88 + (n_chip - 0.5) * 0.10
            else:
                ar, ag, ab = sample_img(asph, un * 2.0, vn * 1.0, (84, 83, 81))
                # Deep realistic weathered dark-grey asphalt (never flat plastic!)
                r = ar * 0.82
                g = ag * 0.81
                b = ab * 0.79
                # Subtle tire wear rubber sheen & darkening
                dark = 1.0 - rut * 0.22
                r *= dark
                g *= dark
                b *= dark
                rv = 0.84 - rut * 0.18 + (n_chip - 0.5) * 0.10

            # Sand / desert dust drift along curb edges & crevices
            sr, sg, sb = sample_img(sand, un * 2.0, vn * 2.0, (148, 130, 98))
            dust_w = sand_edge * (0.28 + 0.42 * n_macro)
            if dust_w > 0.01:
                r = r * (1.0 - dust_w) + (sr * 0.78) * dust_w
                g = g * (1.0 - dust_w) + (sg * 0.76) * dust_w
                b = b * (1.0 - dust_w) + (sb * 0.72) * dust_w
                rv = rv * (1.0 - dust_w) + 0.94 * dust_w

            # Worn off-white edge shoulder lines (weathered & chipped!)
            if (0.146 <= vn <= 0.159) or (0.841 <= vn <= 0.854):
                paint_mask = max(0.0, min(1.0, (n_chip - 0.24) * 2.2)) * (0.62 - dust_w * 0.45)
                if paint_mask > 0.0:
                    r = r * (1.0 - paint_mask) + 158.0 * paint_mask
                    g = g * (1.0 - paint_mask) + 152.0 * paint_mask
                    b = b * (1.0 - paint_mask) + 140.0 * paint_mask
                    rv = rv * (1.0 - paint_mask) + 0.76 * paint_mask

            # Worn muted ochre-yellow dashed center line (realistic military highway, zero neon!)
            if 0.488 <= vn <= 0.512:
                dash_phase = (x % 170) / 170.0
                if 0.12 <= dash_phase <= 0.58:
                    # Soften dash ends + heavy tire chipping
                    end_fade = min((dash_phase - 0.12) / 0.04, (0.58 - dash_phase) / 0.04, 1.0)
                    paint_mask = max(0.0, min(1.0, (n_chip - 0.28) * 2.1)) * end_fade * 0.58
                    if paint_mask > 0.0:
                        r = r * (1.0 - paint_mask) + 162.0 * paint_mask
                        g = g * (1.0 - paint_mask) + 132.0 * paint_mask
                        b = b * (1.0 - paint_mask) + 58.0 * paint_mask
                        rv = rv * (1.0 - paint_mask) + 0.74 * paint_mask

            # Curb gutter shadow seam
            if curb_seam:
                r *= 0.52
                g *= 0.52
                b *= 0.52
                rv = 0.95

            # Concrete bridge expansion joints (every 256 px across the deck)
            ej = x % 256
            if ej <= 4 or ej >= 254:
                f = 0.46 if (ej <= 2 or ej >= 255) else 0.72
                r *= f
                g *= f
                b *= f
                rv = 0.92

            off = (y * w + x) * 3
            diff[off] = _clamp8(r)
            diff[off + 1] = _clamp8(g)
            diff[off + 2] = _clamp8(b)
            rough[y * w + x] = _clamp8(rv * 255.0)

    d_out = PBR_DIR / "T_ww3_bridge_deck_D.png"
    r_out = PBR_DIR / "T_ww3_bridge_deck_R.png"
    write_png(d_out, w, h, 3, diff)
    write_png(r_out, w, h, 1, rough)
    print(f"Generated {d_out.name} & {r_out.name}")
    return d_out, r_out


def generate_foliage_textures():
    """Rich layered Mediterranean olive/cypress/palm leaf canopy diffuse (RGBA) + normal map."""
    w, h = 512, 512
    # Start with shadowed interior canopy base (so solid foliage meshes never have black voids)
    r_buf = [32.0] * (w * h)
    g_buf = [46.0] * (w * h)
    b_buf = [22.0] * (w * h)
    a_buf = [235.0] * (w * h)
    hmap = [0.15] * (w * h)

    # Layer procedural organic leaves from dark interior to sunlit tips
    rng = random.Random(404)
    n_leaves = 1900
    for i in range(n_leaves):
        layer = i / n_leaves  # 0 = deep shadow, 1 = sunlit top leaves
        cx = rng.uniform(0, w)
        cy = rng.uniform(0, h)
        ang = rng.uniform(0, math.tau)
        ca, sa = math.cos(ang), math.sin(ang)
        rx = rng.uniform(11.0, 24.0) * (1.15 - 0.35 * layer)
        ry = rng.uniform(3.8, 7.8) * (1.1 - 0.25 * layer)

        # Olive/cypress/Mediterranean leaf palette (realistic muted military-landscape greens, zero cartoon neon!)
        warm = rng.uniform(-0.12, 0.14)
        base_r = 30.0 + layer * 48.0 + warm * 28.0
        base_g = 46.0 + layer * 58.0 + warm * 16.0
        base_b = 20.0 + layer * 24.0 - warm * 6.0

        rad = int(max(rx, ry)) + 2
        ix0 = int(cx) - rad
        iy0 = int(cy) - rad
        for py in range(iy0, iy0 + 2 * rad + 1):
            dy = py - cy
            wy = py % h
            for px in range(ix0, ix0 + 2 * rad + 1):
                dx = px - cx
                lx = (dx * ca + dy * sa) / rx
                ly = (-dx * sa + dy * ca) / ry
                # Pointed leaf contour
                dist = lx * lx + (ly / max(0.25, 1.0 - 0.35 * abs(lx))) ** 2
                if dist <= 1.0:
                    wx = px % w
                    idx = wy * w + wx
                    # Leaf center vein + dome shading
                    vein = math.exp(-((ly * 4.5) ** 2)) * 0.16
                    dome = math.sqrt(max(0.0, 1.0 - dist))
                    shade = 0.72 + 0.38 * dome + vein + 0.15 * lx
                    r_buf[idx] = base_r * shade
                    g_buf[idx] = base_g * shade
                    b_buf[idx] = base_b * shade
                    a_buf[idx] = 255.0
                    hmap[idx] = 0.25 + layer * 0.55 + dome * 0.20

    diff = bytearray(w * h * 4)
    for i in range(w * h):
        off = i * 4
        diff[off] = _clamp8(r_buf[i])
        diff[off + 1] = _clamp8(g_buf[i])
        diff[off + 2] = _clamp8(b_buf[i])
        diff[off + 3] = _clamp8(a_buf[i])

    norm = _height_to_normal(hmap, w, h, strength=2.4)
    d_out = PBR_DIR / "T_ww3_foliage_leaf_D.png"
    n_out = PBR_DIR / "T_ww3_foliage_leaf_N.png"
    write_png(d_out, w, h, 4, diff)
    write_png(n_out, w, h, 3, norm)
    print(f"Generated {d_out.name} & {n_out.name}")
    return d_out, n_out


def generate_bark_textures():
    """Weathered vertical-fissure tree bark diffuse (RGB) + normal map."""
    w, h = 512, 512
    diff = bytearray(w * h * 3)
    hmap = [0.5] * (w * h)

    for y in range(h):
        v = y / h
        for x in range(w):
            u = x / w
            # Vertically stretched fibrous bark ridges
            warp = (_fbm(u, v, 4, 4, 3, seed=71) - 0.5) * 0.08
            ridge = _fbm((u + warp) % 1.0, v, 24, 4, 4, seed=83)
            grain = _fbm(u, v, 48, 12, 3, seed=97)
            moss = _fbm(u, v, 8, 8, 3, seed=103)

            # Deep crevices vs raised bark plates
            plate = max(0.0, min(1.0, (ridge - 0.22) * 1.55))
            hval = plate * 0.78 + grain * 0.22
            hmap[y * w + x] = hval

            # Warm weathered brown-grey bark
            r = 34.0 + hval * 54.0
            g = 27.0 + hval * 43.0
            b = 20.0 + hval * 31.0
            # Subtle dusty lichen in mid-tones
            if moss > 0.66:
                mw = (moss - 0.66) * 1.2
                r = r * (1.0 - mw) + 74.0 * mw
                g = g * (1.0 - mw) + 76.0 * mw
                b = b * (1.0 - mw) + 58.0 * mw

            off = (y * w + x) * 3
            diff[off] = _clamp8(r)
            diff[off + 1] = _clamp8(g)
            diff[off + 2] = _clamp8(b)

    norm = _height_to_normal(hmap, w, h, strength=3.2)
    d_out = PBR_DIR / "T_ww3_bark_D.png"
    n_out = PBR_DIR / "T_ww3_bark_N.png"
    write_png(d_out, w, h, 3, diff)
    write_png(n_out, w, h, 3, norm)
    print(f"Generated {d_out.name} & {n_out.name}")
    return d_out, n_out


def generate_all():
    generate_bridge_deck()
    generate_foliage_textures()
    generate_bark_textures()


if __name__ == "__main__":
    generate_all()
