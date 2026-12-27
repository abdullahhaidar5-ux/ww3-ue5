"""Wave G4 Desert Slice Terrain, Craters, Left Wall, Oasis Shoreline & Frontline Polish.

Idempotent headless UE 5.8 Python script — run ONCE on C:\\WW3_Build after merge:
    UnrealEditor-Cmd.exe "c:/WW3_Build/WW3.uproject" -NullRHI -NoSound -Unattended -NoPause -NoSplash \
        -abslog="c:/WW3_Build/Saved/Logs/apply_g4.log" \
        -ExecutePythonScript="c:/WW3_Build/Tools/coh_slice/apply_g4.py"

Fixes Blind Gate Rev 5 defects across Rules 1, 3, and 6:
  1. Destroys ALL DuneBerm_F4_* actors (removes sunken rectangular slab in env_desert_20
     and sharp foreground seam in env_oasis).
  2. Destroys ALL clay-saucer CraterRim_* StaticMeshActors and replaces each at its exact
     (X, Y, Z) with terrain-conforming jagged charred M_Decal_Crater (620..820cm, SortOrder=4)
     + overlapping M_Decal_Scorch (720..920cm, SortOrder=3) + 5..7 half-embedded dark desert
     rubble rocks (scale 0.18..0.38, receives_decals=False).
  3. Inspects West Compound wall strip (X in [-17900, -17100], Y in [-400, 2800]), rotates
     Kit_C_GateW inward (yaw=0 so open steel leaves swing inside courtyard +X instead of
     protruding west outside wall), and aligns/removes any protruding fence/wire/barricade
     fragments sticking outside X < -17420.
  4. Re-imports high-contrast jagged T_Decal_Crater_{A,N,R} & T_Decal_Scorch_{A,N,R} and
     rebuilds M_Decal_Crater (opacity=0.96) & M_Decal_Scorch (opacity=0.88), eliminating
     soft grey road scorch dots (Decal_E3_KZ_Crater* / Decal_Scorch*).
  5. Re-imports crisp dark-rimmed T_Decal_FrontlineDash, rebuilds M_Decal_FrontlineBlue
     (#3888FF + Emissive=BaseColor*0.28, opacity=0.88) & M_Decal_FrontlineRed
     (#F23C34 + Emissive=BaseColor*0.28, opacity=0.88) using verified (decal_U*UTile, decal_V)
     mapping, and updates Sector_Compound box_extent -> (3150, 4400, 1200) so its eastern
     contested border sits cleanly at X=-12350 cm (12.5m east of East Gate, inside 07/08 view).
  6. Re-imports irregular organic T_Decal_OasisWetRim, tightens Decal_F4_OasisWetRim scale
     by ~14% to hug pond waterline (rx*208, ry*208), and scatters 16 small shoreline rocks
     along the wet waterline breaking up the water-to-sand transition.
  7. Re-enforces receives_decals=True ONLY on Terrain_DesertStorm & DirtRoad_* and False on
     ALL other static/instanced meshes, then saves level & dirty packages under DESERT_ROOT.
"""
from __future__ import annotations

import json
import math
import os
import random
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import (
    DESERT_ROOT,
    LEVEL_PATH,
    TerrainSampler,
    const1,
    create_or_reset_material,
    import_texture,
    load_layout,
    mat_connect,
    mat_expr,
    mat_prop,
    scalar_param,
    tex_sample,
    vec_param,
)
from apply_c4 import _mul, _sat, _spawn_decal
from apply_d3 import rebuild_decal_fade_alpha

GEN_DIR = os.path.join(SCRIPT_DIR, "generated")
DECAL_SRC = os.path.join(GEN_DIR, "decals")
IMPORTED_MANIFEST = os.path.join(GEN_DIR, "imported_manifest.json")
MESH_BOUNDS_PATH = os.path.join(GEN_DIR, "mesh_bounds.json")

DECAL_DIR = f"{DESERT_ROOT}/Decals"
MAT_DIR = f"{DESERT_ROOT}/Materials"

