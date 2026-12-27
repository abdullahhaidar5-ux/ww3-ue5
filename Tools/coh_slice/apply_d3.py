"""Task D3 level & decal fixes (strictly Content/ + Tools/coh_slice/, NO Source/ edits, NO UBT):
  1. Rebuild M_Decal_Crater, M_Decal_Scorch, M_Decal_TireRuts, M_Decal_WallGrime with
     lifetime=False + ScalarParameter 'FadeAlpha' (default 1.0) — fixes Smoking Gun #1
     where DecalLifetimeOpacity evaluated to 0.0 and hid every crater/rut/scorch decal!
  2. Stamp ragged M_Decal_Crater decals directly inside all 5 SM_DesertCraterRim pits and
     darken M_DesertCraterRim pit interior to charred ash-earth (real ref7 scorched craters).
  3. Darken PackedDirtTint to (0.48, 0.45, 0.39) on M_DesertGround (crisp ref1 courtyard contrast).
  4. Boost warm ground-hugging haze (fog_density=0.027, start_distance=1400, (0.62,0.56,0.46)).
  5. Enlarge Oasis shoreline reed tufts (2.2x) + add extra wet mud decals along waterline.
  6. Widen West Compound East Gate opening (~1.0 m each side -> ~5.6 m clear vehicle passage)
     and print exact East Gate center (X, Y, Z) in cm & meters.
"""
from __future__ import annotations

import json
import math
import os
import sys

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import (
    DESERT_ROOT,
    LEVEL_PATH,
    TerrainSampler,
    const1,
    const3,
    create_or_reset_material,
    load_layout,
    mat_connect,
    mat_expr,
    mat_prop,
    scalar_param,
    tex_sample,
)
from apply_c4 import _lerp, _mul, _sat, _smooth_range, _world_xy_uv, _load_tex, _spawn_decal

TEX_DIR = f"{DESERT_ROOT}/Textures"
DECAL_DIR = f"{DESERT_ROOT}/Decals"
MAT_DIR = f"{DESERT_ROOT}/Materials"


