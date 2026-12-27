"""Import realistic feathered SM_DatePalm_01..03 + textures into /Game/Environment/Desert/,
build M_DatePalm_Frond (BLEND_MASKED, TwoSidedFoliage), MI_DatePalm_DryFrond, M_DatePalm_Bark,
replace all HISM_Palms_* actors in /Game/Maps/Slice/L_DesertStorm, and enforce a 22 m clear
radius around Start_Team0 (-114, -18) and Start_Team1 (104, -12).
"""
from __future__ import annotations

import math
import os
import random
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
    ensure_dir,
    import_static_mesh,
    import_texture,
    load_layout,
    mat_connect,
    mat_expr,
    mat_prop,
    tex_sample,
)

PALM_SRC = os.path.join(SCRIPT_DIR, "generated", "palms")
TEX_DIR = f"{DESERT_ROOT}/Textures"
MAT_DIR = f"{DESERT_ROOT}/Materials"
PALM_DEST = f"{DESERT_ROOT}/Meshes/Props/palms"

# Keep bases completely clear of palm fronds poking into HQ/Barracks roofs
START_EXCLUSIONS = [
    (-114.0, -18.0, 22.0),  # Team 0 open pad
    (104.0, -12.0, 22.0),   # Team 1 open pad
]


def _add_hism(actor_label: str, sm: unreal.StaticMesh, transforms: list[unreal.Transform]) -> None:
    if not transforms:
        return
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actor = eas.spawn_actor_from_class(unreal.Actor, unreal.Vector(0, 0, 0))
    actor.set_actor_label(actor_label)
    actor.set_folder_path("Scatter")
    sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    handles = sds.k2_gather_subobject_data_for_instance(actor)
    params = unreal.AddNewSubobjectParams()
    params.parent_handle = handles[0]
    params.new_class = unreal.HierarchicalInstancedStaticMeshComponent
    new_h, fail = sds.add_new_subobject(params)
    if not unreal.SubobjectDataBlueprintFunctionLibrary.is_handle_valid(new_h):
        print(f"ERROR: add HISM {actor_label}: {fail}")
        return
    hism = unreal.SubobjectDataBlueprintFunctionLibrary.get_associated_object(
        unreal.SubobjectDataBlueprintFunctionLibrary.get_data(new_h)
    )
    hism.set_editor_property("static_mesh", sm)
    hism.set_editor_property("cast_shadow", True)
    hism.set_editor_property("mobility", unreal.ComponentMobility.STATIC)
    hism.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    hism.add_instances(transforms, False, True)
    print(f"  HISM {actor_label}: {len(transforms)} instances of {sm.get_name()}")


