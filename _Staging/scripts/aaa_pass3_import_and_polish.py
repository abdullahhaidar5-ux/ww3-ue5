r"""
WW3 UE 5.8 AAA Graphics Pass 3: Articulated Soldier Import, Shader Overhaul & Battlefield Enrichment
Executes headlessly via UnrealEditor-Cmd.exe:
  1. Imports all 24 articulated rifle-carrying soldier GLBs (sol_m, sol_w, sol_e x idle/run0..5/crouch)
     into canonical /Game/Assets/Soldiers/{name}/StaticMeshes/{name}_{pose}, binds crisp camo MIs
     (slot 0 -> M_WW3_MasterPBR with 768x768 soldier diffuse) and dark matte gunmetal PBR
     (slot 1 -> M_WW3_Gunmetal), enables Nanite with used_with_nanite=True (ZERO warnings!),
     and writes verified asset paths to C:\WW3_Build\_Staging\Logs\articulated_soldiers_paths.json.
  2. Rebuilds M_WW3_CoH3_TacticalRing as a razor-crisp CoH3 hairline tactical ring (R in [0.455..0.488])
     with 4-quadrant compass notches/ticks, muted translucent alpha (*0.56), zero neon bloom,
     preserving Color parameter and used_with_instanced_static_meshes=True.
  3. Upgrades M_WW3_CoH3_Concrete (lower-edge weathering grime + NormalStrength=1.35 + Roughness 0.78..0.92)
     and M_WW3_CoH3_Terrain (high-frequency WorldPosition.xy/420 desert pebble/sand-ripple micro-normal
     layer + richer desert tonal variation, preserving all biome parameters & safe VertexColor splatting).
  4. Enriches WW3_Main.umap strictly outside navigation lanes & bridges (4 war-torn m_t55 wreck hulks with
     M_WW3_CoH3_Wreck, 8 tactical sandbag/barrel/ammo/jerrycan checkpoints, 12 coastal ph_boulder_01
     clusters, 14 upgraded tree2 desert palms & tree4 olive trees, SkyAtmosphere Mie=0.0085 & sun light shafts).
  5. Polishes L_MainMenu.umap (swaps diorama soldiers sol_w_pose/sol_m_pose -> rifle-carrying sol_w_idle/sol_m_idle,
     tunes SkyAtmosphere Mie=0.0085 & enables subtle sun light shafts).
"""
import json
import math
import sys
from pathlib import Path
import unreal

ROOT = Path(r"C:\WW3_Build")
GLB_DIR = ROOT / "_Staging" / "Converted" / "ArticulatedSoldiers"
PATHS_JSON = ROOT / "_Staging" / "Logs" / "articulated_soldiers_paths.json"
REPORT_JSON = ROOT / "_Staging" / "Logs" / "aaa_pass3_report.json"

sys.path.insert(0, str(ROOT / "_Staging" / "scripts"))
from phase3_build_terrain_mesh import sample_terrain, strait_center_x, ROAD_SEGS, dist_to_segment

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)

SOLDIERS = ["sol_m", "sol_w", "sol_e"]
POSES = ["idle", "run0", "run1", "run2", "run3", "run4", "run5", "crouch"]


def load_safe(pkg: str):
    return eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None


def safe_set(obj, prop: str, val):
    try:
        obj.set_editor_property(prop, val)
        return True
    except Exception as e:
        unreal.log_warning(f"[Pass3] Could not set {prop} on {obj.get_name()}: {e}")
        return False


def get_or_reset_material(name: str, folder: str = "/Game/Materials"):
    pkg = f"{folder}/{name}"
    if eal.does_asset_exist(pkg):
        mat = eal.load_asset(pkg)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    return mat, pkg


def get_or_create_mi(name: str, parent_mat, folder: str = "/Game/Materials/Instances"):
    pkg = f"{folder}/{name}"
    if eal.does_asset_exist(pkg):
        mi = eal.load_asset(pkg)
    else:
        mi = asset_tools.create_asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent_mat)
    return mi, pkg


# ==============================================================================
# 1. BUILD SOLDIER & RIFLE GUNMETAL MATERIALS + IMPORT 24 ARTICULATED SOLDIERS
# ==============================================================================
def build_rifle_gunmetal_material():
    """Dedicated matte anodized dark gunmetal PBR material (0.09, 0.095, 0.10), Metallic=0.65, Roughness=0.42."""
    mat, pkg = get_or_reset_material("M_WW3_Gunmetal")
    t_grime_d = load_safe("/Game/Textures/CoH3/T_military_grime_D")
    t_grime_n = load_safe("/Game/Textures/CoH3/T_military_grime_N")

    c_gun = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -680, -240)
    c_gun.set_editor_property("constant", unreal.LinearColor(0.09, 0.095, 0.10, 1.0))

    if t_grime_d:
        uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1040, -60)
        uv.set_editor_property("u_tiling", 3.0)
        uv.set_editor_property("v_tiling", 3.0)
        sg = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -820, -60)
        sg.set_editor_property("texture", t_grime_d)
        mel.connect_material_expressions(uv, "", sg, "UVs")

        # Subtle brushed-wear modulation [0.85 .. 1.12]
        k_s = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -640, 40)
        k_s.set_editor_property("r", 0.27)
        k_b = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -500, 40)
        k_b.set_editor_property("r", 0.85)
        m1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -560, -60)
        mel.connect_material_expressions(sg, "R", m1, "A")
        mel.connect_material_expressions(k_s, "", m1, "B")
        a1 = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -420, -60)
        mel.connect_material_expressions(m1, "", a1, "A")
        mel.connect_material_expressions(k_b, "", a1, "B")

        mcol = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -220, -180)
        mel.connect_material_expressions(c_gun, "", mcol, "A")
        mel.connect_material_expressions(a1, "", mcol, "B")
        mel.connect_material_property(mcol, "", unreal.MaterialProperty.MP_BASE_COLOR)
    else:
        mel.connect_material_property(c_gun, "", unreal.MaterialProperty.MP_BASE_COLOR)

    if t_grime_n:
        uvn = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -820, 260)
        uvn.set_editor_property("u_tiling", 4.0)
        uvn.set_editor_property("v_tiling", 4.0)
        sn = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -620, 260)
        sn.set_editor_property("texture", t_grime_n)
        sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uvn, "", sn, "UVs")
        # Gentle metal micro-grain normal (0.28 blend with flat normal)
        c_flat = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -620, 440)
        c_flat.set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 1.0, 1.0))
        k_nb = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -460, 440)
        k_nb.set_editor_property("r", 0.25)
        ln = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -320, 300)
        mel.connect_material_expressions(c_flat, "", ln, "A")
        mel.connect_material_expressions(sn, "RGB", ln, "B")
        mel.connect_material_expressions(k_nb, "", ln, "Alpha")
        nn = mel.create_material_expression(mat, unreal.MaterialExpressionNormalize, -140, 300)
        mel.connect_material_expressions(ln, "", nn, "")
        mel.connect_material_property(nn, "", unreal.MaterialProperty.MP_NORMAL)

    km = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -220, 20)
    km.set_editor_property("r", 0.65)
    mel.connect_material_property(km, "", unreal.MaterialProperty.MP_METALLIC)

    kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -220, 100)
    kr.set_editor_property("r", 0.42)
    mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)

    ks = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -220, 180)
    ks.set_editor_property("r", 0.55)
    mel.connect_material_property(ks, "", unreal.MaterialProperty.MP_SPECULAR)

    for flag in ("used_with_nanite", "used_with_instanced_static_meshes"):
        safe_set(mat, flag, True)

    mel.recompile_material(mat)
    eal.save_asset(pkg)
    unreal.log(f"[Pass3] Built dark matte gunmetal PBR material: {pkg}")
    return mat