def rebuild_decal_fade_alpha(mat_name: str, tex_stem: str, opacity_mul: float, v_tile: float = 1.0, end_fade: bool = False) -> None:
    ta = _load_tex(f"{DECAL_DIR}/{tex_stem}_A")
    tn = _load_tex(f"{DECAL_DIR}/{tex_stem}_N")
    tr = _load_tex(f"{DECAL_DIR}/{tex_stem}_R")
    mat = create_or_reset_material(MAT_DIR, mat_name)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_n = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    st_m = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -820, -140)
    if abs(v_tile - 1.0) > 0.01:
        tc.set_editor_property("v_tiling", v_tile)
    sa = tex_sample(mat, ta, -460, -240, st_c, tc)
    mat_prop(sa, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    op = _mul(mat, sa, const1(mat, opacity_mul, -340, -10), -180, -80, "A", "")

    if end_fade:
        tcu = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -820, 120)
        mv = mat_expr(mat, unreal.MaterialExpressionComponentMask, -620, 120)
        mv.set_editor_property("r", False); mv.set_editor_property("g", True); mv.set_editor_property("b", False); mv.set_editor_property("a", False)
        mat_connect(tcu, "", mv, "")
        om = mat_expr(mat, unreal.MaterialExpressionOneMinus, -460, 170); mat_connect(mv, "", om, "")
        mn = mat_expr(mat, unreal.MaterialExpressionMin, -320, 130); mat_connect(mv, "", mn, "A"); mat_connect(om, "", mn, "B")
        op = _mul(mat, op, _sat(mat, _mul(mat, mn, const1(mat, 4.5, -320, 230), -180, 130), -40, 130), 80, -20)

    # ScalarParameter FadeAlpha default 1.0 (NEVER DecalLifetimeOpacity which outputs 0 when un-faded!)
    p_fade = scalar_param(mat, "FadeAlpha", 1.0, 80, 160)
    op_final = _mul(mat, op, _sat(mat, p_fade, 200, 160), 320, 20)
    mat_prop(op_final, "", unreal.MaterialProperty.MP_OPACITY)
    if tn:
        mat_prop(tex_sample(mat, tn, -460, 320, st_n, tc), "RGB", unreal.MaterialProperty.MP_NORMAL)
    if tr:
        mat_prop(tex_sample(mat, tr, -460, 540, st_m, tc), "R", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print(f"Rebuilt {mat_name}: opacity={opacity_mul}, FadeAlpha=1.0 (no DecalLifetimeOpacity)")


def rebuild_crater_rim_charred() -> None:
    mat = create_or_reset_material(MAT_DIR, "M_DesertCraterRim")
    ta = _load_tex(f"{DECAL_DIR}/T_Decal_Crater_A")
    tn = _load_tex(f"{DECAL_DIR}/T_Decal_Crater_N")
    t_sand_c = _load_tex(f"{TEX_DIR}/T_SandRipples_Color")
    t_sand_n = _load_tex(f"{TEX_DIR}/T_SandRipples_Normal")
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_n = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -920, -100)
    uv_s = _world_xy_uv(mat, 620.0, 14.0, -1200, -420)
    ts = tex_sample(mat, t_sand_c, -640, -420, st_c, uv_s)
    s_des = mat_expr(mat, unreal.MaterialExpressionDesaturation, -420, -420)
    mat_connect(ts, "RGB", s_des, ""); mat_connect(const1(mat, 0.42, -560, -320), "", s_des, "Fraction")
    sand_col = _mul(mat, s_des, const3(mat, 0.82, 0.78, 0.69, -420, -540), -220, -420)

    # Radial distance from UV center (0.5)
    sub = mat_expr(mat, unreal.MaterialExpressionSubtract, -700, 140)
    mat_connect(tc, "", sub, "A"); mat_connect(const1(mat, 0.5, -880, 210), "", sub, "B")
    dist = mat_expr(mat, unreal.MaterialExpressionLength, -520, 140); mat_connect(sub, "", dist, "")
    rad_fade = mat_expr(mat, unreal.MaterialExpressionOneMinus, -160, 140)
    mat_connect(_smooth_range(mat, dist, 0.16, 0.46, -360, 140), "", rad_fade, "")
    pit_char = mat_expr(mat, unreal.MaterialExpressionOneMinus, -160, 280)
    mat_connect(_smooth_range(mat, dist, 0.08, 0.30, -360, 280), "", pit_char, "")

    sa = tex_sample(mat, ta, -520, -100, st_c, tc)
    w_ash = _mul(mat, sa, rad_fade, 40, 0, "A", "")
    # Dark charred ash-earth interior so craters NEVER look like pale clay bowls!
    base_blend = _lerp(mat, sand_col, sa, w_ash, 180, -180, "", "RGB")
    char_col = const3(mat, 0.085, 0.072, 0.058, 180, -20)
    final_col = _lerp(mat, base_blend, char_col, _mul(mat, pit_char, const1(mat, 0.82, 200, 120), 310, 60), 420, -120)
    mat_prop(final_col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    sn_crater = tex_sample(mat, tn, -520, 420, st_n, tc)
    sn_sand = tex_sample(mat, t_sand_n, -520, 620, st_n, uv_s)
    mat_prop(_lerp(mat, sn_sand, sn_crater, rad_fade, 180, 460, "RGB", "RGB"), "", unreal.MaterialProperty.MP_NORMAL)
    mat_prop(const1(mat, 0.95, 180, 600), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.12, 180, 670), "", unreal.MaterialProperty.MP_SPECULAR)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("Rebuilt M_DesertCraterRim with dark charred ash-earth pit interior.")