# Canonical 5 crater locations from apply_b3.py (fallback on idempotent re-run after CraterRim_* deleted)
FALLBACK_CRATER_SPOTS = [
    ("CraterRim_01_Center", -5200.0, -1800.0, 0.88),
    ("CraterRim_02_CenterEast", 1200.0, -600.0, 1.05),
    ("CraterRim_03_Battlefield", 4800.0, 1000.0, 0.96),
    ("CraterRim_04_MidSouth", 800.0, 2400.0, 0.90),
    ("CraterRim_05_MidNorth", -1000.0, -3400.0, 0.84),
]


def _set_clamp(tex: unreal.Texture2D | None) -> None:
    if not isinstance(tex, unreal.Texture2D):
        return
    tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    tex.modify()
    unreal.EditorAssetLibrary.save_loaded_asset(tex)


# ---------------------------------------------------------------------------
# 1. Re-import High-Contrast Jagged Crater & Scorch Decals + Rebuild Materials
# ---------------------------------------------------------------------------
def reimport_g4_craters_and_scorch() -> None:
    for stem in ("T_Decal_Crater", "T_Decal_Scorch"):
        ta = import_texture(os.path.join(DECAL_SRC, f"{stem}_A.png"), DECAL_DIR, f"{stem}_A", is_srgb=True)
        _set_clamp(ta)
        tn = import_texture(os.path.join(DECAL_SRC, f"{stem}_N.png"), DECAL_DIR, f"{stem}_N", is_srgb=False, is_normal=True, flip_green=False)
        _set_clamp(tn)
        tr = import_texture(os.path.join(DECAL_SRC, f"{stem}_R.png"), DECAL_DIR, f"{stem}_R", is_srgb=False)
        _set_clamp(tr)

    rebuild_decal_fade_alpha("M_Decal_Crater", "T_Decal_Crater", opacity_mul=0.96)
    rebuild_decal_fade_alpha("M_Decal_Scorch", "T_Decal_Scorch", opacity_mul=0.88)
    print("[G4] Re-imported jagged T_Decal_Crater/Scorch & rebuilt M_Decal_Crater (0.96) / M_Decal_Scorch (0.88).")