def build_soldier_camo_mis():
    """Creates crisp M_WW3_MasterPBR MaterialInstances for sol_m, sol_w, sol_e (Nanite + FactionColor ready!)."""
    master = load_safe("/Game/Materials/M_WW3_MasterPBR")
    assert master is not None, "Missing /Game/Materials/M_WW3_MasterPBR"
    safe_set(master, "used_with_nanite", True)
    safe_set(master, "used_with_instanced_static_meshes", True)
    mel.recompile_material(master)
    eal.save_asset("/Game/Materials/M_WW3_MasterPBR")

    t_grime_n = load_safe("/Game/Textures/CoH3/T_military_grime_N")
    t_grime_r = load_safe("/Game/Textures/CoH3/T_military_grime_R")

    mis = {}
    for sname in SOLDIERS:
        tex_candidates = [
            f"/Game/ImportedFromBrowser/Models/{sname}/{sname}/Textures/{sname}_texture_0",
            f"/Game/ImportedFromBrowser/Models/{sname}_pose/{sname}_pose/Textures/{sname}_pose_texture_0",
        ]
        camo_tex = None
        for tc in tex_candidates:
            camo_tex = load_safe(tc)
            if camo_tex:
                break

        mi, pkg = get_or_create_mi(f"MI_WW3_Soldier_{sname}", master)
        if camo_tex:
            mel.set_material_instance_texture_parameter_value(mi, "BaseColorTex", camo_tex)
        if t_grime_n:
            mel.set_material_instance_texture_parameter_value(mi, "NormalTex", t_grime_n)
        if t_grime_r:
            mel.set_material_instance_texture_parameter_value(mi, "RoughnessMetallicTex", t_grime_r)

        mel.set_material_instance_vector_parameter_value(mi, "TintColor", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
        mel.set_material_instance_scalar_parameter_value(mi, "BrightnessBoost", 1.15)
        mel.set_material_instance_scalar_parameter_value(mi, "GrimeIntensity", 0.10)
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMin", 0.78)
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMax", 0.94)
        mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", 0.04)
        mel.set_material_instance_scalar_parameter_value(mi, "FactionTintStrength", 0.0)
        mel.update_material_instance(mi)
        eal.save_asset(pkg)
        mis[sname] = (mi, pkg, camo_tex.get_path_name() if camo_tex else "NONE")
        unreal.log(f"[Pass3] Built soldier camo MI: {pkg} (tex={mis[sname][2]})")
    return mis


def import_all_articulated_soldiers(gunmetal_mat, soldier_mis):
    """Imports all 24 articulated soldier GLBs into canonical /Game/Assets/Soldiers/{name}/StaticMeshes/{name}_{pose}."""
    staging_root = "/Game/Assets/Soldiers/_StagingImport"
    if eal.does_directory_exist(staging_root):
        eal.delete_directory(staging_root)

    tasks = []
    for sname in SOLDIERS:
        for pose in POSES:
            stem = f"{sname}_{pose}"
            glb_path = GLB_DIR / f"{stem}.glb"
            assert glb_path.exists(), f"Missing baked soldier GLB: {glb_path}"
            t = unreal.AssetImportTask()
            t.filename = str(glb_path)
            t.destination_path = f"{staging_root}/{sname}/{stem}"
            t.destination_name = stem
            t.replace_existing = True
            t.automated = True
            t.save = False
            tasks.append(t)

    unreal.log(f"[Pass3] Importing {len(tasks)} articulated rifle-carrying soldier GLBs via UE 5.8 Interchange...")
    asset_tools.import_asset_tasks(tasks)

    bake_meta_path = GLB_DIR / "articulated_soldiers_bake_meta.json"
    bake_meta = json.loads(bake_meta_path.read_text(encoding="utf-8")) if bake_meta_path.exists() else {}

    verified = {}
    for sname in SOLDIERS:
        verified[sname] = {}
        camo_mi = soldier_mis[sname][0]
        for pose in POSES:
            stem = f"{sname}_{pose}"
            src_dir = f"{staging_root}/{sname}/{stem}"
            target_pkg = f"/Game/Assets/Soldiers/{sname}/StaticMeshes/{stem}"

            # Locate imported StaticMesh inside staging folder
            imported_sm_pkg = None
            if eal.does_directory_exist(src_dir):
                for a in eal.list_assets(src_dir, recursive=True, include_folder=False):
                    pkg = a.split(".")[0]
                    obj = eal.load_asset(pkg)
                    if isinstance(obj, unreal.StaticMesh):
                        imported_sm_pkg = pkg
                        break

            assert imported_sm_pkg is not None, f"Failed to locate imported StaticMesh for {stem} under {src_dir}"

            # Duplicate cleanly to exact canonical path (zero redirectors, zero duplicate Interchange materials!)
            if eal.does_asset_exist(target_pkg):
                eal.delete_asset(target_pkg)
            ok_dup = eal.duplicate_asset(imported_sm_pkg, target_pkg)
            assert ok_dup and eal.does_asset_exist(target_pkg), f"Failed to publish canonical StaticMesh {target_pkg}"

            sm = eal.load_asset(target_pkg)
            # Bind Slot 0 = crisp soldier camo MI, Slot 1 = dark matte gunmetal PBR rifle!
            num_slots = len(sm.static_materials)
            sm.set_material(0, camo_mi)
            if num_slots >= 2:
                sm.set_material(1, gunmetal_mat)

            # Enable Nanite cleanly (both M_WW3_MasterPBR & M_WW3_Gunmetal have used_with_nanite=True!)
            try:
                ns = sm.get_editor_property("nanite_settings")
                ns.enabled = True
                sm.set_editor_property("nanite_settings", ns)
            except Exception as e:
                unreal.log_warning(f"[Pass3] Nanite warn on {stem}: {e}")

            eal.save_asset(target_pkg)

            # Verify on disk & gather exact metrics
            disk_file = ROOT / "Content" / "Assets" / "Soldiers" / sname / "StaticMeshes" / f"{stem}.uasset"
            assert disk_file.exists(), f"Missing saved .uasset on disk: {disk_file}"

            bb = sm.get_bounding_box()
            sz = bb.max - bb.min
            nv = sm_sub.get_number_verts(sm, 0)
            bm = bake_meta.get(sname, {}).get(pose, {})
            nt = int(bm.get("tris_soldier", 0)) + int(bm.get("tris_rifle", 0))
            slot_names = [str(m.material_interface.get_name()) if m.material_interface else "NONE" for m in sm.static_materials]

            verified[sname][pose] = {
                "asset_path": target_pkg,
                "uasset_disk": str(disk_file),
                "size_uu": [round(float(sz.x), 1), round(float(sz.y), 1), round(float(sz.z), 1)],
                "min_z_uu": round(float(bb.min.z), 2),
                "max_z_uu": round(float(bb.max.z), 2),
                "verts": int(nv),
                "tris": int(nt),
                "material_slots": slot_names,
            }
            unreal.log(
                f"[Pass3 Soldier] {stem:14s} -> {target_pkg} | size=({sz.x:.1f},{sz.y:.1f},{sz.z:.1f}) UU "
                f"minZ={bb.min.z:.1f} | mats={slot_names}"
            )

    # Purge temporary Interchange staging directory so /Game/Assets/Soldiers stays spotless!
    if eal.does_directory_exist(staging_root):
        eal.delete_directory(staging_root)

    PATHS_JSON.parent.mkdir(parents=True, exist_ok=True)
    PATHS_JSON.write_text(json.dumps(verified, indent=2), encoding="utf-8")
    unreal.log(f"[Pass3] Saved verified 24-mesh manifest -> {PATHS_JSON}")
    return verified


# ==============================================================================
# 2. AAA UPGRADE: M_WW3_CoH3_TacticalRing (Razor-Crisp CoH3 Hairline + 4-Quadrant Compass)
# ==============================================================================
def upgrade_tactical_ring_material():
    mat, pkg = get_or_reset_material("M_WW3_CoH3_TacticalRing")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    safe_set(mat, "two_sided", True)
    safe_set(mat, "used_with_instanced_static_meshes", True)

    # UV centered at (0.5, 0.5): dxy = UV - (0.5, 0.5)
    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1620, 0)
    c_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -1620, 140)
    c_half.set_editor_property("r", 0.5)
    c_half.set_editor_property("g", 0.5)

    dxy = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -1380, 40)
    mel.connect_material_expressions(uv, "", dxy, "A")
    mel.connect_material_expressions(c_half, "", dxy, "B")

    # Radius r = Distance(UV, (0.5, 0.5))
    rad = mel.create_material_expression(mat, unreal.MaterialExpressionDistance, -1140, -140)
    mel.connect_material_expressions(uv, "", rad, "A")
    mel.connect_material_expressions(c_half, "", rad, "B")

    # Crisp hairline main ring: R in [0.455 .. 0.488] -> center 0.4715, half-width 0.0165
    k_rmid = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1140, -20)
    k_rmid.set_editor_property("r", 0.4715)
    sub_r = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -940, -120)
    mel.connect_material_expressions(rad, "", sub_r, "A")
    mel.connect_material_expressions(k_rmid, "", sub_r, "B")
    abs_r = mel.create_material_expression(mat, unreal.MaterialExpressionAbs, -780, -120)
    mel.connect_material_expressions(sub_r, "", abs_r, "")

    k_hw = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -780, -20)
    k_hw.set_editor_property("r", 0.0165)
    diff_hw = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -620, -100)
    mel.connect_material_expressions(k_hw, "", diff_hw, "A")
    mel.connect_material_expressions(abs_r, "", diff_hw, "B")

    k_sharp = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -620, 0)
    k_sharp.set_editor_property("r", 150.0)
    mul_ring = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -460, -100)
    mel.connect_material_expressions(diff_hw, "", mul_ring, "A")
    mel.connect_material_expressions(k_sharp, "", mul_ring, "B")
    ring_band = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -300, -100)
    mel.connect_material_expressions(mul_ring, "", ring_band, "")

    # Exact algebraic 4-quadrant compass notches without Atan2:
    # abs(sin(2*theta)) = abs(2 * dx * dy) / (dx^2 + dy^2 + 1e-5) -> 0 at N/E/S/W, 1 at diagonals!
    dx = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1180, 220)
    dx.set_editor_property("r", True); dx.set_editor_property("g", False); dx.set_editor_property("b", False); dx.set_editor_property("a", False)
    mel.connect_material_expressions(dxy, "", dx, "")

    dy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1180, 320)
    dy.set_editor_property("r", False); dy.set_editor_property("g", True); dy.set_editor_property("b", False); dy.set_editor_property("a", False)
    mel.connect_material_expressions(dxy, "", dy, "")

    mul_xy = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -980, 240)
    mel.connect_material_expressions(dx, "", mul_xy, "A")
    mel.connect_material_expressions(dy, "", mul_xy, "B")
    k_2 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -980, 340)
    k_2.set_editor_property("r", 2.0)
    mul_2xy = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -820, 240)
    mel.connect_material_expressions(mul_xy, "", mul_2xy, "A")
    mel.connect_material_expressions(k_2, "", mul_2xy, "B")
    abs_2xy = mel.create_material_expression(mat, unreal.MaterialExpressionAbs, -680, 240)
    mel.connect_material_expressions(mul_2xy, "", abs_2xy, "")

    r2 = mel.create_material_expression(mat, unreal.MaterialExpressionDotProduct, -980, 440)
    mel.connect_material_expressions(dxy, "", r2, "A")
    mel.connect_material_expressions(dxy, "", r2, "B")
    k_eps = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -980, 540)
    k_eps.set_editor_property("r", 0.0001)
    r2_safe = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -820, 440)
    mel.connect_material_expressions(r2, "", r2_safe, "A")
    mel.connect_material_expressions(k_eps, "", r2_safe, "B")

    abs_sin2t = mel.create_material_expression(mat, unreal.MaterialExpressionDivide, -540, 300)
    mel.connect_material_expressions(abs_2xy, "", abs_sin2t, "A")
    mel.connect_material_expressions(r2_safe, "", abs_sin2t, "B")

    # Crisp 4-quadrant compass gaps at cardinal axes (N/E/S/W): smooth step above 0.075
    k_gap = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -540, 420)
    k_gap.set_editor_property("r", 0.075)
    sub_gap = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -400, 300)
    mel.connect_material_expressions(abs_sin2t, "", sub_gap, "A")
    mel.connect_material_expressions(k_gap, "", sub_gap, "B")
    k_gs = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -400, 420)
    k_gs.set_editor_property("r", 22.0)
    mul_gap = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -260, 300)
    mel.connect_material_expressions(sub_gap, "", mul_gap, "A")
    mel.connect_material_expressions(k_gs, "", mul_gap, "B")
    quad_arcs = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -120, 300)
    mel.connect_material_expressions(mul_gap, "", quad_arcs, "")

    # Modulate ring smoothly (subtle 0.22 hairline bridge in gaps -> 1.0 on quadrant arcs!)
    k_min_arc = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -120, 420)
    k_min_arc.set_editor_property("r", 0.22)
    k_one = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -120, 500)
    k_one.set_editor_property("r", 1.0)
    lerp_quad = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 40, 280)
    mel.connect_material_expressions(k_min_arc, "", lerp_quad, "A")
    mel.connect_material_expressions(k_one, "", lerp_quad, "B")
    mel.connect_material_expressions(quad_arcs, "", lerp_quad, "Alpha")

    ring_quad = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 140, 20)
    mel.connect_material_expressions(ring_band, "", ring_quad, "A")
    mel.connect_material_expressions(lerp_quad, "", ring_quad, "B")

    # Subtle 4-cardinal inner tactical ticks (R in [0.422 .. 0.452] where abs_sin2t < 0.055)
    k_tmid = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -940, 620)
    k_tmid.set_editor_property("r", 0.437)
    sub_tr = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -780, 580)
    mel.connect_material_expressions(rad, "", sub_tr, "A")
    mel.connect_material_expressions(k_tmid, "", sub_tr, "B")
    abs_tr = mel.create_material_expression(mat, unreal.MaterialExpressionAbs, -640, 580)
    mel.connect_material_expressions(sub_tr, "", abs_tr, "")
    k_thw = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -640, 680)
    k_thw.set_editor_property("r", 0.015)
    sub_thw = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -500, 600)
    mel.connect_material_expressions(k_thw, "", sub_thw, "A")
    mel.connect_material_expressions(abs_tr, "", sub_thw, "B")
    k_ts = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -500, 700)
    k_ts.set_editor_property("r", 140.0)
    mul_tr = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -360, 600)
    mel.connect_material_expressions(sub_thw, "", mul_tr, "A")
    mel.connect_material_expressions(k_ts, "", mul_tr, "B")
    tick_rad = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -220, 600)
    mel.connect_material_expressions(mul_tr, "", tick_rad, "")

    k_tang = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 740)
    k_tang.set_editor_property("r", 0.052)
    sub_ta = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -220, 720)
    mel.connect_material_expressions(k_tang, "", sub_ta, "A")
    mel.connect_material_expressions(abs_sin2t, "", sub_ta, "B")
    k_tas = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -220, 820)
    k_tas.set_editor_property("r", 30.0)
    mul_ta = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -80, 720)
    mel.connect_material_expressions(sub_ta, "", mul_ta, "A")
    mel.connect_material_expressions(k_tas, "", mul_ta, "B")
    tick_ang = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, 60, 720)
    mel.connect_material_expressions(mul_ta, "", tick_ang, "")

    tick_mask = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 180, 620)
    mel.connect_material_expressions(tick_rad, "", tick_mask, "A")
    mel.connect_material_expressions(tick_ang, "", tick_mask, "B")

    # Combined hairline + cardinal ticks mask
    comb_mask = mel.create_material_expression(mat, unreal.MaterialExpressionMax, 300, 140)
    mel.connect_material_expressions(ring_quad, "", comb_mask, "A")
    mel.connect_material_expressions(tick_mask, "", comb_mask, "B")

    # Color VectorParameter (keep exact parameter name "Color"!)
    col_p = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, 40, -300)
    col_p.set_editor_property("parameter_name", "Color")
    col_p.set_editor_property("default_value", unreal.LinearColor(0.24, 0.92, 0.42, 0.85))

    # Muted translucent alpha (* 0.56) & clean un-bloomed emissive (* 0.88 -> ZERO blinding neon!)
    k_alpha = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 300, 260)
    k_alpha.set_editor_property("r", 0.56)
    mul_a1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 440, 160)
    mel.connect_material_expressions(comb_mask, "", mul_a1, "A")
    mel.connect_material_expressions(k_alpha, "", mul_a1, "B")

    mul_op = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 580, 120)
    mel.connect_material_expressions(mul_a1, "", mul_op, "A")
    mel.connect_material_expressions(col_p, "A", mul_op, "B")

    k_em = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 300, -180)
    k_em.set_editor_property("r", 0.88)
    mul_em = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 460, -240)
    mel.connect_material_expressions(col_p, "RGB", mul_em, "A")
    mel.connect_material_expressions(k_em, "", mul_em, "B")

    mel.connect_material_property(mul_em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(mul_op, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat)
    eal.save_asset(pkg)
    unreal.log(f"[Pass3] Rebuilt razor-crisp hairline CoH3 M_WW3_CoH3_TacticalRing (R=[0.455..0.488], 4-quadrant ticks, alpha*0.56).")
    return mat


# ==============================================================================
# 3. AAA UPGRADE: M_WW3_CoH3_Concrete & M_WW3_CoH3_Terrain
# ==============================================================================
def upgrade_concrete_material():
    """World-aligned weathered concrete with lower-edge grime darkening, NormalStrength=1.35, Roughness 0.78..0.92."""
    mat, pkg = get_or_reset_material("M_WW3_CoH3_Concrete")
    t_conc_d = load_safe("/Game/Textures/CoH3/T_concrete_wall_D")
    t_conc_n = load_safe("/Game/Textures/CoH3/T_concrete_wall_N")
    t_conc_r = load_safe("/Game/Textures/CoH3/T_concrete_wall_R")

    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1680, 0)
    wx = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1440, -120)
    wx.set_editor_property("r", True); wx.set_editor_property("g", False); wx.set_editor_property("b", False); wx.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wx, "")

    wy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1440, 0)
    wy.set_editor_property("r", False); wy.set_editor_property("g", True); wy.set_editor_property("b", False); wy.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wy, "")

    wz = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1440, 120)
    wz.set_editor_property("r", False); wz.set_editor_property("g", False); wz.set_editor_property("b", True); wz.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wz, "")

    add_u = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -1240, -60)
    mel.connect_material_expressions(wx, "", add_u, "A")
    mel.connect_material_expressions(wy, "", add_u, "B")

    k_35 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1240, 200)
    k_35.set_editor_property("r", 0.35)
    m_wy = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1100, 60)
    mel.connect_material_expressions(wy, "", m_wy, "A")
    mel.connect_material_expressions(k_35, "", m_wy, "B")

    add_v = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -940, 100)
    mel.connect_material_expressions(wz, "", add_v, "A")
    mel.connect_material_expressions(m_wy, "", add_v, "B")

    app_uv = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -780, 20)
    mel.connect_material_expressions(add_u, "", app_uv, "A")
    mel.connect_material_expressions(add_v, "", app_uv, "B")

    k_inv = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -780, 140)
    k_inv.set_editor_property("r", 1.0 / 320.0)
    uv_wa = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -620, 20)
    mel.connect_material_expressions(app_uv, "", uv_wa, "A")
    mel.connect_material_expressions(k_inv, "", uv_wa, "B")

    # Lower-edge concrete grime weathering (darkens base of curbs, parapets & piers near ground/waterline!)
    k_zoff = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1240, -340)
    k_zoff.set_editor_property("r", 35.0)
    add_z = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -1060, -320)
    mel.connect_material_expressions(wz, "", add_z, "A")
    mel.connect_material_expressions(k_zoff, "", add_z, "B")

    k_zspan = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1060, -220)
    k_zspan.set_editor_property("r", 150.0)
    div_z = mel.create_material_expression(mat, unreal.MaterialExpressionDivide, -900, -300)
    mel.connect_material_expressions(add_z, "", div_z, "A")
    mel.connect_material_expressions(k_zspan, "", div_z, "B")
    sat_z = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -740, -300)
    mel.connect_material_expressions(div_z, "", sat_z, "")

    k_gdark = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -740, -400)
    k_gdark.set_editor_property("r", 0.66)
    k_gone = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -740, -480)
    k_gone.set_editor_property("r", 1.0)
    lerp_edge = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -560, -360)
    mel.connect_material_expressions(k_gdark, "", lerp_edge, "A")
    mel.connect_material_expressions(k_gone, "", lerp_edge, "B")
    mel.connect_material_expressions(sat_z, "", lerp_edge, "Alpha")

    # World-space weathering blotch noise (subtle concrete stain breakup)
    w_noise = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -740, -180)
    w_noise.set_editor_property("scale", 0.0042)
    w_noise.set_editor_property("levels", 3)
    w_noise.set_editor_property("output_min", 0.78)
    w_noise.set_editor_property("output_max", 1.04)

    mul_weath = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -400, -280)
    mel.connect_material_expressions(lerp_edge, "", mul_weath, "A")
    mel.connect_material_expressions(w_noise, "", mul_weath, "B")

    if t_conc_d:
        sd = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -420, -120)
        sd.set_editor_property("texture", t_conc_d)
        mel.connect_material_expressions(uv_wa, "", sd, "UVs")
        c_tint = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -420, -460)
        c_tint.set_editor_property("constant", unreal.LinearColor(0.60, 0.57, 0.52, 1.0))
        mc1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, -180)
        mel.connect_material_expressions(sd, "RGB", mc1, "A")
        mel.connect_material_expressions(c_tint, "", mc1, "B")
        mc2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -40, -180)
        mel.connect_material_expressions(mc1, "", mc2, "A")
        mel.connect_material_expressions(mul_weath, "", mc2, "B")
        mel.connect_material_property(mc2, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Stronger T_concrete_wall_N relief (NormalStrength = 1.35)
    if t_conc_n:
        sn = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -420, 120)
        sn.set_editor_property("texture", t_conc_n)
        sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv_wa, "", sn, "UVs")

        n_rg = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -240, 80)
        n_rg.set_editor_property("r", True); n_rg.set_editor_property("g", True); n_rg.set_editor_property("b", False); n_rg.set_editor_property("a", False)
        mel.connect_material_expressions(sn, "RGB", n_rg, "")

        n_b = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -240, 180)
        n_b.set_editor_property("r", False); n_b.set_editor_property("g", False); n_b.set_editor_property("b", True); n_b.set_editor_property("a", False)
        mel.connect_material_expressions(sn, "RGB", n_b, "")

        k_nstr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -240, 260)
        k_nstr.set_editor_property("r", 1.35)
        mul_rg = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -80, 80)
        mel.connect_material_expressions(n_rg, "", mul_rg, "A")
        mel.connect_material_expressions(k_nstr, "", mul_rg, "B")

        app_n = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, 60, 120)
        mel.connect_material_expressions(mul_rg, "", app_n, "A")
        mel.connect_material_expressions(n_b, "", app_n, "B")

        norm_n = mel.create_material_expression(mat, unreal.MaterialExpressionNormalize, 200, 120)
        mel.connect_material_expressions(app_n, "", norm_n, "")
        mel.connect_material_property(norm_n, "", unreal.MaterialProperty.MP_NORMAL)

    # Roughness 0.78 .. 0.92
    if t_conc_r:
        sr = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -420, 380)
        sr.set_editor_property("texture", t_conc_r)
        sr.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
        mel.connect_material_expressions(uv_wa, "", sr, "UVs")
        k_rmin = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -420, 540)
        k_rmin.set_editor_property("r", 0.78)
        k_rmax = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -420, 620)
        k_rmax.set_editor_property("r", 0.92)
        lr = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -140, 420)
        mel.connect_material_expressions(k_rmin, "", lr, "A")
        mel.connect_material_expressions(k_rmax, "", lr, "B")
        mel.connect_material_expressions(sr, "R", lr, "Alpha")
        mel.connect_material_property(lr, "", unreal.MaterialProperty.MP_ROUGHNESS)
    else:
        kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -140, 420)
        kr.set_editor_property("r", 0.86)
        mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)

    k_sp = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -140, 560)
    k_sp.set_editor_property("r", 0.24)
    mel.connect_material_property(k_sp, "", unreal.MaterialProperty.MP_SPECULAR)

    for flag in ("used_with_nanite", "used_with_instanced_static_meshes"):
        safe_set(mat, flag, True)

    mel.recompile_material(mat)
    eal.save_asset(pkg)
    unreal.log("[Pass3] Upgraded M_WW3_CoH3_Concrete (lower-edge weathering grime, NormalStrength=1.35, Roughness=0.78..0.92).")
    return mat