def build_materials() -> tuple[unreal.Material, unreal.MaterialInstanceConstant, unreal.Material]:
    tf_bc = import_texture(os.path.join(PALM_SRC, "T_DatePalm_Frond_BC.png"), TEX_DIR, "T_DatePalm_Frond_BC", is_srgb=True)
    tf_n = import_texture(os.path.join(PALM_SRC, "T_DatePalm_Frond_N.png"), TEX_DIR, "T_DatePalm_Frond_N", is_srgb=False, is_normal=True, flip_green=False)
    tf_r = import_texture(os.path.join(PALM_SRC, "T_DatePalm_Frond_R.png"), TEX_DIR, "T_DatePalm_Frond_R", is_srgb=False)

    tb_bc = import_texture(os.path.join(PALM_SRC, "T_DatePalm_Bark_BC.png"), TEX_DIR, "T_DatePalm_Bark_BC", is_srgb=True)
    tb_n = import_texture(os.path.join(PALM_SRC, "T_DatePalm_Bark_N.png"), TEX_DIR, "T_DatePalm_Bark_N", is_srgb=False, is_normal=True, flip_green=False)
    tb_r = import_texture(os.path.join(PALM_SRC, "T_DatePalm_Bark_R.png"), TEX_DIR, "T_DatePalm_Bark_R", is_srgb=False)

    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_n = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    st_m = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    # 1. M_DatePalm_Frond (BLEND_MASKED, TwoSided, TwoSidedFoliage, ISM enabled, Nanite OFF)
    m_frond = create_or_reset_material(MAT_DIR, "M_DatePalm_Frond")
    m_frond.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    m_frond.set_editor_property("opacity_mask_clip_value", 0.36)
    m_frond.set_editor_property("two_sided", True)
    m_frond.set_editor_property("used_with_instanced_static_meshes", True)
    m_frond.set_editor_property("used_with_nanite", False)
    try:
        m_frond.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    except Exception:
        pass

    tc = mat_expr(m_frond, unreal.MaterialExpressionTextureCoordinate, -820, -100)
    sa = tex_sample(m_frond, tf_bc, -520, -220, st_c, tc)
    desat = mat_expr(m_frond, unreal.MaterialExpressionDesaturation, -260, -220)
    mat_connect(sa, "RGB", desat, "")
    p_des = mat_expr(m_frond, unreal.MaterialExpressionScalarParameter, -460, -60)
    p_des.set_editor_property("parameter_name", "DesatAmt")
    p_des.set_editor_property("default_value", 0.16)
    mat_connect(p_des, "", desat, "Fraction")

    p_tint = mat_expr(m_frond, unreal.MaterialExpressionVectorParameter, -260, -400)
    p_tint.set_editor_property("parameter_name", "Tint")
    p_tint.set_editor_property("default_value", unreal.LinearColor(0.95, 0.92, 0.80, 1.0))
    bc_mul = mat_expr(m_frond, unreal.MaterialExpressionMultiply, -40, -240)
    mat_connect(desat, "", bc_mul, "A")
    mat_connect(p_tint, "", bc_mul, "B")
    mat_prop(bc_mul, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mat_prop(sa, "A", unreal.MaterialProperty.MP_OPACITY_MASK)

    # Subtle warm subsurface backlight
    ss = mat_expr(m_frond, unreal.MaterialExpressionMultiply, 120, -120)
    mat_connect(bc_mul, "", ss, "A")
    mat_connect(const3(m_frond, 0.36, 0.38, 0.22, -60, -20), "", ss, "B")
    mat_prop(ss, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)

    if tf_n:
        sn = tex_sample(m_frond, tf_n, -520, 120, st_n, tc)
        mat_prop(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    if tf_r:
        sr = tex_sample(m_frond, tf_r, -520, 340, st_m, tc)
        mat_prop(sr, "R", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(m_frond, 0.22, -80, 420), "", unreal.MaterialProperty.MP_SPECULAR)

    unreal.MaterialEditingLibrary.recompile_material(m_frond)
    unreal.EditorAssetLibrary.save_loaded_asset(m_frond)

    # 2. MI_DatePalm_DryFrond (sun-baked dead skirt beard)
    mi_path = f"{MAT_DIR}/MI_DatePalm_DryFrond"
    if unreal.EditorAssetLibrary.does_asset_exist(mi_path):
        mi_dry = unreal.EditorAssetLibrary.load_asset(mi_path)
    else:
        mi_dry = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "MI_DatePalm_DryFrond", MAT_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew()
        )
    unreal.MaterialEditingLibrary.set_material_instance_parent(mi_dry, m_frond)
    unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi_dry, "DesatAmt", 0.65)
    unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(
        mi_dry, "Tint", unreal.LinearColor(1.05, 0.78, 0.48, 1.0)
    )
    unreal.MaterialEditingLibrary.update_material_instance(mi_dry)
    unreal.EditorAssetLibrary.save_loaded_asset(mi_dry)

    # 3. M_DatePalm_Bark (fibrous ringed trunk)
    m_bark = create_or_reset_material(MAT_DIR, "M_DatePalm_Bark")
    m_bark.set_editor_property("used_with_instanced_static_meshes", True)
    m_bark.set_editor_property("used_with_nanite", False)
    tcb = mat_expr(m_bark, unreal.MaterialExpressionTextureCoordinate, -740, -100)
    sb = tex_sample(m_bark, tb_bc, -440, -200, st_c, tcb)
    mat_prop(sb, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    if tb_n:
        sbn = tex_sample(m_bark, tb_n, -440, 80, st_n, tcb)
        mat_prop(sbn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    if tb_r:
        sbr = tex_sample(m_bark, tb_r, -440, 320, st_m, tcb)
        mat_prop(sbr, "R", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(m_bark, 0.16, -60, 400), "", unreal.MaterialProperty.MP_SPECULAR)

    unreal.MaterialEditingLibrary.recompile_material(m_bark)
    unreal.EditorAssetLibrary.save_loaded_asset(m_bark)
    return m_frond, mi_dry, m_bark


def import_palms(m_frond, mi_dry, m_bark) -> list[unreal.StaticMesh]:
    ensure_dir(PALM_DEST)
    meshes = []
    for name in ("SM_DatePalm_01", "SM_DatePalm_02", "SM_DatePalm_03"):
        fbx = os.path.join(PALM_SRC, f"{name}.fbx")
        sm = import_static_mesh(fbx, PALM_DEST, name, nanite=False)
        if not sm:
            print(f"ERROR: failed importing {fbx}")
            continue
        for i, smat in enumerate(sm.get_editor_property("static_materials")):
            sname = str(smat.get_editor_property("material_slot_name")).lower()
            mi_cur = smat.get_editor_property("material_interface")
            mname = (mi_cur.get_name() if mi_cur else "").lower()
            key = sname + " " + mname
            if "dry" in key:
                sm.set_material(i, mi_dry)
            elif "bark" in key or "trunk" in key:
                sm.set_material(i, m_bark)
            else:
                sm.set_material(i, m_frond)
            print(f"  {name}[{i}] slot={sname} -> assigned")
        unreal.EditorAssetLibrary.save_loaded_asset(sm)
        b = sm.get_bounding_box()
        sz = b.max - b.min
        print(f"  {name} bounds_cm=({sz.x:.0f}, {sz.y:.0f}, {sz.z:.0f}) min_z={b.min.z:.1f}")
        meshes.append(sm)
    return meshes


def _near_excluded_start(xm: float, ym: float) -> bool:
    for sx, sy, rad in START_EXCLUSIONS:
        if math.hypot(xm - sx, ym - sy) < rad:
            return True
    return False


def main() -> None:
    print("=== REPLACE PALMS B4 START ===")
    m_frond, mi_dry, m_bark = build_materials()
    palms = import_palms(m_frond, mi_dry, m_bark)
    if not palms:
        print("ERROR: no palm meshes imported")
        return

    layout = load_layout()
    sampler = TerrainSampler(layout)
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    # Remove old Quaternius HISM_Palms_* / HISM_DatePalms_* actors
    removed = 0
    for act in list(eas.get_all_level_actors()):
        lbl = act.get_actor_label()
        if lbl.startswith(("HISM_Palms_", "HISM_DatePalms_")):
            eas.destroy_actor(act)
            removed += 1
    print(f"Removed {removed} old palm HISM actor(s).")

    rng = random.Random(4207)
    palm_xfs: list[list[unreal.Transform]] = [[] for _ in palms]

    def add_palm(xm: float, ym: float, scale: float, max_tilt: float = 5.0) -> bool:
        if _near_excluded_start(xm, ym):
            return False
        o = layout["oasis"]
        zm = sampler.height_m(xm, ym) - 0.14
        if ((xm - o["cx"]) / (o["rx"] * 0.72)) ** 2 + ((ym - o["cy"]) / (o["ry"] * 0.72)) ** 2 < 1.0:
            return False
        if zm < o["water_z"] - 0.05:
            return False
        idx = rng.randrange(len(palms))
        palm_xfs[idx].append(unreal.Transform(
            location=unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0),
            rotation=unreal.Rotator(
                pitch=rng.uniform(-max_tilt, max_tilt),
                yaw=rng.uniform(0.0, 360.0),
                roll=rng.uniform(-max_tilt, max_tilt),
            ),
            scale=unreal.Vector(scale, scale, scale),
        ))
        return True

    # 1. Lush oasis ring (34 varied palms around the pond rim, leaving SW road opening clear)
    o = layout["oasis"]
    for i in range(34):
        a = 2.0 * math.pi * i / 34.0 + rng.uniform(-0.08, 0.08)
        if 2.20 < a < 2.88:
            continue
        rf = rng.uniform(0.82, 1.24)
        xm = o["cx"] + math.cos(a) * o["rx"] * rf
        ym = o["cy"] + math.sin(a) * o["ry"] * rf
        add_palm(xm, ym, rng.uniform(0.82, 1.18), max_tilt=6.0)
    # 8 slightly back-row oasis cluster palms for depth like ref2/ref4
    for i in range(8):
        a = rng.uniform(-0.6, 2.1)
        rf = rng.uniform(1.26, 1.52)
        add_palm(o["cx"] + math.cos(a) * o["rx"] * rf, o["cy"] + math.sin(a) * o["ry"] * rf, rng.uniform(0.76, 1.10), max_tilt=5.0)

    # 2. Scenic desert accents (strictly >= 22 m from Start_Team0 (-114,-18) & Start_Team1 (104,-12)!)
    accents = [
        # West compound SE outer corner (far from Start_Team0 at (-114,-18)!)
        (-130.0, 34.0), (-124.0, 39.0), (-135.0, 41.0),
        # Central wadi eastern oasis pocket (matching ref2/ref6 silhouette!)
        (36.0, -24.0), (43.0, -18.0), (40.0, -32.0), (48.0, -25.0),
        # NE ridge shoulder overlooking refinery
        (124.0, -72.0), (131.0, -66.0), (136.0, -74.0),
        # West ridge accent
        (-202.0, -44.0), (-196.0, -50.0),
    ]
    kept = 0
    for xm, ym in accents:
        if add_palm(xm, ym, rng.uniform(0.84, 1.12), max_tilt=5.0):
            kept += 1
    print(f"Placed scenic accent palms: {kept}/{len(accents)} (22m exclusion enforced around both starts)")

    for i, (sm, xfs) in enumerate(zip(palms, palm_xfs)):
        _add_hism(f"HISM_DatePalms_{i}", sm, xfs)

    saved = lvl_sub.save_current_level()
    print(f"save_current_level() -> {saved}")
    unreal.EditorAssetLibrary.save_directory(DESERT_ROOT, only_if_is_dirty=True, recursive=True)
    print("=== REPLACE PALMS B4 END ===")


if __name__ == "__main__":
    main()