# ---------------------------------------------------------------------------
# 2. Upgrade M_Decal_FrontlineBlue (#3888FF) & M_Decal_FrontlineRed (#F23C34)
# ---------------------------------------------------------------------------
def build_g4_frontline_decals() -> None:
    dash_path = os.path.join(DECAL_SRC, "T_Decal_FrontlineDash.png")
    t_dash = import_texture(dash_path, DECAL_DIR, "T_Decal_FrontlineDash", is_srgb=True)
    if isinstance(t_dash, unreal.Texture2D):
        t_dash.set_editor_property("address_x", unreal.TextureAddress.TA_WRAP)
        t_dash.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        t_dash.modify()
        unreal.EditorAssetLibrary.save_loaded_asset(t_dash)

    # sRGB #3888FF -> linear (0.0395, 0.2462, 1.0000)
    # sRGB #F23C34 -> linear (0.8879, 0.0452, 0.0343)
    specs = [
        ("M_Decal_FrontlineBlue", (0.0395, 0.2462, 1.0000), 0.88, 0.28),
        ("M_Decal_FrontlineRed", (0.8879, 0.0452, 0.0343), 0.88, 0.28),
    ]
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    for mat_name, (cr, cg, cb), op_mul, emissive_mul in specs:
        mat = create_or_reset_material(MAT_DIR, mat_name)
        mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        try:
            mat.set_editor_property("decal_blend_mode", unreal.DecalBlendMode.DBM_TRANSLUCENT)
        except Exception:
            pass

        # UE DecalComponent (pitch=-90): decal_U runs along DecalSize.Z (segment length),
        # decal_V runs across DecalSize.Y (stripe width) -> sample directly at (decal_U * UTile, decal_V)!
        tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -920, -80)
        mu = mat_expr(mat, unreal.MaterialExpressionComponentMask, -720, -140)
        mu.set_editor_property("r", True)
        mu.set_editor_property("g", False)
        mu.set_editor_property("b", False)
        mu.set_editor_property("a", False)
        mv = mat_expr(mat, unreal.MaterialExpressionComponentMask, -720, -20)
        mv.set_editor_property("r", False)
        mv.set_editor_property("g", True)
        mv.set_editor_property("b", False)
        mv.set_editor_property("a", False)
        mat_connect(tc, "", mu, "")
        mat_connect(tc, "", mv, "")

        p_utile = scalar_param(mat, "UTile", 1.0, -720, -260)
        u_scaled = _mul(mat, mu, p_utile, -540, -160)
        uv_app = mat_expr(mat, unreal.MaterialExpressionAppendVector, -380, -80)
        mat_connect(u_scaled, "", uv_app, "A")
        mat_connect(mv, "", uv_app, "B")

        sa = tex_sample(mat, t_dash, -200, -140, st_c, uv_app)
        p_col = vec_param(mat, "LineColor", cr, cg, cb, -200, -340)
        bc = _mul(mat, sa, p_col, 40, -220, "RGB", "")
        mat_prop(bc, "", unreal.MaterialProperty.MP_BASE_COLOR)

        # Subtle emissive lift (BaseColor * 0.28) so tactical blue/red dashes stay unmistakable on sunlit sand
        em = _mul(mat, bc, const1(mat, emissive_mul, 40, -100), 220, -160)
        mat_prop(em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

        p_fade = scalar_param(mat, "FadeAlpha", 1.0, 20, 140)
        op0 = _mul(mat, sa, const1(mat, op_mul, -40, 20), 80, -20, "A", "")
        op_final = _mul(mat, op0, _sat(mat, p_fade, 160, 140), 280, 20)
        mat_prop(op_final, "", unreal.MaterialProperty.MP_OPACITY)
        mat_prop(const1(mat, 0.90, 280, 220), "", unreal.MaterialProperty.MP_ROUGHNESS)

        unreal.MaterialEditingLibrary.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        print(f"[G4] Built {MAT_DIR}/{mat_name} (opacity={op_mul}, emissive={emissive_mul}, FadeAlpha=1.0)")


# ---------------------------------------------------------------------------
# 3. Re-import Irregular Organic Oasis Wet-Rim Texture & Rebuild Material
# ---------------------------------------------------------------------------
def build_g4_oasis_wet_rim_material() -> unreal.Material | None:
    t_wet = import_texture(os.path.join(DECAL_SRC, "T_Decal_OasisWetRim.png"), DECAL_DIR, "T_Decal_OasisWetRim", is_srgb=True)
    _set_clamp(t_wet)
    if not isinstance(t_wet, unreal.Texture2D):
        return None

    mat = create_or_reset_material(MAT_DIR, "M_Decal_OasisWetRim")
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -640, -80)
    sa = tex_sample(mat, t_wet, -360, -140, st_c, tc)
    mat_prop(sa, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    p_fade = scalar_param(mat, "FadeAlpha", 1.0, -80, 140)
    op0 = _mul(mat, sa, const1(mat, 0.86, -140, 20), 40, -20, "A", "")
    op_final = _mul(mat, op0, _sat(mat, p_fade, 100, 140), 220, 20)
    mat_prop(op_final, "", unreal.MaterialProperty.MP_OPACITY)
    mat_prop(const1(mat, 0.36, 220, 200), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.42, 220, 280), "", unreal.MaterialProperty.MP_SPECULAR)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("[G4] Rebuilt M_Decal_OasisWetRim with narrow irregular organic shoreline silt ring.")
    return mat