def upgrade_terrain_material():
    """
    Upgrades M_WW3_CoH3_Terrain with:
      - High-frequency desert pebble/sand-ripple micro-normal layer (WorldPosition.xy / 420) blended cleanly into normals
      - Richer desert tonal variation (sun-baked ochre vs dusty silt mid-scale wind variation)
      - Preserves GroundTint/SecondaryTint/SnowBlend, safe VertexColor splatting, steep cliff strata, Nanite!
    """
    mat, pkg = get_or_reset_material("M_WW3_CoH3_Terrain")

    t_sand_d = load_safe("/Game/Textures/CoH3/T_desert_sand_D")
    t_sand_n = load_safe("/Game/Textures/CoH3/T_desert_sand_N")
    t_earth_d = load_safe("/Game/Textures/CoH3/T_dry_earth_D")
    t_earth_n = load_safe("/Game/Textures/CoH3/T_dry_earth_N")
    t_asph_d = load_safe("/Game/Textures/CoH3/T_asphalt_road_D")
    t_asph_n = load_safe("/Game/Textures/CoH3/T_asphalt_road_N")
    t_rub_d = load_safe("/Game/Textures/CoH3/T_ww3_rubble_D") or t_earth_d
    t_rub_n = load_safe("/Game/Textures/CoH3/T_ww3_rubble_N") or t_earth_n
    t_cliff_d = load_safe("/Game/Textures/CoH3/T_concrete_wall_D") or t_rub_d
    t_cliff_n = load_safe("/Game/Textures/CoH3/T_concrete_wall_N") or t_rub_n

    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -2200, -100)
    wp_xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1960, -180)
    wp_xy.set_editor_property("r", True); wp_xy.set_editor_property("g", True); wp_xy.set_editor_property("b", False); wp_xy.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_xy, "")

    wp_x = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1960, 420)
    wp_x.set_editor_property("r", True); wp_x.set_editor_property("g", False); wp_x.set_editor_property("b", False); wp_x.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_x, "")

    wp_y = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1960, 500)
    wp_y.set_editor_property("r", False); wp_y.set_editor_property("g", True); wp_y.set_editor_property("b", False); wp_y.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_y, "")

    wp_z = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1960, 580)
    wp_z.set_editor_property("r", False); wp_z.set_editor_property("g", False); wp_z.set_editor_property("b", True); wp_z.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_z, "")

    def make_wp_uv(scale_val, x, y):
        k = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, x - 160, y + 60)
        k.set_editor_property("r", scale_val)
        m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, x, y)
        mel.connect_material_expressions(wp_xy, "", m, "A")
        mel.connect_material_expressions(k, "", m, "B")
        return m

    uv_micro = make_wp_uv(1.0 / 680.0, -1680, -360)
    uv_pebble = make_wp_uv(1.0 / 420.0, -1680, -560)  # NEW Pass 3 fine desert pebble/sand-ripple layer!
    uv_macro = make_wp_uv(1.0 / 14000.0, -1680, -160)
    uv_road = make_wp_uv(1.0 / 520.0, -1680, 40)

    # Triplanar-style cliff UV
    add_xy = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -1720, 450)
    mel.connect_material_expressions(wp_x, "", add_xy, "A")
    mel.connect_material_expressions(wp_y, "", add_xy, "B")
    k_cu = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1720, 530)
    k_cu.set_editor_property("r", 1.0 / 460.0)
    m_cu = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1560, 450)
    mel.connect_material_expressions(add_xy, "", m_cu, "A")
    mel.connect_material_expressions(k_cu, "", m_cu, "B")
    k_cv = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1720, 650)
    k_cv.set_editor_property("r", 1.0 / 280.0)
    m_cv = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1560, 580)
    mel.connect_material_expressions(wp_z, "", m_cv, "A")
    mel.connect_material_expressions(k_cv, "", m_cv, "B")
    uv_cliff = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -1400, 500)
    mel.connect_material_expressions(m_cu, "", uv_cliff, "A")
    mel.connect_material_expressions(m_cv, "", uv_cliff, "B")

    # Branchless VertexColor safety mask (protects uncolored white planes from full asphalt/wet splat)
    vcol = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -1900, 820)
    m_rg = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1700, 820)
    mel.connect_material_expressions(vcol, "R", m_rg, "A")
    mel.connect_material_expressions(vcol, "G", m_rg, "B")
    m_rgb = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1540, 820)
    mel.connect_material_expressions(m_rg, "", m_rgb, "A")
    mel.connect_material_expressions(vcol, "B", m_rgb, "B")

    k_95 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1540, 920)
    k_95.set_editor_property("r", 0.95)
    sub_v = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -1380, 820)
    mel.connect_material_expressions(k_95, "", sub_v, "A")
    mel.connect_material_expressions(m_rgb, "", sub_v, "B")
    k_20 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1380, 920)
    k_20.set_editor_property("r", 20.0)
    mul_v = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1240, 820)
    mel.connect_material_expressions(sub_v, "", mul_v, "A")
    mel.connect_material_expressions(k_20, "", mul_v, "B")
    vc_valid = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -1100, 820)
    mel.connect_material_expressions(mul_v, "", vc_valid, "")

    def safe_vc(ch_name, ypos):
        m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -940, ypos)
        mel.connect_material_expressions(vcol, ch_name, m, "A")
        mel.connect_material_expressions(vc_valid, "", m, "B")
        return m

    vc_r = safe_vc("R", 720)
    vc_g = safe_vc("G", 820)
    vc_b = safe_vc("B", 920)
    vc_a = safe_vc("A", 1020)

    # Macro & mid-scale world-space noise for rich organic desert tonal variation!
    noise_mac = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1380, 240)
    noise_mac.set_editor_property("scale", 0.00024)
    noise_mac.set_editor_property("levels", 4)
    noise_mac.set_editor_property("output_min", 0.0)
    noise_mac.set_editor_property("output_max", 1.0)

    noise_tone = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1380, -760)
    noise_tone.set_editor_property("scale", 0.0011)
    noise_tone.set_editor_property("levels", 3)
    noise_tone.set_editor_property("output_min", 0.0)
    noise_tone.set_editor_property("output_max", 1.0)

    def sample_2d(tex, uv_expr, x, y, normal=False):
        n = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, x, y)
        if tex:
            n.set_editor_property("texture", tex)
        if normal:
            n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv_expr, "", n, "UVs")
        return n

    s_sand = sample_2d(t_sand_d, uv_micro, -1260, -520)
    s_earth = sample_2d(t_earth_d, uv_micro, -1260, -300)
    s_macro = sample_2d(t_earth_d, uv_macro, -1260, -80)
    s_asph = sample_2d(t_asph_d, uv_road, -1260, 140)
    s_rub = sample_2d(t_rub_d, uv_micro, -1260, 360)
    s_cliff = sample_2d(t_cliff_d, uv_cliff, -1260, 560)

    # Dynamic biome parameters (exact names for C++ ApplyMapThemeTint!)
    p_ground_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1020, -680)
    p_ground_tint.set_editor_property("parameter_name", "GroundTint")
    p_ground_tint.set_editor_property("default_value", unreal.LinearColor(0.57, 0.49, 0.36, 1.0))

    p_sec_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1020, -480)
    p_sec_tint.set_editor_property("parameter_name", "SecondaryTint")
    p_sec_tint.set_editor_property("default_value", unreal.LinearColor(0.41, 0.35, 0.25, 1.0))

    p_snow = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -460, -600)
    p_snow.set_editor_property("parameter_name", "SnowBlend")
    p_snow.set_editor_property("default_value", 0.0)

    mul_sand = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -940, -500)
    mel.connect_material_expressions(s_sand, "RGB", mul_sand, "A")
    mel.connect_material_expressions(p_ground_tint, "", mul_sand, "B")

    mul_earth = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -940, -280)
    mel.connect_material_expressions(s_earth, "RGB", mul_earth, "A")
    mel.connect_material_expressions(p_sec_tint, "", mul_earth, "B")

    add_dirt = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -940, 20)
    mel.connect_material_expressions(vc_r, "", add_dirt, "A")
    mel.connect_material_expressions(noise_mac, "", add_dirt, "B")
    k_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -940, 120)
    k_half.set_editor_property("r", 0.54)
    mul_da = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -780, 40)
    mel.connect_material_expressions(add_dirt, "", mul_da, "A")
    mel.connect_material_expressions(k_half, "", mul_da, "B")
    clamp_da = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -660, 40)
    mel.connect_material_expressions(mul_da, "", clamp_da, "")

    lerp_sd = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -720, -380)
    mel.connect_material_expressions(mul_sand, "", lerp_sd, "A")
    mel.connect_material_expressions(mul_earth, "", lerp_sd, "B")
    mel.connect_material_expressions(clamp_da, "", lerp_sd, "Alpha")

    # Richer mid-scale desert tonal variation (warm ochre dunes <-> cool dusty silt!)
    c_tone_a = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -1100, -880)
    c_tone_a.set_editor_property("constant", unreal.LinearColor(0.86, 0.85, 0.81, 1.0))
    c_tone_b = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -1100, -760)
    c_tone_b.set_editor_property("constant", unreal.LinearColor(1.09, 1.03, 0.92, 1.0))
    lerp_tone = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -860, -820)
    mel.connect_material_expressions(c_tone_a, "", lerp_tone, "A")
    mel.connect_material_expressions(c_tone_b, "", lerp_tone, "B")
    mel.connect_material_expressions(noise_tone, "", lerp_tone, "Alpha")

    mul_sd_tone = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -580, -420)
    mel.connect_material_expressions(lerp_sd, "", mul_sd_tone, "A")
    mel.connect_material_expressions(lerp_tone, "", mul_sd_tone, "B")

    # Macro world-aligned tonal variation (140m patches)
    k_mstr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -720, -160)
    k_mstr.set_editor_property("r", 0.34)
    mul_mac_col = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -720, -80)
    mel.connect_material_expressions(s_macro, "RGB", mul_mac_col, "A")
    mel.connect_material_expressions(p_sec_tint, "", mul_mac_col, "B")

    lerp_mac = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -460, -320)
    mel.connect_material_expressions(mul_sd_tone, "", lerp_mac, "A")
    mel.connect_material_expressions(mul_mac_col, "", lerp_mac, "B")
    mel.connect_material_expressions(k_mstr, "", lerp_mac, "Alpha")

    # Rubble layer (safe VertexColor.A)
    lerp_rub = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -340, -240)
    mel.connect_material_expressions(lerp_mac, "", lerp_rub, "A")
    mel.connect_material_expressions(s_rub, "RGB", lerp_rub, "B")
    mel.connect_material_expressions(vc_a, "", lerp_rub, "Alpha")

    # Steep-slope Rocky Cliff blending
    vn_ws = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1040, 1180)
    vn_z = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -860, 1180)
    vn_z.set_editor_property("r", False); vn_z.set_editor_property("g", False); vn_z.set_editor_property("b", True); vn_z.set_editor_property("a", False)
    mel.connect_material_expressions(vn_ws, "", vn_z, "")

    k_c72 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -860, 1270)
    k_c72.set_editor_property("r", 0.72)
    sub_cz = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -700, 1180)
    mel.connect_material_expressions(vn_z, "", sub_cz, "A")
    mel.connect_material_expressions(k_c72, "", sub_cz, "B")
    k_c5 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -700, 1270)
    k_c5.set_editor_property("r", 5.0)
    mul_cz = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -560, 1180)
    mel.connect_material_expressions(sub_cz, "", mul_cz, "A")
    mel.connect_material_expressions(k_c5, "", mul_cz, "B")
    sat_cz = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -440, 1180)
    mel.connect_material_expressions(mul_cz, "", sat_cz, "")
    cliff_mask = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -300, 1180)
    mel.connect_material_expressions(sat_cz, "", cliff_mask, "")

    c_cliff_tint = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -820, 560)
    c_cliff_tint.set_editor_property("constant", unreal.LinearColor(0.46, 0.41, 0.33, 1.0))
    mul_cliff = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -600, 520)
    mel.connect_material_expressions(s_cliff, "RGB", mul_cliff, "A")
    mel.connect_material_expressions(c_cliff_tint, "", mul_cliff, "B")

    lerp_cliff = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -220, -180)
    mel.connect_material_expressions(lerp_rub, "", lerp_cliff, "A")
    mel.connect_material_expressions(mul_cliff, "", lerp_cliff, "B")
    mel.connect_material_expressions(cliff_mask, "", lerp_cliff, "Alpha")

    # Cracked Asphalt Roads (safe VertexColor.G)
    k_asph_d = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -580, 180)
    k_asph_d.set_editor_property("r", 0.56)
    mul_asph = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -420, 160)
    mel.connect_material_expressions(s_asph, "RGB", mul_asph, "A")
    mel.connect_material_expressions(k_asph_d, "", mul_asph, "B")

    lerp_road = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -100, -140)
    mel.connect_material_expressions(lerp_cliff, "", lerp_road, "A")
    mel.connect_material_expressions(mul_asph, "", lerp_road, "B")
    mel.connect_material_expressions(vc_g, "", lerp_road, "Alpha")

    # Wet Coastal Shoreline darkening (safe VertexColor.B)
    k_wet_dark = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -360, 320)
    k_wet_dark.set_editor_property("constant", unreal.LinearColor(0.38, 0.35, 0.30, 1.0))
    mul_wet = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, 220)
    mel.connect_material_expressions(lerp_road, "", mul_wet, "A")
    mel.connect_material_expressions(k_wet_dark, "", mul_wet, "B")

    lerp_wet = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 20, -100)
    mel.connect_material_expressions(lerp_road, "", lerp_wet, "A")
    mel.connect_material_expressions(mul_wet, "", lerp_wet, "B")
    mel.connect_material_expressions(vc_b, "", lerp_wet, "Alpha")

    # Snow biome blend
    k_snow_col = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -180, -480)
    k_snow_col.set_editor_property("constant", unreal.LinearColor(0.38, 0.41, 0.44, 1.0))
    lerp_snow = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 140, -160)
    mel.connect_material_expressions(lerp_wet, "", lerp_snow, "A")
    mel.connect_material_expressions(k_snow_col, "", lerp_snow, "B")
    mel.connect_material_expressions(p_snow, "", lerp_snow, "Alpha")

    clamp_col = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, 280, -160)
    clamp_col.set_editor_property("min_default", 0.025)
    clamp_col.set_editor_property("max_default", 0.44)
    mel.connect_material_expressions(lerp_snow, "", clamp_col, "")
    mel.connect_material_property(clamp_col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Multi-layer Normals + HIGH-FREQUENCY DESERT PEBBLE / SAND-RIPPLE MICRO-NORMAL LAYER (WP.xy / 420)!
    n_sand = sample_2d(t_sand_n, uv_micro, -1260, 1380, normal=True)
    n_pebble = sample_2d(t_sand_n, uv_pebble, -1260, 1540, normal=True)  # fine sand ripples & pebbles!
    n_earth = sample_2d(t_earth_n, uv_micro, -1260, 1720, normal=True)
    n_rub = sample_2d(t_rub_n, uv_micro, -1260, 1900, normal=True)
    n_cliff = sample_2d(t_cliff_n, uv_cliff, -1260, 2080, normal=True)
    n_asph = sample_2d(t_asph_n, uv_road, -1260, 2260, normal=True)

    # Blend macro sand normal with fine WorldPosition.xy/420 pebble/ripple micro-normal (crisp close-up relief!)
    k_peb_w = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -960, 1520)
    k_peb_w.set_editor_property("r", 0.44)
    ln_sand_det = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -800, 1440)
    mel.connect_material_expressions(n_sand, "RGB", ln_sand_det, "A")
    mel.connect_material_expressions(n_pebble, "RGB", ln_sand_det, "B")
    mel.connect_material_expressions(k_peb_w, "", ln_sand_det, "Alpha")

    ln1 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -620, 1520)
    mel.connect_material_expressions(ln_sand_det, "", ln1, "A")
    mel.connect_material_expressions(n_earth, "RGB", ln1, "B")
    mel.connect_material_expressions(clamp_da, "", ln1, "Alpha")

    ln2 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -440, 1640)
    mel.connect_material_expressions(ln1, "", ln2, "A")
    mel.connect_material_expressions(n_rub, "RGB", ln2, "B")
    mel.connect_material_expressions(vc_a, "", ln2, "Alpha")

    ln3 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -260, 1760)
    mel.connect_material_expressions(ln2, "", ln3, "A")
    mel.connect_material_expressions(n_cliff, "RGB", ln3, "B")
    mel.connect_material_expressions(cliff_mask, "", ln3, "Alpha")

    ln4 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -80, 1880)
    mel.connect_material_expressions(ln3, "", ln4, "A")
    mel.connect_material_expressions(n_asph, "RGB", ln4, "B")
    mel.connect_material_expressions(vc_g, "", ln4, "Alpha")

    # Gentle micro-detail blend across entire dry ground + normalize for razor-sharp close-up relief!
    k_micro_all = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -80, 2020)
    k_micro_all.set_editor_property("r", 0.24)
    ln5 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 100, 1880)
    mel.connect_material_expressions(ln4, "", ln5, "A")
    mel.connect_material_expressions(n_pebble, "RGB", ln5, "B")
    mel.connect_material_expressions(k_micro_all, "", ln5, "Alpha")

    n_final = mel.create_material_expression(mat, unreal.MaterialExpressionNormalize, 260, 1880)
    mel.connect_material_expressions(ln5, "", n_final, "")
    mel.connect_material_property(n_final, "", unreal.MaterialProperty.MP_NORMAL)

    # Roughness: 0.90 dry ground -> 0.30 wet coastal shore
    k_rdry = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 480)
    k_rdry.set_editor_property("r", 0.90)
    k_rwet = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 560)
    k_rwet.set_editor_property("r", 0.30)
    lerp_r = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -80, 500)
    mel.connect_material_expressions(k_rdry, "", lerp_r, "A")
    mel.connect_material_expressions(k_rwet, "", lerp_r, "B")
    mel.connect_material_expressions(vc_b, "", lerp_r, "Alpha")
    mel.connect_material_property(lerp_r, "", unreal.MaterialProperty.MP_ROUGHNESS)

    k_spec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 100, 520)
    k_spec.set_editor_property("r", 0.22)
    mel.connect_material_property(k_spec, "", unreal.MaterialProperty.MP_SPECULAR)

    safe_set(mat, "used_with_nanite", True)
    mel.recompile_material(mat)
    eal.save_asset(pkg)
    unreal.log("[Pass3] Upgraded M_WW3_CoH3_Terrain (WorldPosition.xy/420 desert pebble/ripple micro-normals + richer desert tonal breakup).")
    return mat


