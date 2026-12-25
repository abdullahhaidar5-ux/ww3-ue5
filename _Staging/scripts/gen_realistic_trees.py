"""
Generates 4 realistic multi-branch, layered-canopy military theater tree GLBs
(tree1=Mediterranean Broadleaf/Oak, tree2=Date Palm, tree3=Alpine Pine Conifer, tree4=Desert Olive/Acacia)
directly into C:\WW3_Build\_Staging\Converted\Models_Baked\ to replace cartoonish blob spheres.
"""
import json
import math
import random
import struct
from pathlib import Path

OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Models_Baked")
OUT_DIR.mkdir(parents=True, exist_ok=True)


def pad4(b: bytearray, fill=b"\x00"):
    rem = len(b) % 4
    if rem:
        b.extend(fill * (4 - rem))


class MeshBuilder:
    def __init__(self):
        self.buckets = {}  # mat_idx -> {"pos":[], "nrm":[], "uv":[], "idx":[]}

    def _b(self, mat_idx):
        return self.buckets.setdefault(mat_idx, {"pos": [], "nrm": [], "uv": [], "idx": []})

    def add_tapered_cyl(self, mat_idx, p0, p1, r0, r1, segs=7):
        b = self._b(mat_idx)
        dx, dy, dz = p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]
        length = math.sqrt(dx * dx + dy * dy + dz * dz)
        if length < 1e-5:
            return
        ux, uy, uz = dx / length, dy / length, dz / length
        # Basis vectors perpendicular to axis u
        if abs(uy) < 0.9:
            ax, ay, az = 0.0, 1.0, 0.0
        else:
            ax, ay, az = 1.0, 0.0, 0.0
        vx = ay * uz - az * uy
        vy = az * ux - ax * uz
        vz = ax * uy - ay * ux
        vl = math.sqrt(vx * vx + vy * vy + vz * vz)
        vx, vy, vz = vx / vl, vy / vl, vz / vl
        wx = uy * vz - uz * vy
        wy = uz * vx - ux * vz
        wz = ux * vy - uy * vx

        base = len(b["pos"])
        for i in range(segs + 1):
            ang = (2.0 * math.pi * i) / segs
            ca, sa = math.cos(ang), math.sin(ang)
            nx = vx * ca + wx * sa
            ny = vy * ca + wy * sa
            nz = vz * ca + wz * sa
            u_coord = i / segs
            b["pos"].append((p0[0] + nx * r0, p0[1] + ny * r0, p0[2] + nz * r0))
            b["nrm"].append((nx, ny, nz))
            b["uv"].append((u_coord, 0.0))
            b["pos"].append((p1[0] + nx * r1, p1[1] + ny * r1, p1[2] + nz * r1))
            b["nrm"].append((nx, ny, nz))
            b["uv"].append((u_coord, length * 0.5))

        for i in range(segs):
            i0 = base + i * 2
            i1 = i0 + 1
            i2 = i0 + 2
            i3 = i0 + 3
            b["idx"].extend([i0, i2, i1, i1, i2, i3])

    def add_leaf_cluster(self, mat_idx, cx, cy, cz, rx, ry, rz, rng, detail=10):
        """Organic jagged foliage cluster made of crossed leaf blades/facets (not a smooth sphere!)."""
        b = self._b(mat_idx)
        for k in range(detail):
            yaw = rng.uniform(0, 2 * math.pi)
            pitch = rng.uniform(-0.55, 0.55)
            ox = cx + rng.uniform(-rx * 0.55, rx * 0.55)
            oy = cy + rng.uniform(-ry * 0.45, ry * 0.55)
            oz = cz + rng.uniform(-rz * 0.55, rz * 0.55)
            w = rx * rng.uniform(0.45, 0.85)
            h = ry * rng.uniform(0.42, 0.78)
            cyw, syw = math.cos(yaw), math.sin(yaw)
            cp, sp = math.cos(pitch), math.sin(pitch)
            # Diamond leaf-frond quad (2 tris, double-sided feel via gentle bend)
            pts_local = [
                (0.0, -h * 0.4, 0.0),
                (-w * 0.55, h * 0.1, w * 0.18),
                (0.0, h * 0.65, -w * 0.12),
                (w * 0.55, h * 0.1, w * 0.18),
            ]
            base = len(b["pos"])
            for idx_p, (lx, ly, lz) in enumerate(pts_local):
                # Rotate pitch then yaw
                py_ = ly * cp - lz * sp
                pz_ = ly * sp + lz * cp
                px_ = lx * cyw - pz_ * syw
                pz2 = lx * syw + pz_ * cyw
                b["pos"].append((ox + px_, oy + py_, oz + pz2))
                # Upward-biased normal for soft natural foliage shading
                nx = (ox + px_ - cx) / max(rx, 0.1)
                ny = max(0.25, (oy + py_ - cy) / max(ry, 0.1) + 0.5)
                nz = (oz + pz2 - cz) / max(rz, 0.1)
                nl = math.sqrt(nx * nx + ny * ny + nz * nz)
                b["nrm"].append((nx / nl, ny / nl, nz / nl))
                b["uv"].append(((0.5, 0.0), (0.0, 0.5), (0.5, 1.0), (1.0, 0.5))[idx_p])
            b["idx"].extend([base, base + 1, base + 2, base, base + 2, base + 3])

    def add_palm_frond(self, mat_idx, ox, oy, oz, yaw, length, width, droop):
        b = self._b(mat_idx)
        cyw, syw = math.cos(yaw), math.sin(yaw)
        segs = 6
        prev_l = prev_r = None
        for s in range(segs + 1):
            t = s / segs
            r = t * length
            y = oy + math.sin(t * math.pi * 0.65) * (length * 0.28) - (t * t) * droop
            w = width * math.sin(max(0.06, t) * math.pi * 0.92)
            # Spine center
            sx = ox + cyw * r
            sz = oz + syw * r
            px = -syw * w
            pz = cyw * w
            base = len(b["pos"])
            b["pos"].append((sx - px, y - w * 0.22, sz - pz))
            b["nrm"].append((0.0, 0.9, 0.1))
            b["uv"].append((0.0, t))
            b["pos"].append((sx, y + w * 0.14, sz))
            b["nrm"].append((0.0, 1.0, 0.0))
            b["uv"].append((0.5, t))
            b["pos"].append((sx + px, y - w * 0.22, sz + pz))
            b["nrm"].append((0.0, 0.9, -0.1))
            b["uv"].append((1.0, t))
            if s > 0:
                p0, p1, p2 = base - 3, base - 2, base - 1
                c0, c1, c2 = base, base + 1, base + 2
                b["idx"].extend([p0, c0, c1, p0, c1, p1, p1, c1, c2, p1, c2, p2])

    def export_glb(self, out_path: Path, name: str, materials: list):
        new_bin = bytearray()
        new_bvs = []
        new_accs = []
        prims = []

        def add_bv(raw_bytes, target=None):
            pad4(new_bin)
            off = len(new_bin)
            new_bin.extend(raw_bytes)
            bv = {"buffer": 0, "byteOffset": off, "byteLength": len(raw_bytes)}
            if target is not None:
                bv["target"] = target
            idx = len(new_bvs)
            new_bvs.append(bv)
            return idx

        for mi in sorted(self.buckets.keys()):
            b = self.buckets[mi]
            pos, nrm, uv, idx = b["pos"], b["nrm"], b["uv"], b["idx"]
            if not pos or len(idx) < 3:
                continue
            flat_p = [c for v in pos for c in v]
            pbv = add_bv(struct.pack("<" + "f" * len(flat_p), *flat_p), 34962)
            p_acc = len(new_accs)
            new_accs.append({
                "bufferView": pbv, "componentType": 5126, "count": len(pos), "type": "VEC3",
                "min": [min(v[k] for v in pos) for k in range(3)],
                "max": [max(v[k] for v in pos) for k in range(3)],
            })
            flat_n = [c for v in nrm for c in v]
            nbv = add_bv(struct.pack("<" + "f" * len(flat_n), *flat_n), 34962)
            n_acc = len(new_accs)
            new_accs.append({"bufferView": nbv, "componentType": 5126, "count": len(nrm), "type": "VEC3"})
            flat_u = [c for v in uv for c in v]
            ubv = add_bv(struct.pack("<" + "f" * len(flat_u), *flat_u), 34962)
            u_acc = len(new_accs)
            new_accs.append({"bufferView": ubv, "componentType": 5126, "count": len(uv), "type": "VEC2"})
            max_i = max(idx)
            if max_i < 65535:
                ibv = add_bv(struct.pack("<" + "H" * len(idx), *idx), 34963)
                ict = 5123
            else:
                ibv = add_bv(struct.pack("<" + "I" * len(idx), *idx), 34963)
                ict = 5125
            i_acc = len(new_accs)
            new_accs.append({"bufferView": ibv, "componentType": ict, "count": len(idx), "type": "SCALAR"})
            prims.append({"attributes": {"POSITION": p_acc, "NORMAL": n_acc, "TEXCOORD_0": u_acc}, "indices": i_acc, "material": mi, "mode": 4})

        pad4(new_bin)
        j = {
            "asset": {"version": "2.0", "generator": "WW3_RealisticTrees"},
            "scene": 0,
            "scenes": [{"nodes": [0]}],
            "nodes": [{"name": name, "mesh": 0}],
            "meshes": [{"name": name, "primitives": prims}],
            "materials": materials,
            "accessors": new_accs,
            "bufferViews": new_bvs,
            "buffers": [{"byteLength": len(new_bin)}],
        }
        jb = bytearray(json.dumps(j, separators=(",", ":")).encode("utf-8"))
        pad4(jb, b" ")
        out = bytearray()
        out.extend(struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(jb) + 8 + len(new_bin)))
        out.extend(struct.pack("<II", len(jb), 0x4E4F534A))
        out.extend(jb)
        out.extend(struct.pack("<II", len(new_bin), 0x004E4942))
        out.extend(new_bin)
        out_path.write_bytes(out)