# ---------------------------------------------------------------------------
# Helper: Resolve centered desert rock StaticMeshes + bounds
# ---------------------------------------------------------------------------
def _load_desert_rock_pool(manifest: dict) -> list[tuple[unreal.StaticMesh, float, float]]:
    """Return list of (StaticMesh, raw_height_cm, min_z_cm) with centered pivots suitable for 0.18..0.38 rubble rocks."""
    bounds_map: dict[str, dict] = {}
    if os.path.isfile(MESH_BOUNDS_PATH):
        with open(MESH_BOUNDS_PATH, "r", encoding="utf-8") as bf:
            bdata = json.load(bf)
        for lst in bdata.get("props", {}).values():
            for item in lst:
                bounds_map[item["path"]] = item

    # First check if any SM_DesertRock_* meshes exist under /Game/Environment/Desert/
    cand_paths: list[str] = []
    for ap in unreal.EditorAssetLibrary.list_assets(DESERT_ROOT, recursive=True, include_folder=False):
        bn = ap.rsplit("/", 1)[-1].split(".")[0]
        if bn.startswith("SM_DesertRock_"):
            cand_paths.append(ap)

    # Prefer centered Namaqualand boulders (02..06_2k: 1.2m..2.5m raw -> 0.18..0.38 scale gives crisp 25..85cm rocks with centered pivot!)
    if not cand_paths:
        for bp in manifest.get("props", {}).get("boulders", []):
            if "boulder_0" in bp.lower():
                cand_paths.append(bp)
    # Fallback to rocks_02_d (the centered rock in namaqualand_rocks_01_2k)
    if not cand_paths:
        for rp in manifest.get("props", {}).get("rocks", []):
            cand_paths.append(rp)

    pool: list[tuple[unreal.StaticMesh, float, float]] = []
    for p in cand_paths:
        sm = unreal.EditorAssetLibrary.load_asset(p)
        if isinstance(sm, unreal.StaticMesh):
            inf = bounds_map.get(p)
            if inf:
                raw_h = float(inf["size_cm"][2])
                min_z = float(inf["min_z_cm"])
            else:
                bb = sm.get_bounding_box()
                raw_h = float(bb.max.z - bb.min.z)
                min_z = float(bb.min.z)
            pool.append((sm, max(raw_h, 20.0), min_z))
    print(f"[G4] Loaded {len(pool)} centered desert rock static meshes for crater rim & oasis shoreline scatter.")
    return pool


def _spawn_decal_sorted(
    eas,
    mat: unreal.MaterialInterface,
    label: str,
    folder: str,
    sampler: TerrainSampler,
    xm: float,
    ym: float,
    yaw: float,
    length_cm: float,
    width_cm: float,
    depth_cm: float = 460.0,
    sort_order: int = 0,
) -> unreal.DecalActor | None:
    zm = sampler.height_m(xm, ym)
    da = eas.spawn_actor_from_class(
        unreal.DecalActor,
        unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0 + 35.0),
        unreal.Rotator(pitch=-90.0, yaw=yaw, roll=0.0),
    )
    if not da:
        return None
    da.set_actor_label(label)
    da.set_folder_path(folder)
    dc = da.get_component_by_class(unreal.DecalComponent)
    if dc:
        dc.set_decal_material(mat)
        dc.set_editor_property("decal_size", unreal.Vector(depth_cm, width_cm * 0.5, length_cm * 0.5))
        dc.set_editor_property("fade_screen_size", 0.0)
        dc.set_editor_property("sort_order", int(sort_order))
    return da


def _spawn_embedded_rock(
    eas,
    rock_entry: tuple[unreal.StaticMesh, float, float],
    label: str,
    folder: str,
    sampler: TerrainSampler,
    xm: float,
    ym: float,
    scale: float,
    yaw: float,
    pitch: float,
    roll: float,
    embed_frac: float = 0.42,
) -> unreal.Actor | None:
    sm, raw_h_cm, min_z_cm = rock_entry
    z_ground_cm = sampler.height_m(xm, ym) * 100.0
    z_cm = z_ground_cm - min_z_cm * scale - raw_h_cm * scale * embed_frac
    act = eas.spawn_actor_from_object(
        sm,
        unreal.Vector(xm * 100.0, ym * 100.0, z_cm),
        unreal.Rotator(pitch=pitch, yaw=yaw, roll=roll),
    )
    if act:
        act.set_actor_label(label)
        act.set_folder_path(folder)
        act.set_actor_scale3d(unreal.Vector(scale, scale, scale * 0.82))
        smc = act.get_component_by_class(unreal.StaticMeshComponent)
        if smc:
            smc.set_editor_property("mobility", unreal.ComponentMobility.STATIC)
            smc.set_editor_property("cast_shadow", True)
            smc.set_editor_property("receives_decals", False)
            smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    return act