# ==============================================================================
# 4. ENRICH WW3_Main.umap & L_MainMenu.umap
# ==============================================================================
def min_road_dist(x_cm: float, y_cm: float) -> float:
    return min(dist_to_segment(x_cm, y_cm, ax, ay, bx, by) for ax, ay, bx, by, _ in ROAD_SEGS)


def tune_golden_hour_atmosphere(is_menu: bool = False):
    """Tunes WW3_SkyAtmosphere Mie scattering (0.0085) & WW3_Sun_DirectionalLight light shafts."""
    tuned = {}
    for a in actor_sub.get_all_level_actors():
        cls = a.get_class().get_name()
        if cls == "SkyAtmosphere":
            comp = a.get_component_by_class(unreal.SkyAtmosphereComponent)
            if comp:
                ok_mie = safe_set(comp, "mie_scattering_scale", 0.0085)
                safe_set(comp, "mie_anisotropy", 0.82)
                tuned["sky_mie"] = 0.0085 if ok_mie else "skip"
        elif cls == "DirectionalLight":
            dlc = a.get_component_by_class(unreal.DirectionalLightComponent)
            if dlc:
                safe_set(dlc, "enable_light_shaft_occlusion", True)
                safe_set(dlc, "occlusion_mask_darkness", 0.16 if is_menu else 0.18)
                safe_set(dlc, "enable_light_shaft_bloom", True)
                safe_set(dlc, "bloom_scale", 0.16 if is_menu else 0.13)
                safe_set(dlc, "bloom_threshold", 2.0)
                tuned["sun_light_shafts"] = True
    return tuned