def darken_ground_packed_dirt() -> None:
    """Darken PackedDirtTint on M_DesertGround to (0.48, 0.45, 0.39) for crisp ref1 courtyard contrast."""
    mat = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_DesertGround")
    if not isinstance(mat, unreal.Material):
        return
    # Update existing VectorParameter node named PackedDirtTint cleanly via MaterialEditingLibrary or create/scan
    ok = unreal.MaterialEditingLibrary.set_material_expression_vector_parameter_value if hasattr(unreal.MaterialEditingLibrary, "set_material_expression_vector_parameter_value") else None
    found = False
    for expr in unreal.MaterialEditingLibrary.get_material_expressions(mat) if hasattr(unreal.MaterialEditingLibrary, "get_material_expressions") else []:
        if isinstance(expr, unreal.MaterialExpressionVectorParameter) and str(expr.get_editor_property("parameter_name")) == "PackedDirtTint":
            expr.set_editor_property("default_value", unreal.LinearColor(0.48, 0.45, 0.39, 1.0))
            found = True
    if found:
        unreal.MaterialEditingLibrary.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        print("Darkened M_DesertGround PackedDirtTint -> (0.48, 0.45, 0.39)")
    else:
        # Rebuild via apply_c4 with darkened PackedDirtTint!
        import apply_c4
        with open(os.path.join(SCRIPT_DIR, "generated", "imported_manifest.json"), "r", encoding="utf-8") as f:
            manifest = json.load(f)
        # Swap parameter inside apply_c4 directly via monkeypatch of vec_param
        orig_vp = apply_c4.vec_param
        def _vp(m, name, r, g, b, x, y):
            if name == "PackedDirtTint":
                r, g, b = 0.48, 0.45, 0.39
            return orig_vp(m, name, r, g, b, x, y)
        apply_c4.vec_param = _vp
        apply_c4.rebuild_desert_ground(manifest)
        print("Rebuilt M_DesertGround with PackedDirtTint=(0.48, 0.45, 0.39)")