def build_tree1_oak():
    rng = random.Random(101)
    mb = MeshBuilder()
    # Multi-segment gnarled trunk + 5 primary limbs + secondary twigs
    mb.add_tapered_cyl(0, (0, 0, 0), (0.08, 2.2, -0.05), 0.34, 0.24, 8)
    mb.add_tapered_cyl(0, (0.08, 2.2, -0.05), (-0.06, 4.1, 0.08), 0.24, 0.16, 7)
    limbs = [
        ((0.02, 2.7, 0.0), (1.45, 4.6, 0.75), 0.14, 0.06),
        ((0.02, 2.9, 0.0), (-1.35, 4.8, 0.65), 0.14, 0.06),
        ((0.0,  3.1, 0.0), (0.35, 5.2, -1.55), 0.13, 0.05),
        ((-0.05, 3.6, 0.05), (-0.95, 5.9, -0.85), 0.11, 0.05),
        ((-0.05, 4.0, 0.08), (0.55, 6.4, 0.55), 0.11, 0.04),
    ]
    for p0, p1, r0, r1 in limbs:
        mb.add_tapered_cyl(0, p0, p1, r0, r1, 6)
        mb.add_leaf_cluster(1, p1[0], p1[1] + 0.35, p1[2], 1.55, 1.15, 1.55, rng, 18)
        mb.add_leaf_cluster(2, p1[0] * 0.75, p1[1] - 0.15, p1[2] * 0.75, 1.25, 0.95, 1.25, rng, 12)
    mb.add_leaf_cluster(1, 0.0, 6.8, 0.0, 1.75, 1.25, 1.75, rng, 20)
    mats = [
        {"name": "tree1_bark", "pbrMetallicRoughness": {"baseColorFactor": [0.24, 0.18, 0.13, 1.0], "roughnessFactor": 0.92, "metallicFactor": 0.0}, "doubleSided": True},
        {"name": "tree1_leaf_light", "pbrMetallicRoughness": {"baseColorFactor": [0.26, 0.36, 0.17, 1.0], "roughnessFactor": 0.84, "metallicFactor": 0.0}, "doubleSided": True},
        {"name": "tree1_leaf_dark", "pbrMetallicRoughness": {"baseColorFactor": [0.17, 0.25, 0.12, 1.0], "roughnessFactor": 0.88, "metallicFactor": 0.0}, "doubleSided": True},
    ]
    mb.export_glb(OUT_DIR / "tree1.glb", "tree1", mats)


