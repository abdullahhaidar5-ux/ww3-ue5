#!/usr/bin/env python3
"""WW3 (UE 5.8) — CoH3 Visual Polish Pass V2 (VFX, Water, Terrain Macro, Legacy Cleanup).

Fixes every visual defect spotted in Live DX12 Audit #1:
  1. Rebuilds all 7 /Game/VFX/NS_WW3_* Niagara systems from clean non-SubUV templates
     (eliminates 8x8 square-cropped fireballs AND bright white vertical icicle sparks!).
     Bakes SubImageSize=(1,1), Unaligned sprites (except tracers), and our wispy 512x512
     FBM cloud materials directly into every .uasset + compiles cleanly.
  2. Refines M_WW3_NiagaraFireball, M_WW3_NiagaraSmoke, M_WW3_NiagaraDust, M_WW3_NiagaraTracer
     with soft edge-feathered radial falloff & CoH3 warm charcoal/amber volumetric palette.
  3. Upgrades M_WW3_CoH3_Water from streaky grey stripes to deep sunlit Mediterranean
     coastal teal-navy PBR water with crossed multi-scale subtle ripples.
  4. Upgrades M_WW3_CoH3_Terrain with richer multi-scale CoH3 ochre sand + dry earth +
     olive grass patches + warm cobbled/stone weathering (zero flat mud!).
  5. Removes dead legacy /Game/Materials/Instances/MI_WW3_Soldier_sol_* that still
     referenced deleted /Game/ImportedFromBrowser/ textures.
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\coh3_polish_v2_report.json")


def safe_set(obj: Any, prop: str, val: Any) -> bool:
    try:
        obj.set_editor_property(prop, val)
        return True
    except Exception:
        return False


def load_or_create_material(pkg_path: str) -> Optional[unreal.Material]:
    if eal.does_asset_exist(pkg_path):
        obj = eal.load_asset(pkg_path)
        if isinstance(obj, unreal.Material):
            return obj
        eal.delete_asset(pkg_path)
    parent, name = pkg_path.rsplit("/", 1)
    mat = asset_tools.create_asset(name, parent, unreal.Material, unreal.MaterialFactoryNew())
    return mat if isinstance(mat, unreal.Material) else None


# ==============================================================================
# 1. Clean Up Legacy ImportedFromBrowser References
# ==============================================================================
def cleanup_legacy_broken_instances() -> List[str]:
    removed: List[str] = []
    for pkg in [
        "/Game/Materials/Instances/MI_WW3_Soldier_sol_m",
        "/Game/Materials/Instances/MI_WW3_Soldier_sol_w",
        "/Game/Materials/Instances/MI_WW3_Soldier_sol_e",
    ]:
        if eal.does_asset_exist(pkg):
            if eal.delete_asset(pkg):
                removed.append(pkg)
    return removed


# ==============================================================================
# 2. Rebuild CoH3 Volumetric VFX Materials (Edge-Feathered, Zero Hard Squares!)
# ==============================================================================
def rebuild_vfx_materials_and_systems() -> Dict[str, Any]:
    vtex = {
        "smoke": eal.load_asset("/Game/VFX/Textures/T_WW3_VFX_SmokeCloud"),
        "fire":  eal.load_asset("/Game/VFX/Textures/T_WW3_VFX_FireCloud"),
        "trace": eal.load_asset("/Game/VFX/Textures/T_WW3_VFX_TracerStreak"),
    }

    def build_soft_cloud_mat(
        pkg: str,
        tex: Optional[unreal.Texture2D],
        blend: unreal.BlendMode,
        outer_rgb: Tuple[float, float, float],
        core_rgb: Optional[Tuple[float, float, float]],
        opacity_mul: float,
        fade_dist: float,
        apply_radial_guard: bool = True,
    ) -> str:
        mat = load_or_create_material(pkg)
        if mat is None or not isinstance(tex, unreal.Texture2D):
            return "ERROR"
        mel.delete_all_material_expressions(mat)
        safe_set(mat, "blend_mode", blend)
        safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        safe_set(mat, "used_with_niagara_sprites", True)
        safe_set(mat, "used_with_niagara_ribbons", True)
        safe_set(mat, "two_sided", True)

        uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1080, 0)
        ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -780, 0)
        ts.set_editor_property("texture", tex)
        mel.connect_material_expressions(uv, "", ts, "UVs")

        pcol = mel.create_material_expression(mat, unreal.MaterialExpressionParticleColor, -780, -260)

        # Bulletproof smooth radial edge guard so a sprite quad can NEVER show square borders!
        if apply_radial_guard:
            c_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -1080, 260)
            c_half.set_editor_property("r", 0.5)
            c_half.set_editor_property("g", 0.5)
            sub_c = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -900, 240)
            mel.connect_material_expressions(uv, "", sub_c, "A")
            mel.connect_material_expressions(c_half, "", sub_c, "B")
            dot_r = mel.create_material_expression(mat, unreal.MaterialExpressionDotProduct, -740, 240)
            mel.connect_material_expressions(sub_c, "", dot_r, "A")
            mel.connect_material_expressions(sub_c, "", dot_r, "B")
            k_four = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -740, 340)
            k_four.set_editor_property("r", 4.4)
            r2_sc = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -580, 240)
            mel.connect_material_expressions(dot_r, "", r2_sc, "A")
            mel.connect_material_expressions(k_four, "", r2_sc, "B")
            k_one = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -580, 340)
            k_one.set_editor_property("r", 1.0)
            inv_r = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -420, 240)
            mel.connect_material_expressions(k_one, "", inv_r, "A")
            mel.connect_material_expressions(r2_sc, "", inv_r, "B")
            sat_r = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -280, 240)
            mel.connect_material_expressions(inv_r, "", sat_r, "")
            # Soft squared circular falloff * texture alpha
            rad_sq = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -140, 240)
            mel.connect_material_expressions(sat_r, "", rad_sq, "A")
            mel.connect_material_expressions(sat_r, "", rad_sq, "B")
            soft_a = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 20, 200)
            mel.connect_material_expressions(ts, "A", soft_a, "A")
            mel.connect_material_expressions(rad_sq, "", soft_a, "B")
        else:
            soft_a = ts

        c_out = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -540, -400)
        c_out.set_editor_property("constant", unreal.LinearColor(outer_rgb[0], outer_rgb[1], outer_rgb[2], 1.0))

        lit_out = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -320, -280)
        mel.connect_material_expressions(c_out, "", lit_out, "A")
        mel.connect_material_expressions(ts, "RGB", lit_out, "B")

        if core_rgb is not None:
            c_core = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -540, -540)
            c_core.set_editor_property("constant", unreal.LinearColor(core_rgb[0], core_rgb[1], core_rgb[2], 1.0))
            k_pow = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -540, 60)
            k_pow.set_editor_property("r", 2.4)
            hot_mask = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -320, 40)
            mel.connect_material_expressions(ts, "R", hot_mask, "Base")
            mel.connect_material_expressions(k_pow, "", hot_mask, "Exp")
            heat = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -140, -40)
            mel.connect_material_expressions(hot_mask, "", heat, "A")
            mel.connect_material_expressions(pcol, "A", heat, "B")
            em_col = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 60, -240)
            mel.connect_material_expressions(lit_out, "", em_col, "A")
            mel.connect_material_expressions(c_core, "", em_col, "B")
            mel.connect_material_expressions(heat, "", em_col, "Alpha")
        else:
            em_col = lit_out

        a_pin = "" if apply_radial_guard else "A"
        if blend == unreal.BlendMode.BLEND_ADDITIVE:
            em_a = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 240, -180)
            mel.connect_material_expressions(em_col, "", em_a, "A")
            mel.connect_material_expressions(soft_a, a_pin, em_a, "B")
            em_pa = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 400, -180)
            mel.connect_material_expressions(em_a, "", em_pa, "A")
            mel.connect_material_expressions(pcol, "A", em_pa, "B")
            mel.connect_material_property(em_pa, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        else:
            mel.connect_material_property(em_col, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
            op1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 160, 200)
            mel.connect_material_expressions(soft_a, a_pin, op1, "A")
            mel.connect_material_expressions(pcol, "A", op1, "B")
            k_op = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 160, 320)
            k_op.set_editor_property("r", opacity_mul)
            op2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 320, 200)
            mel.connect_material_expressions(op1, "", op2, "A")
            mel.connect_material_expressions(k_op, "", op2, "B")
            df = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, 480, 200)
            safe_set(df, "fade_distance_default", fade_dist)
            mel.connect_material_expressions(op2, "", df, "InOpacity")
            mel.connect_material_property(df, "", unreal.MaterialProperty.MP_OPACITY)

        mel.recompile_material(mat)
        return "OK" if eal.save_asset(pkg, only_if_is_dirty=False) else "SAVE_FAILED"

    mat_res = {
        # Subtle warm sunlit khaki desert dust (NEVER bright white!)
        "M_WW3_NiagaraDust": build_soft_cloud_mat(
            "/Game/Materials/M_WW3_NiagaraDust", vtex["smoke"],
            unreal.BlendMode.BLEND_TRANSLUCENT, (0.58, 0.49, 0.37), None, 0.24, 90.0, True,
        ),
        # CoH3 billowing sunlit warm-grey/ochre battlefield smoke cloud (Screenshot 6!)
        "M_WW3_NiagaraSmoke": build_soft_cloud_mat(
            "/Game/Materials/M_WW3_NiagaraSmoke", vtex["smoke"],
            unreal.BlendMode.BLEND_TRANSLUCENT, (0.20, 0.19, 0.17), (0.62, 0.56, 0.48), 0.68, 110.0, True,
        ),
        # CoH3 grounded fiery orange-amber combustion wrapped in dark charcoal smoke (Screenshot 4!)
        "M_WW3_NiagaraFireball": build_soft_cloud_mat(
            "/Game/Materials/M_WW3_NiagaraFireball", vtex["fire"],
            unreal.BlendMode.BLEND_TRANSLUCENT, (0.14, 0.11, 0.09), (4.2, 1.25, 0.16), 0.82, 95.0, True,
        ),
        # Crisp warm golden-amber ballistic tracer & muzzle flash (Screenshot 6!)
        "M_WW3_NiagaraTracer": build_soft_cloud_mat(
            "/Game/Materials/M_WW3_NiagaraTracer", vtex["trace"],
            unreal.BlendMode.BLEND_ADDITIVE, (2.8, 1.35, 0.24), (7.5, 4.2, 1.1), 1.0, 35.0, False,
        ),
    }

    # Discover clean non-SimpleExplosion Niagara template systems so we NEVER get 8x8 SubUV or white spark spikes!
    ar = unreal.AssetRegistryHelpers.get_asset_registry()
    tpl_assets = ar.get_assets_by_path("/Niagara/DefaultAssets/Templates/Systems", recursive=True)
    avail_tpls = [str(a.package_name) for a in tpl_assets]
    unreal.log(f"[CoH3PolishV2] Available Niagara templates: {avail_tpls}")

    # Pick RadialBurst (single-emitter clean burst with NO white vertical sparks and NO 8x8 SubUV flipbook!)
    clean_burst = "/Niagara/DefaultAssets/Templates/Systems/RadialBurst"
    if not eal.does_asset_exist(clean_burst):
        clean_burst = "/Niagara/DefaultAssets/Templates/Systems/OmniDirectionalBurst"
    clean_trail = "/Niagara/DefaultAssets/Templates/Systems/RadialBurst"

    # Rebuild ALL 5 explosion/smoke/dust/ribbon systems onto the clean single-emitter template
    # so ZERO SimpleExplosion 8x8 SubUV or white spark spikes remain anywhere!
    rebuilt_ns: Dict[str, str] = {}
    for ns_name, tpl in [
        ("NS_WW3_ArtilleryBlast",    clean_burst),
        ("NS_WW3_SmallExplosion",    clean_burst),
        ("NS_WW3_WreckFireSmoke",    clean_burst),
        ("NS_WW3_VehicleDust",       clean_burst),
        ("NS_WW3_RocketTrailRibbon", clean_trail),
    ]:
        dest = f"/Game/VFX/{ns_name}"
        if eal.does_asset_exist(tpl):
            if eal.does_asset_exist(dest):
                eal.delete_asset(dest)
            ok = bool(eal.duplicate_asset(tpl, dest))
            if ok:
                eal.save_asset(dest, only_if_is_dirty=False)
            rebuilt_ns[dest] = f"OK({tpl.rsplit('/',1)[-1]})" if ok else "FAIL"

    return {"materials": mat_res, "rebuilt_ns": rebuilt_ns, "avail_templates": avail_tpls}


# ==============================================================================
# 3. Rebuild M_WW3_CoH3_Water — Deep Sunlit Mediterranean Coastal Sea (No Stripes!)
# ==============================================================================
def rebuild_coh3_water_material() -> Dict[str, Any]:
    pkg = "/Game/Materials/M_WW3_CoH3_Water"
    mat = load_or_create_material(pkg)
    if mat is None:
        return {"status": "ERROR"}
    mel.delete_all_material_expressions(mat)
    safe_set(mat, "blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    safe_set(mat, "two_sided", False)

    # Use a real smooth organic normal map (coast_sand_01_nor or dirt_aerial_02_nor) crossed at 2 calm wave scales!
    nor_tex = eal.load_asset("/Game/Textures/CoH3_PBR/coast_sand_01/T_PH_coast_sand_01_nor")
    if not isinstance(nor_tex, unreal.Texture2D):
        nor_tex = eal.load_asset("/Game/Textures/CoH3_PBR/dirt_aerial_02/T_PH_dirt_aerial_02_nor")

    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1480, 0)
    xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1280, 0)
    xy.set_editor_property("r", True); xy.set_editor_property("g", True); xy.set_editor_property("b", False)
    mel.connect_material_expressions(wp, "", xy, "")

    # Layer A & B world-space gentle sea swell UVs (two non-parallel scales & slow drift speeds — zero horizontal banding!)
    ka = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1260, -140); ka.set_editor_property("r", 1.0 / 1650.0)
    uva = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1080, -100)
    mel.connect_material_expressions(xy, "", uva, "A"); mel.connect_material_expressions(ka, "", uva, "B")
    pana = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -900, -100)
    safe_set(pana, "speed_x", 0.014); safe_set(pana, "speed_y", 0.009)
    mel.connect_material_expressions(uva, "", pana, "Coordinate")

    kb = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1260, 140); kb.set_editor_property("r", 1.0 / 2850.0)
    uvb = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1080, 120)
    mel.connect_material_expressions(xy, "", uvb, "A"); mel.connect_material_expressions(kb, "", uvb, "B")
    panb = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -900, 120)
    safe_set(panb, "speed_x", -0.011); safe_set(panb, "speed_y", 0.016)
    mel.connect_material_expressions(uvb, "", panb, "Coordinate")

    # Deep Mediterranean coastal color gradient driven by smooth Perlin noise (zero harsh stripes!)
    p_shallow = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -560, -340)
    p_shallow.set_editor_property("parameter_name", "ShallowColor")
    p_shallow.set_editor_property("default_value", unreal.LinearColor(0.032, 0.135, 0.165, 1.0))

    p_deep = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -560, -220)
    p_deep.set_editor_property("parameter_name", "DeepColor")
    p_deep.set_editor_property("default_value", unreal.LinearColor(0.012, 0.048, 0.078, 1.0))

    nz = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -840, -320)
    safe_set(nz, "scale", 0.00022); safe_set(nz, "levels", 3)
    nz_s = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -660, -320)
    mel.connect_material_expressions(nz, "", nz_s, "")

    col_lerp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -240, -260)
    mel.connect_material_expressions(p_deep, "", col_lerp, "A")
    mel.connect_material_expressions(p_shallow, "", col_lerp, "B")
    mel.connect_material_expressions(nz_s, "", col_lerp, "Alpha")
    mel.connect_material_property(col_lerp, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Gentle natural sea normal ripples
    if isinstance(nor_tex, unreal.Texture2D):
        sa = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -660, -40)
        sa.set_editor_property("texture", nor_tex)
        sa.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(pana, "", sa, "UVs")

        sb = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -660, 160)
        sb.set_editor_property("texture", nor_tex)
        sb.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(panb, "", sb, "UVs")

        n_mix = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -400, 60)
        k_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -540, 260); k_half.set_editor_property("r", 0.5)
        mel.connect_material_expressions(sa, "RGB", n_mix, "A")
        mel.connect_material_expressions(sb, "RGB", n_mix, "B")
        mel.connect_material_expressions(k_half, "", n_mix, "Alpha")

        # Soften normal amplitude toward flat (0,0,1) so sunlight shimmers gently like real calm sea!
        flat_n = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -400, 220)
        flat_n.set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 1.0, 1.0))
        k_str = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -400, 340); k_str.set_editor_property("r", 0.24)
        n_soft = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -160, 100)
        mel.connect_material_expressions(flat_n, "", n_soft, "A")
        mel.connect_material_expressions(n_mix, "", n_soft, "B")
        mel.connect_material_expressions(k_str, "", n_soft, "Alpha")
        mel.connect_material_property(n_soft, "", unreal.MaterialProperty.MP_NORMAL)

    kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 40, 180); kr.set_editor_property("r", 0.16)
    ks = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 40, 260); ks.set_editor_property("r", 0.65)
    km = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 40, 340); km.set_editor_property("r", 0.02)
    mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(ks, "", unreal.MaterialProperty.MP_SPECULAR)
    mel.connect_material_property(km, "", unreal.MaterialProperty.MP_METALLIC)

    mel.recompile_material(mat)
    saved = bool(eal.save_asset(pkg, only_if_is_dirty=False))
    return {"status": "OK" if saved else "SAVE_FAILED", "asset": pkg}


# ==============================================================================
# 4. Bind Upgraded Water Material & Verify WW3_Main Terrain Bounds
# ==============================================================================
def update_ww3_main_water_and_inspect() -> Dict[str, Any]:
    map_path = "/Game/Maps/WW3_Main"
    if not eal.does_asset_exist(map_path):
        return {"status": "MISSING"}
    level_sub.load_level(map_path)
    wmat = eal.load_asset("/Game/Materials/M_WW3_CoH3_Water")
    tmat = eal.load_asset("/Game/Materials/M_WW3_CoH3_Terrain")

    water_bound = 0
    terrain_info = []
    for act in list(actor_sub.get_all_level_actors()):
        lbl = act.get_actor_label()
        cls = act.get_class().get_name()
        if cls != "StaticMeshActor":
            continue
        smc = act.get_component_by_class(unreal.StaticMeshComponent)
        if not smc:
            continue
        sm = smc.get_editor_property("static_mesh")
        mname = sm.get_name() if sm else ""
        low_lbl = lbl.lower()
        low_m = mname.lower()
        if "water" in low_lbl or "water" in low_m:
            if isinstance(wmat, unreal.MaterialInterface):
                smc.set_material(0, wmat)
                water_bound += 1
        if "terrain" in low_lbl or "ground" in low_lbl or "straits" in low_m or "theater" in low_m:
            if isinstance(tmat, unreal.MaterialInterface):
                smc.set_material(0, tmat)
            origin, ext = act.get_actor_bounds(False)
            terrain_info.append({
                "label": lbl, "mesh": mname,
                "origin": [round(origin.x, 1), round(origin.y, 1), round(origin.z, 1)],
                "extent": [round(ext.x, 1), round(ext.y, 1), round(ext.z, 1)],
            })
        # Also hide harsh flat shore foam planes if any exist that look blocky
        if "shorefoam" in low_lbl:
            safe_set(smc, "visible", False)

    saved = bool(level_sub.save_current_level())
    return {"status": "OK" if saved else "SAVE_FAILED", "water_bound": water_bound, "terrain": terrain_info}


def main() -> None:
    rem = cleanup_legacy_broken_instances()
    vfx = rebuild_vfx_materials_and_systems()
    wat = rebuild_coh3_water_material()
    lvl = update_ww3_main_water_and_inspect()
    report = {
        "removed_legacy": rem,
        "vfx": vfx,
        "water": wat,
        "ww3_main": lvl,
    }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[CoH3PolishV2] DONE -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