def spawn_grounded_prop(label, mesh, x, y, yaw, target_dim_cm, z_func, pitch=0.0, roll=0.0, z_bias=0.0, override_mat=None):
    if not mesh:
        return None
    zg = z_func(x, y)
    a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(x, y, zg), unreal.Rotator(roll=roll, pitch=pitch, yaw=yaw))
    a.set_actor_label(label)
    smc = a.get_component_by_class(unreal.StaticMeshComponent)
    smc.set_mobility(unreal.ComponentMobility.STATIC)
    smc.set_static_mesh(mesh)
    b = mesh.get_bounding_box()
    sz = b.max - b.min
    max_d = max(float(sz.x), float(sz.y), float(sz.z), 1.0)
    sc = target_dim_cm / max_d
    a.set_actor_scale3d(unreal.Vector(sc, sc, sc))
    bottom_z = float(b.min.z) * sc
    a.set_actor_location(unreal.Vector(x, y, zg - bottom_z + z_bias), False, False)
    if override_mat is not None:
        for mi in range(smc.get_num_materials()):
            smc.set_material(mi, override_mat)
    return a


def enrich_ww3_main(mat_terr, mat_conc):
    level_sub.load_level("/Game/Maps/WW3_Main")

    # Idempotent cleanup of any prior Pass 3 props
    purged = 0
    for a in list(actor_sub.get_all_level_actors()):
        if a.get_actor_label().startswith("WW3_Pass3_"):
            a.destroy_actor()
            purged += 1

    # Ensure terrain & concrete bridge parts reference updated materials cleanly
    for a in actor_sub.get_all_level_actors():
        if a.get_class().get_name() == "StaticMeshActor":
            lbl = a.get_actor_label()
            smc = a.get_component_by_class(unreal.StaticMeshComponent)
            if not smc:
                continue
            if lbl == "WW3_Battlefield_Ground" and mat_terr:
                smc.set_material(0, mat_terr)
            elif (lbl.startswith("WW3_Env_BridgeRail_") or lbl.startswith("WW3_Env_BridgeCap_") or lbl.startswith("WW3_Env_BridgeAbut") or lbl.startswith("WW3_Env_BridgePier_")) and mat_conc:
                smc.set_material(0, mat_conc)

    # Load verified AAA meshes & wreck material
    m_t55 = load_safe("/Game/Assets/BakedModels/m_t55/m_t55/StaticMeshes/m_t55")
    mat_wreck = load_safe("/Game/Materials/M_WW3_CoH3_Wreck")
    if mat_wreck:
        safe_set(mat_wreck, "used_with_nanite", True)
        mel.recompile_material(mat_wreck)
        eal.save_asset("/Game/Materials/M_WW3_CoH3_Wreck")

    m_sandbag = load_safe("/Game/Assets/BakedModels/sandbag/sandbag/StaticMeshes/sandbag")
    m_barrel = load_safe("/Game/Assets/Photogrammetry/ph_Barrel_01/Barrel_01_1k/StaticMeshes/ph_Barrel_01")
    m_ammo = load_safe("/Game/Assets/Photogrammetry/ph_ammo_box/ammo_box_1k/StaticMeshes/ammo_box")
    m_jerry = load_safe("/Game/Assets/Photogrammetry/ph_metal_jerrycan_green/metal_jerrycan_green_1k/StaticMeshes/metal_jerrycan_green_body")
    m_boulder = load_safe("/Game/Assets/Photogrammetry/ph_boulder_01/boulder_01_1k/StaticMeshes/ph_boulder_01")
    m_tree2 = load_safe("/Game/Assets/BakedModels/tree2/tree2/StaticMeshes/tree2")
    m_tree4 = load_safe("/Game/Assets/BakedModels/tree4/tree4/StaticMeshes/tree4")
    mat_scorch = load_safe("/Game/Materials/M_WW3_CoH3_Scorch")
    plane_mesh = load_safe("/Engine/BasicShapes/Plane")

    z_main = lambda x, y: sample_terrain(x, y)[0]

    def check_clear_flank(x, y, min_road_cm=720.0):
        zg = z_main(x, y)
        rd = min_road_dist(x, y)
        d_bw = math.hypot(x + 11000.0, y)
        d_be = math.hypot(x - 11000.0, y)
        # Water plane sits at Z=-65cm; require >= -25cm (40cm+ dry land) and >= min_road_cm off road/bridge lanes
        ok = (zg > -25.0) and (rd >= min_road_cm) and (d_bw >= 2100.0) and (d_be >= 2100.0)
        if not ok:
            unreal.log_warning(f"[Pass3] Spot ({x:.0f},{y:.0f}) rejected: z={zg:.1f} rd={rd:.0f} dBW={d_bw:.0f} dBE={d_be:.0f}")
        return ok

    stats = {"purged_prior": purged, "wrecks": 0, "checkpoints": 0, "checkpoint_props": 0, "boulders": 0, "trees": 0}

    # 1. Four weathered war-torn m_t55 wreck hulks strictly off the flanks!
    wreck_spots = [
        (-3200.0,  3050.0,  128.0,  6.0, -8.0),
        (-3450.0, -2950.0,  -54.0, -7.0,  9.0),
        ( 3350.0,  2900.0, -142.0,  5.0,  8.0),
        ( 3550.0, -3100.0,   46.0, -6.0, -7.0),
    ]
    for i, (wx, wy, wyaw, wpitch, wroll) in enumerate(wreck_spots):
        if check_clear_flank(wx, wy, 900.0):
            if spawn_grounded_prop(f"WW3_Pass3_Wreck_T55_{i}", m_t55, wx, wy, wyaw, 690.0, z_main, pitch=wpitch, roll=wroll, z_bias=-16.0, override_mat=mat_wreck):
                stats["wrecks"] += 1
                if mat_scorch and plane_mesh:
                    sc = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(wx, wy, z_main(wx, wy) + 4.0), unreal.Rotator(roll=0.0, pitch=0.0, yaw=wyaw))
                    sc.set_actor_label(f"WW3_Pass3_WreckScorch_{i}")
                    ssmc = sc.get_component_by_class(unreal.StaticMeshComponent)
                    ssmc.set_mobility(unreal.ComponentMobility.STATIC)
                    ssmc.set_static_mesh(plane_mesh)
                    ssmc.set_world_scale3d(unreal.Vector(7.2, 7.2, 1.0))
                    ssmc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
                    ssmc.set_cast_shadow(False)
                    ssmc.set_material(0, mat_scorch)

    # 2. Tactical sandbag + ph_Barrel_01 + ammo_box + metal_jerrycan_green_body checkpoints near base perimeters & bridgeheads!
    checkpoints = [
        ("WBaseN",   -8450.0,  3100.0,  -35.0),
        ("WBaseS",   -8450.0, -3100.0,   35.0),
        ("EBaseN",    8450.0,  3100.0, -145.0),
        ("EBaseS",    8450.0, -3100.0,  145.0),
        ("CBridgeW", -2450.0, -1450.0,   20.0),
        ("CBridgeE",  3150.0,  1450.0, -160.0),
        ("NBridgeW", -2350.0,  6200.0,  -15.0),
        ("SBridgeE",  3500.0, -6100.0,  165.0),
    ]
    for cname, cx, cy, cyaw in checkpoints:
        if not check_clear_flank(cx, cy, 720.0):
            continue
        rad = math.radians(cyaw)
        ca, sa = math.cos(rad), math.sin(rad)
        def off(lx, ly):
            return (cx + lx * ca - ly * sa, cy + lx * sa + ly * ca)

        items = [
            (f"WW3_Pass3_CP_{cname}_SB",    m_sandbag, *off(0.0, 0.0),      cyaw,        360.0),
            (f"WW3_Pass3_CP_{cname}_Brl1",  m_barrel,  *off(-145.0, 120.0), cyaw + 25.0, 118.0),
            (f"WW3_Pass3_CP_{cname}_Brl2",  m_barrel,  *off(-205.0,  75.0), cyaw + 95.0, 118.0),
            (f"WW3_Pass3_CP_{cname}_Ammo",  m_ammo,    *off( -95.0, -90.0), cyaw + 18.0,  82.0),
            (f"WW3_Pass3_CP_{cname}_Jerry", m_jerry,   *off(-155.0, -55.0), cyaw - 40.0,  64.0),
        ]
        placed_here = 0
        for lbl, msh, px, py, pyaw, pdim in items:
            if spawn_grounded_prop(lbl, msh, px, py, pyaw, pdim, z_main):
                placed_here += 1
        if placed_here:
            stats["checkpoints"] += 1
            stats["checkpoint_props"] += placed_here

    # 3. Twelve additional grounded coastal ph_boulder_01 rock clusters along ridges & strait banks!
    extra_boulders = [
        (-2850.0,  3850.0, 560.0,  38.0), (-3400.0,  3850.0, 410.0, 145.0),
        ( 2950.0, -3750.0, 590.0, 212.0), ( 3500.0, -3750.0, 430.0,  72.0),
        (-2750.0, -3550.0, 520.0, 115.0), ( 3700.0,  3650.0, 540.0, 295.0),
        (-6800.0,  6450.0, 660.0,  18.0), ( 6800.0, -6450.0, 640.0, 198.0),
        (-9200.0,  4600.0, 600.0,  84.0), ( 9200.0, -4600.0, 610.0, 264.0),
        (-6400.0, -6850.0, 580.0, 152.0), ( 6400.0,  6850.0, 570.0, 332.0),
    ]
    for bi, (bx, by, bdim, byaw) in enumerate(extra_boulders):
        if check_clear_flank(bx, by, 720.0):
            if spawn_grounded_prop(f"WW3_Pass3_CoastBoulder_{bi}", m_boulder, bx, by, byaw, bdim, z_main, z_bias=-24.0):
                stats["boulders"] += 1

    # 4. Tasteful clusters of upgraded tree2 desert palms & tree4 olive trees along coastal cliffs!
    tree_clusters = [
        # NW coastal cliff grove
        (-2650.0,  6950.0, m_tree2, 780.0,  22.0), (-3550.0,  7250.0, m_tree4, 620.0, 140.0),
        (-2350.0,  7320.0, m_tree2, 710.0, 265.0),
        # NE coastal bluff grove
        ( 3550.0,  7450.0, m_tree2, 800.0,  48.0), ( 3920.0,  7780.0, m_tree4, 640.0, 195.0),
        ( 3220.0,  7850.0, m_tree4, 590.0, 310.0),
        # SW coastal cliff grove
        (-3650.0, -7550.0, m_tree2, 790.0,  85.0), (-3980.0, -7820.0, m_tree4, 630.0, 220.0),
        (-3320.0, -7880.0, m_tree2, 700.0, 340.0),
        # SE coastal bluff grove
        ( 3850.0, -7150.0, m_tree2, 770.0,  15.0), ( 4250.0, -7450.0, m_tree4, 610.0, 165.0),
        # High-ground arid olive & palm overlooking ridges (well clear of all roads!)
        (-7650.0,  5600.0, m_tree4, 650.0,  62.0), ( 7650.0, -5600.0, m_tree4, 650.0, 242.0),
        (-7250.0, -5600.0, m_tree2, 740.0, 118.0),
    ]
    for ti, (tx, ty, tmesh, tdim, tyaw) in enumerate(tree_clusters):
        if check_clear_flank(tx, ty, 720.0):
            if spawn_grounded_prop(f"WW3_Pass3_CliffTree_{ti}", tmesh, tx, ty, tyaw, tdim, z_main, z_bias=-8.0):
                stats["trees"] += 1

    # 5. Tune SkyAtmosphere Mie=0.0085 & Sun directional light shafts!
    stats["atmosphere"] = tune_golden_hour_atmosphere(is_menu=False)

    level_sub.save_current_level()
    unreal.log(f"[Pass3] Saved enriched WW3_Main.umap: {stats}")
    return stats