def build_tree2_palm():
    rng = random.Random(202)
    mb = MeshBuilder()
    # Curved segmented date palm trunk (iconic Persian Gulf / Levant look!)
    pts = [(0.0, 0.0, 0.0), (0.14, 1.8, 0.06), (0.36, 3.6, 0.14), (0.48, 5.4, 0.18), (0.42, 7.2, 0.14), (0.30, 8.6, 0.08)]
    rads = [0.34, 0.27, 0.23, 0.20, 0.17, 0.15]
    for i in range(len(pts) - 1):
        mb.add_tapered_cyl(0, pts[i], pts[i + 1], rads[i], rads[i + 1], 7)
    cx, cy, cz = pts[-1]
    # 13 arching date palm fronds in two whorls
    for k in range(9):
        yaw = (2 * math.pi * k) / 9 + rng.uniform(-0.1, 0.1)
        mb.add_palm_frond(1, cx, cy, cz, yaw, rng.uniform(2.6, 3.3), 0.52, rng.uniform(1.3, 1.8))
    for k in range(6):
        yaw = (2 * math.pi * k) / 6 + 0.3
        mb.add_palm_frond(2, cx, cy + 0.18, cz, yaw, rng.uniform(1.9, 2.4), 0.42, rng.uniform(0.6, 0.95))
    mats = [
        {"name": "tree2_palm_bark", "pbrMetallicRoughness": {"baseColorFactor": [0.30, 0.23, 0.16, 1.0], "roughnessFactor": 0.94, "metallicFactor": 0.0}, "doubleSided": True},
        {"name": "tree2_palm_frond", "pbrMetallicRoughness": {"baseColorFactor": [0.25, 0.35, 0.16, 1.0], "roughnessFactor": 0.80, "metallicFactor": 0.0}, "doubleSided": True},
        {"name": "tree2_palm_crown", "pbrMetallicRoughness": {"baseColorFactor": [0.32, 0.42, 0.19, 1.0], "roughnessFactor": 0.78, "metallicFactor": 0.0}, "doubleSided": True},
    ]
    mb.export_glb(OUT_DIR / "tree2.glb", "tree2", mats)