def main() -> None:
    print("=== APPLY D3 START ===")
    rebuild_decal_fade_alpha("M_Decal_Crater", "T_Decal_Crater", opacity_mul=0.88)
    rebuild_decal_fade_alpha("M_Decal_Scorch", "T_Decal_Scorch", opacity_mul=0.72)
    rebuild_decal_fade_alpha("M_Decal_TireRuts", "T_Decal_TireRuts", opacity_mul=0.84, v_tile=2.4, end_fade=True)
    rebuild_decal_fade_alpha("M_Decal_WallGrime", "T_Decal_WallGrime", opacity_mul=0.72)
    rebuild_crater_rim_charred()
    darken_ground_packed_dirt()

    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    layout = load_layout()
    sampler = TerrainSampler(layout)

    # Clear prior D3 decals so re-runs stay idempotent
    for act in list(eas.get_all_level_actors()):
        if act.get_actor_label().startswith(("Decal_PitCrater_", "Decal_D3_OasisMud_")):
            eas.destroy_actor(act)

    # 1. Stamp ragged M_Decal_Crater decals directly inside all 5 SM_DesertCraterRim pits!
    m_crater = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_Decal_Crater")
    if m_crater:
        pits = [
            ("01_Center", -52.0, -18.0, 14.0, 1080.0),
            ("02_CenterEast", 12.0, -6.0, 112.0, 1260.0),
            ("03_Battlefield", 48.0, 10.0, 80.0, 1160.0),
            ("04_MidSouth", 8.0, 24.0, 255.0, 1100.0),
            ("05_MidNorth", -10.0, -34.0, 42.0, 1040.0),
        ]
        for suf, xm, ym, yaw, sz in pits:
            _spawn_decal(eas, m_crater, f"Decal_PitCrater_{suf}", "Decals/Craters", sampler, xm, ym, yaw, sz, sz, depth_cm=500.0)
        print(f"  Stamped {len(pits)} ragged crater decals inside sculpted crater rims.")

    # 2. Boost HeightFog_DesertDust for unmistakable warm ground-hugging desert haze
    for act in eas.get_all_level_actors():
        if act.get_actor_label() == "HeightFog_DesertDust":
            fc = act.get_component_by_class(unreal.ExponentialHeightFogComponent)
            fc.set_editor_property("fog_density", 0.027)
            fc.set_editor_property("fog_height_falloff", 0.055)
            fc.set_editor_property("start_distance", 1400.0)
            fc.set_editor_property("fog_max_opacity", 0.84)
            fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.62, 0.56, 0.46, 1.0))
            print("  Updated HeightFog_DesertDust (density=0.027, start=14m, beige=(0.62,0.56,0.46))")

    # 3. Enlarge Oasis shoreline reed tufts (2.2x height/spread) & add dense wet mud rim decals
    reed_count = 0
    for act in eas.get_all_level_actors():
        if act.get_actor_label().startswith("HISM_C4_ShoreReeds_"):
            hism = act.get_component_by_class(unreal.HierarchicalInstancedStaticMeshComponent)
            if hism:
                n = hism.get_instance_count()
                for i in range(n):
                    xf = hism.get_instance_transform(i, True)
                    s = xf.scale3d
                    xf.scale3d = unreal.Vector(s.x * 1.35, s.y * 1.35, s.z * 2.2)
                    hism.update_instance_transform(i, xf, True, i == n - 1, False)
                reed_count += n
    print(f"  Scaled up {reed_count} oasis shoreline reed tufts (2.2x tall).")

    m_grime = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_Decal_WallGrime")
    if m_grime:
        o = layout["oasis"]
        for i in range(24):
            a = 2.0 * math.pi * i / 24.0
            r_lo, r_hi = 0.25, 1.45
            for _ in range(10):
                rm = 0.5 * (r_lo + r_hi)
                px = o["cx"] + math.cos(a) * o["rx"] * rm
                py = o["cy"] + math.sin(a) * o["ry"] * rm
                if sampler.height_m(px, py) < o["water_z"]:
                    r_lo = rm
                else:
                    r_hi = rm
            sx = o["cx"] + math.cos(a) * o["rx"] * (r_hi + 0.03)
            sy = o["cy"] + math.sin(a) * o["ry"] * (r_hi + 0.03)
            _spawn_decal(eas, m_grime, f"Decal_D3_OasisMud_{i}", "Decals/Oasis", sampler, sx, sy, math.degrees(a) + 90.0, 1250.0, 760.0)
        print("  Placed 24 damp mud decals around exact Oasis waterline.")

    # 4. Widen West Compound East Gate opening (~1.0 m each side -> ~5.6 m clear vehicle passage) & log center
    gate_act = None
    for act in eas.get_all_level_actors():
        lbl = act.get_actor_label()
        if lbl == "Kit_C_GateE":
            gate_act = act
            sc = act.get_actor_scale3d()
            act.set_actor_scale3d(unreal.Vector(1.0, 1.42, 1.15))
        elif lbl == "Kit_C_WallE_1":
            # North flanking wall segment: shift 1.0 m north (if at y=4.1)
            loc = act.get_actor_location()
            if abs(loc.y - 410.0) < 30.0:
                act.set_actor_location(unreal.Vector(loc.x, loc.y - 100.0, loc.z), False, True)
                print(f"  Shifted {lbl} north 1.0m -> y={loc.y - 100.0:.0f}cm")
        elif lbl == "Kit_C_WallE_2":
            # South flanking wall segment: shift 1.0 m south (if at y=18.4)
            loc = act.get_actor_location()
            if abs(loc.y - 1840.0) < 30.0:
                act.set_actor_location(unreal.Vector(loc.x, loc.y + 100.0, loc.z), False, True)
                print(f"  Shifted {lbl} south 1.0m -> y={loc.y + 100.0:.0f}cm")

    if gate_act:
        gl = gate_act.get_actor_location()
        print(f"EAST_GATE_CENTER_CM: ({gl.x:.1f}, {gl.y:.1f}, {gl.z:.1f}) = ({gl.x/100:.2f}m, {gl.y/100:.2f}m, {gl.z/100:.2f}m)")
        print(f"  East Gate Y-scale={gate_act.get_actor_scale3d().y:.2f} (~{4.68 * gate_act.get_actor_scale3d().y:.2f}m wide nominal)")
    else:
        print("WARN: Kit_C_GateE not found!")

    saved = lvl_sub.save_current_level()
    print(f"save_current_level() -> {saved}")
    unreal.EditorAssetLibrary.save_directory(DESERT_ROOT, only_if_is_dirty=True, recursive=True)
    print("=== APPLY D3 END ===")


if __name__ == "__main__":
    main()