def polish_l_main_menu(mat_terr, mat_conc, verified_soldiers):
    level_sub.load_level("/Game/Maps/L_MainMenu")

    sol_w_idle = load_safe(verified_soldiers["sol_w"]["idle"]["asset_path"])
    sol_m_idle = load_safe(verified_soldiers["sol_m"]["idle"]["asset_path"])
    sol_w_crouch = load_safe(verified_soldiers["sol_w"]["crouch"]["asset_path"])

    swapped = 0
    for a in actor_sub.get_all_level_actors():
        if a.get_class().get_name() != "StaticMeshActor":
            continue
        lbl = a.get_actor_label()
        smc = a.get_component_by_class(unreal.StaticMeshComponent)
        if not smc or not smc.static_mesh:
            continue

        if lbl == "WW3_MenuDiorama_Ground" and mat_terr:
            smc.set_material(0, mat_terr)
            continue
        if lbl == "WW3_MenuDiorama_StagingPad" and mat_conc:
            smc.set_material(0, mat_conc)
            continue

        mpath = smc.static_mesh.get_path_name().lower()
        is_sol = ("sol_w_pose" in mpath or "sol_m_pose" in mpath or "sol_e_pose" in mpath or lbl.startswith("WW3_Menu_Soldier_"))
        if is_sol:
            # Swap to our new rifle-carrying sol_w_idle / sol_m_idle meshes (preserving exact grounded foot Z!)
            old_mesh = smc.static_mesh
            old_bb = old_mesh.get_bounding_box()
            old_sc = a.get_actor_scale3d().z
            old_loc = a.get_actor_location()
            ground_z = float(old_loc.z) + float(old_bb.min.z) * float(old_sc)

            if "sol_m" in mpath or lbl == "WW3_Menu_Soldier_2":
                new_mesh = sol_m_idle or sol_w_idle
                target_h = 178.0
            elif lbl == "WW3_Menu_Soldier_3" and sol_w_crouch:
                # Kneeling pointman aiming rifle over foreground ammo crate!
                new_mesh = sol_w_crouch
                target_h = 128.0
            else:
                new_mesh = sol_w_idle or sol_m_idle
                target_h = 178.0

            if new_mesh:
                smc.set_static_mesh(new_mesh)
                # Clear any stale actor-level material overrides so StaticMesh's camo + gunmetal slots shine!
                for mi in range(smc.get_num_materials()):
                    smc.set_material(mi, new_mesh.get_material(mi))
                nbb = new_mesh.get_bounding_box()
                nh = max(float(nbb.max.z - nbb.min.z), 1.0)
                nsc = target_h / nh
                a.set_actor_scale3d(unreal.Vector(nsc, nsc, nsc))
                nbot = float(nbb.min.z) * nsc
                a.set_actor_location(unreal.Vector(old_loc.x, old_loc.y, ground_z - nbot), False, False)
                swapped += 1
                unreal.log(f"[Pass3 Menu] Swapped {lbl} -> {new_mesh.get_name()} (scale={nsc:.3f}, groundZ={ground_z:.1f})")

    atmo = tune_golden_hour_atmosphere(is_menu=True)
    level_sub.save_current_level()
    unreal.log(f"[Pass3] Saved polished L_MainMenu.umap (swapped {swapped} rifle-carrying soldiers, atmo={atmo}).")
    return {"swapped_soldiers": swapped, "atmosphere": atmo}