def build_tree3_pine():
    rng = random.Random(303)
    mb = MeshBuilder()
    mb.add_tapered_cyl(0, (0, 0, 0), (0, 8.2, 0), 0.28, 0.05, 7)
    # 6 tiered pine bough whorls
    for tier in range(6):
        y = 1.9 + tier * 1.15
        rad = max(0.55, 2.35 - tier * 0.34)
        n_boughs = 7 - tier // 2
        for k in range(n_boughs):
            ang = (2 * math.pi * k) / n_boughs + tier * 0.55
            bx = math.cos(ang) * rad
            bz = math.sin(ang) * rad
            mb.add_tapered_cyl(0, (0, y, 0), (bx * 0.72, y - 0.25, bz * 0.72), 0.07, 0.025, 5)
            mb.add_leaf_cluster(1 if tier % 2 == 0 else 2, bx * 0.78, y - 0.15, bz * 0.78, rad * 0.55, 0.55, rad * 0.55, rng, 10)
    mb.add_leaf_cluster(1, 0, 8.4, 0, 0.65, 0.85, 0.65, rng, 10)
    mats = [
        {"name": "tree3_pine_bark", "pbrMetallicRoughness": {"baseColorFactor": [0.22, 0.16, 0.11, 1.0], "roughnessFactor": 0.92, "metallicFactor": 0.0}, "doubleSided": True},
        {"name": "tree3_needle_a", "pbrMetallicRoughness": {"baseColorFactor": [0.14, 0.24, 0.13, 1.0], "roughnessFactor": 0.86, "metallicFactor": 0.0}, "doubleSided": True},
        {"name": "tree3_needle_b", "pbrMetallicRoughness": {"baseColorFactor": [0.19, 0.30, 0.16, 1.0], "roughnessFactor": 0.84, "metallicFactor": 0.0}, "doubleSided": True},
    ]
    mb.export_glb(OUT_DIR / "tree3.glb", "tree3", mats)


def build_tree4_olive():
    rng = random.Random(404)
    mb = MeshBuilder()
    # Wide-spreading Mediterranean olive / desert acacia
    mb.add_tapered_cyl(0, (0, 0, 0), (0.05, 1.7, 0.0), 0.30, 0.22, 7)
    for k in range(5):
        ang = (2 * math.pi * k) / 5 + 0.2
        bx, bz = math.cos(ang) * 1.9, math.sin(ang) * 1.9
        by = 3.6 + rng.uniform(-0.25, 0.45)
        mb.add_tapered_cyl(0, (0.05, 1.6, 0.0), (bx, by, bz), 0.14, 0.05, 6)
        mb.add_leaf_cluster(1, bx, by + 0.35, bz, 1.55, 0.85, 1.55, rng, 16)
    mb.add_leaf_cluster(2, 0, 4.3, 0, 1.95, 0.95, 1.95, rng, 18)
    mats = [
        {"name": "tree4_olive_bark", "pbrMetallicRoughness": {"baseColorFactor": [0.28, 0.24, 0.19, 1.0], "roughnessFactor": 0.92, "metallicFactor": 0.0}, "doubleSided": True},
        {"name": "tree4_olive_leaf", "pbrMetallicRoughness": {"baseColorFactor": [0.28, 0.34, 0.21, 1.0], "roughnessFactor": 0.84, "metallicFactor": 0.0}, "doubleSided": True},
        {"name": "tree4_olive_silver", "pbrMetallicRoughness": {"baseColorFactor": [0.34, 0.38, 0.27, 1.0], "roughnessFactor": 0.82, "metallicFactor": 0.0}, "doubleSided": True},
    ]
    mb.export_glb(OUT_DIR / "tree4.glb", "tree4", mats)


if __name__ == "__main__":
    build_tree1_oak()
    build_tree2_palm()
    build_tree3_pine()
    build_tree4_olive()
    print("Generated 4 realistic multi-branch/canopy tree GLBs (tree1..tree4).")