# ---------------------------------------------------------------------------
# Main G4 Pass
# ---------------------------------------------------------------------------
def main() -> None:
    print("=== APPLY G4 START ===")
    reimport_g4_craters_and_scorch()
    build_g4_frontline_decals()
    m_wet_rim = build_g4_oasis_wet_rim_material()

    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    layout = load_layout()
    sampler = TerrainSampler(layout)
    with open(IMPORTED_MANIFEST, "r", encoding="utf-8") as f:
        manifest = json.load(f)

    rock_pool = _load_desert_rock_pool(manifest)
    m_crater = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_Decal_Crater")
    m_scorch = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_Decal_Scorch")

    # -----------------------------------------------------------------------
    # STEP 1: DELETE ALL DuneBerm_F4_* (removes sunken rectangular slab & oasis seam!)
    # -----------------------------------------------------------------------
    dune_removed = 0
    for act in list(eas.get_all_level_actors()):
        if act.get_actor_label().startswith("DuneBerm_F4_"):
            eas.destroy_actor(act)
            dune_removed += 1
    print(f"[G4] Step 1: Destroyed {dune_removed} DuneBerm_F4_* actors.")

    # -----------------------------------------------------------------------
    # STEP 2: DELETE clay-saucer CraterRim_* meshes & replace with jagged charred
    #         crater/scorch decals + 5..7 half-embedded dark desert rubble rocks!
    # -----------------------------------------------------------------------
    recorded_craters: list[tuple[str, float, float, float]] = []
    prior_g4_removed = 0
    for act in list(eas.get_all_level_actors()):
        lbl = act.get_actor_label()
        if lbl.startswith("CraterRim_"):
            loc = act.get_actor_location()
            sc = act.get_actor_scale3d()
            avg_sc = max(0.6, min(1.4, (abs(sc.x) + abs(sc.y)) * 0.5))
            recorded_craters.append((lbl, float(loc.x), float(loc.y), float(avg_sc)))
            print(f"  [G4] Recording & destroying clay saucer {lbl} at ({loc.x:.1f}, {loc.y:.1f}, {loc.z:.1f}) scale={avg_sc:.2f}")
            eas.destroy_actor(act)
        elif lbl.startswith(("Decal_PitCrater_", "Decal_G4_Crater_", "Decal_G4_Scorch_", "Rock_G4_Crater_", "Rock_G4_OasisShore_")):
            eas.destroy_actor(act)
            prior_g4_removed += 1

    if not recorded_craters:
        recorded_craters = list(FALLBACK_CRATER_SPOTS)
        print(f"  [G4] No CraterRim_* found (re-run); using {len(recorded_craters)} canonical crater spots.")
    else:
        print(f"[G4] Step 2: Destroyed {len(recorded_craters)} CraterRim_* clay-saucer meshes (cleared {prior_g4_removed} prior decals/rocks).")

    rng = random.Random(4704)
    crater_rocks_spawned = 0
    for idx, (orig_lbl, x_cm, y_cm, avg_sc) in enumerate(recorded_craters):
        xm, ym = x_cm * 0.01, y_cm * 0.01
        suf = orig_lbl.replace("CraterRim_", "")
        # 1 jagged charred M_Decal_Crater (620..820 cm, SortOrder=4)
        crater_sz = rng.uniform(620.0, 820.0) * (0.92 + 0.16 * avg_sc)
        crater_sz = max(620.0, min(820.0, crater_sz))
        if m_crater:
            _spawn_decal_sorted(
                eas, m_crater, f"Decal_G4_Crater_{suf}", "Decals/G4_Craters", sampler,
                xm, ym, rng.uniform(0.0, 360.0), crater_sz, crater_sz, depth_cm=500.0, sort_order=4,
            )
        # 1 overlapping M_Decal_Scorch radial shrapnel starburst (720..920 cm, SortOrder=3)
        scorch_sz = rng.uniform(720.0, 920.0) * (0.94 + 0.12 * avg_sc)
        scorch_sz = max(720.0, min(920.0, scorch_sz))
        if m_scorch:
            _spawn_decal_sorted(
                eas, m_scorch, f"Decal_G4_Scorch_{suf}", "Decals/G4_Craters", sampler,
                xm + rng.uniform(-0.35, 0.35), ym + rng.uniform(-0.35, 0.35),
                rng.uniform(0.0, 360.0), scorch_sz, scorch_sz, depth_cm=500.0, sort_order=3,
            )
        # 5-7 small dark desert rubble rocks scattered organically around crater rim (scale 0.18..0.38)
        if rock_pool:
            n_rocks = rng.randint(5, 7)
            base_ang = rng.uniform(0.0, 2.0 * math.pi)
            for rj in range(n_rocks):
                a = base_ang + (2.0 * math.pi * rj / n_rocks) + rng.uniform(-0.32, 0.32)
                rad_m = (crater_sz * 0.005) * rng.uniform(0.54, 0.92)
                rx = xm + math.cos(a) * rad_m
                ry = ym + math.sin(a) * rad_m
                r_sc = rng.uniform(0.18, 0.38)
                rock_entry = rock_pool[(idx * 7 + rj) % len(rock_pool)]
                if _spawn_embedded_rock(
                    eas, rock_entry, f"Rock_G4_Crater_{suf}_{rj}", "Scatter/G4_CraterRubble", sampler,
                    rx, ry, r_sc, rng.uniform(0.0, 360.0), rng.uniform(-14.0, 14.0), rng.uniform(-14.0, 14.0),
                    embed_frac=0.45,
                ):
                    crater_rocks_spawned += 1
    print(f"[G4] Step 2 complete: Placed {len(recorded_craters)} charred crater+scorch pairs & {crater_rocks_spawned} rim rubble rocks.")

    # -----------------------------------------------------------------------
    # STEP 3: FIX protruding wire/gate fragments outside far-left compound wall
    #         West Wall strip: X in [-17900, -17100], Y in [-400, 2800]
    # -----------------------------------------------------------------------
    match_tokens = ("gate", "fence", "wire", "barricade", "concertina", "hedge")
    west_wall_logged = 0
    west_wall_fixed = 0
    west_wall_destroyed = 0
    for act in list(eas.get_all_level_actors()):
        loc = act.get_actor_location()
        if not (-17900.0 <= loc.x <= -17100.0 and -400.0 <= loc.y <= 2800.0):
            continue
        lbl = act.get_actor_label()
        rot = act.get_actor_rotation()
        west_wall_logged += 1
        try:
            b_orig, b_ext = act.get_actor_bounds(only_colliding_components=False)
            min_x = b_orig.x - b_ext.x
            max_x = b_orig.x + b_ext.x
        except Exception:
            min_x = loc.x
            max_x = loc.x
        print(f"  [G4 WestStrip] {lbl} ({act.get_class().get_name()}) loc=({loc.x:.0f},{loc.y:.0f},{loc.z:.0f}) rot=(P={rot.pitch:.1f},Y={rot.yaw:.1f},R={rot.roll:.1f}) X=[{min_x:.0f},{max_x:.0f}]")

        # Keep main compound straight/corner wall segments untouched
        if lbl.startswith("Kit_C_WallW") or lbl in ("Kit_C_NW", "Kit_C_SW"):
            continue
        lbl_low = lbl.lower()
        if any(tok in lbl_low for tok in match_tokens):
            if "gate" in lbl_low:
                # SM_CompoundWall_Gate has open iron gate leaves extending into local +X (~1.4m).
                # yaw=180 swung them OUTSIDE the West wall (X < -17420)! Rotate to yaw=0 so they swing INSIDE courtyard (+X)!
                if abs(rot.yaw) > 5.0 or min_x < -17460.0:
                    act.set_actor_rotation(unreal.Rotator(pitch=0.0, yaw=0.0, roll=0.0), teleport_physics=True)
                    # Keep pier flush with West wall line X=-17400
                    act.set_actor_location(unreal.Vector(-17400.0, loc.y, loc.z), False, True)
                    west_wall_fixed += 1
                    print(f"  [G4] FIXED {lbl}: rotated yaw {rot.yaw:.1f} -> 0.0 so steel gate leaves swing INWARD (+X) inside courtyard!")
            elif min_x < -17420.0:
                # Protruding perpendicular fence/wire/barricade fragment sticking outside West wall!
                print(f"  [G4] DESTROYING protruding West-wall fragment {lbl} (min_x={min_x:.0f} < -17420)")
                eas.destroy_actor(act)
                west_wall_destroyed += 1
            else:
                # Inside wall line but make sure it is parallel/flush inside
                if abs(loc.x - (-17320.0)) > 20.0 and loc.x < -17320.0:
                    act.set_actor_location(unreal.Vector(-17320.0, loc.y, loc.z), False, True)
                    west_wall_fixed += 1
                    print(f"  [G4] ALIGNED {lbl} flush inside West wall at X=-17320")
    print(f"[G4] Step 3: Inspected {west_wall_logged} West-wall strip actors -> fixed={west_wall_fixed}, destroyed={west_wall_destroyed}.")

    # -----------------------------------------------------------------------
    # STEP 4: Ensure all road/killzone crater & scorch decals use crisp SortOrder & no screen fade
    # -----------------------------------------------------------------------
    upgraded_decals = 0
    for act in eas.get_all_level_actors():
        if not isinstance(act, unreal.DecalActor):
            continue
        lbl = act.get_actor_label()
        if any(k in lbl for k in ("KZ_Crater", "Scorch", "Crater")):
            dc = act.get_component_by_class(unreal.DecalComponent)
            if dc:
                dc.set_editor_property("fade_screen_size", 0.0)
                if "Crater" in lbl and "Scorch" not in lbl:
                    dc.set_editor_property("sort_order", 4)
                    if m_crater:
                        dc.set_decal_material(m_crater)
                elif "Scorch" in lbl:
                    dc.set_editor_property("sort_order", 3)
                    if m_scorch:
                        dc.set_decal_material(m_scorch)
                upgraded_decals += 1
    print(f"[G4] Step 4: Verified crisp materials & SortOrder on {upgraded_decals} crater/scorch decals.")

    # -----------------------------------------------------------------------
    # STEP 5: Position Sector_Compound east border cleanly at X=-12350 cm (12.5m east of East Gate)
    # -----------------------------------------------------------------------
    sec_updated = False
    for act in eas.get_all_level_actors():
        lbl = act.get_actor_label()
        if lbl == "Sector_Compound":
            loc = act.get_actor_location()
            new_loc = unreal.Vector(-15500.0, 1000.0, loc.z)
            new_ext = unreal.Vector(3150.0, 4400.0, 1200.0)
            act.set_actor_location(new_loc, False, True)
            act.set_editor_property("box_extent", new_ext)
            # Also sync any BoxComponent directly in case construction script doesn't re-run headlessly
            for bc in act.get_components_by_class(unreal.BoxComponent):
                bc.set_box_extent(new_ext, True)
            act.modify()
            sec_updated = True
            print(f"[G4] Step 5: Sector_Compound center=(-15500, 1000, {loc.z:.0f}) ext=(3150, 4400, 1200) -> East border X=-12350 cm!")
        elif lbl == "Sector_WadiCrossing":
            loc = act.get_actor_location()
            ext = act.get_editor_property("box_extent")
            print(f"[G4] Step 5 verify: Sector_WadiCrossing center=({loc.x:.0f},{loc.y:.0f}) ext=({ext.x:.0f},{ext.y:.0f}) -> West edge X={loc.x - ext.x:.0f} cm (clean gap to -12350!)")
    if not sec_updated:
        print("WARN: Sector_Compound not found in L_DesertStorm!")

    # -----------------------------------------------------------------------
    # STEP 6: Tighten Decal_F4_OasisWetRim (~14% tighter -> 208x) & scatter 16 shoreline rocks
    # -----------------------------------------------------------------------
    o = layout["oasis"]
    tight_len = float(o["rx"]) * 208.0   # ~14% tighter than F4's 242.0 (hugs waterline tightly!)
    tight_wid = float(o["ry"]) * 208.0
    wet_rim_updated = False
    for act in eas.get_all_level_actors():
        if act.get_actor_label() == "Decal_F4_OasisWetRim":
            dc = act.get_component_by_class(unreal.DecalComponent)
            if dc:
                if m_wet_rim:
                    dc.set_decal_material(m_wet_rim)
                dc.set_editor_property("decal_size", unreal.Vector(600.0, tight_wid * 0.5, tight_len * 0.5))
                dc.set_editor_property("fade_screen_size", 0.0)
                dc.set_editor_property("sort_order", 2)
                wet_rim_updated = True
                print(f"[G4] Step 6: Tightened Decal_F4_OasisWetRim -> ({tight_len:.0f} x {tight_wid:.0f}) cm (~14% tighter).")
            break
    if not wet_rim_updated and m_wet_rim:
        _spawn_decal_sorted(
            eas, m_wet_rim, "Decal_F4_OasisWetRim", "Decals/Oasis", sampler,
            float(o["cx"]), float(o["cy"]), 0.0,
            length_cm=tight_len, width_cm=tight_wid, depth_cm=600.0, sort_order=2,
        )
        print(f"[G4] Step 6: Spawned tightened Decal_F4_OasisWetRim ({tight_len:.0f} x {tight_wid:.0f}) cm.")

    # Scatter 16 small shoreline rocks/boulders right along the wet waterline breaking up water-to-sand transition!
    oasis_rocks_spawned = 0
    if rock_pool:
        rng_o = random.Random(6408)
        n_shore_rocks = 16
        for i in range(n_shore_rocks):
            a = (2.0 * math.pi * i / n_shore_rocks) + rng_o.uniform(-0.14, 0.14)
            # Binary search exact waterline radius where terrain height crosses water_z
            r_lo, r_hi = 0.25, 1.45
            for _ in range(10):
                rm = 0.5 * (r_lo + r_hi)
                px = float(o["cx"]) + math.cos(a) * float(o["rx"]) * rm
                py = float(o["cy"]) + math.sin(a) * float(o["ry"]) * rm
                if sampler.height_m(px, py) < float(o["water_z"]):
                    r_lo = rm
                else:
                    r_hi = rm
            # Place right straddling the wet shoreline (-0.6m into shallows to +1.4m on wet bank)
            sx = float(o["cx"]) + math.cos(a) * float(o["rx"]) * r_hi + math.cos(a) * rng_o.uniform(-0.6, 1.4)
            sy = float(o["cy"]) + math.sin(a) * float(o["ry"]) * r_hi + math.sin(a) * rng_o.uniform(-0.6, 1.4)
            r_sc = rng_o.uniform(0.32, 0.72)
            rock_entry = rock_pool[i % len(rock_pool)]
            if _spawn_embedded_rock(
                eas, rock_entry, f"Rock_G4_OasisShore_{i:02d}", "Scatter/OasisShore", sampler,
                sx, sy, r_sc, rng_o.uniform(0.0, 360.0), rng_o.uniform(-10.0, 10.0), rng_o.uniform(-10.0, 10.0),
                embed_frac=0.42,
            ):
                oasis_rocks_spawned += 1
        print(f"[G4] Step 6: Scattered {oasis_rocks_spawned} shoreline rocks along exact Oasis waterline.")

    # -----------------------------------------------------------------------
    # STEP 7: Re-enforce receives_decals=True ONLY on Terrain_DesertStorm & DirtRoad_*
    #         and False on ALL walls, buildings, rocks, palms, containers, barrels, Hescos, HISMs!
    # -----------------------------------------------------------------------
    disabled_cnt = 0
    enabled_cnt = 0
    for act in eas.get_all_level_actors():
        lbl = act.get_actor_label()
        is_ground = (lbl == "Terrain_DesertStorm") or lbl.startswith("DirtRoad_")
        for c in act.get_components_by_class(unreal.PrimitiveComponent):
            if isinstance(c, (unreal.StaticMeshComponent, unreal.InstancedStaticMeshComponent, unreal.HierarchicalInstancedStaticMeshComponent)):
                try:
                    c.set_editor_property("receives_decals", is_ground)
                    if is_ground:
                        enabled_cnt += 1
                    else:
                        disabled_cnt += 1
                except Exception:
                    pass
    print(f"[G4] Step 7: receives_decals -> True on {enabled_cnt} ground/road comps, False on {disabled_cnt} structure/prop/HISM comps.")

    saved = lvl_sub.save_current_level()
    print(f"[G4] save_current_level() -> {saved}")
    unreal.EditorAssetLibrary.save_directory(DESERT_ROOT, only_if_is_dirty=True, recursive=True)
    print("=== APPLY G4 END ===")


if __name__ == "__main__":
    main()