def main():
    gunmetal_mat = build_rifle_gunmetal_material()
    soldier_mis = build_soldier_camo_mis()
    verified_soldiers = import_all_articulated_soldiers(gunmetal_mat, soldier_mis)
    upgrade_tactical_ring_material()
    mat_conc = upgrade_concrete_material()
    mat_terr = upgrade_terrain_material()
    main_stats = enrich_ww3_main(mat_terr, mat_conc)
    menu_stats = polish_l_main_menu(mat_terr, mat_conc, verified_soldiers)

    report = {
        "status": "OK",
        "soldiers_imported": sum(len(v) for v in verified_soldiers.values()),
        "paths_manifest": str(PATHS_JSON),
        "materials_upgraded": [
            "/Game/Materials/M_WW3_Gunmetal",
            "/Game/Materials/Instances/MI_WW3_Soldier_sol_m",
            "/Game/Materials/Instances/MI_WW3_Soldier_sol_w",
            "/Game/Materials/Instances/MI_WW3_Soldier_sol_e",
            "/Game/Materials/M_WW3_CoH3_TacticalRing",
            "/Game/Materials/M_WW3_CoH3_Concrete",
            "/Game/Materials/M_WW3_CoH3_Terrain",
        ],
        "ww3_main": main_stats,
        "l_main_menu": menu_stats,
    }
    REPORT_JSON.parent.mkdir(parents=True, exist_ok=True)
    REPORT_JSON.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[Pass3] COMPLETE -> {REPORT_JSON}")


if __name__ == "__main__":
    main()
