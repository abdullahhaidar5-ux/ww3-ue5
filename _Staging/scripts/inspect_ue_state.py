import json
from pathlib import Path
import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

out = {}

# 1. Inspect M_WW3_CoH3_MilContainer Nanite properties
mat_mc = eal.load_asset("/Game/Materials/M_WW3_CoH3_MilContainer")
if mat_mc:
    out["mil_container_nanite_props"] = [p for p in dir(mat_mc) if "nanite" in p.lower() or "usage" in p.lower()]
    try:
        out["mil_container_used_with_nanite"] = mat_mc.get_editor_property("used_with_nanite")
    except Exception as e:
        out["mil_container_used_with_nanite"] = f"ERR:{e}"

# 2. Inspect target BakedModels StaticMeshes & their material slots + MaterialInstance parameters
target_models = [
    "m_subm", "m_sube", "tent", "m_humvee", "m_jd550", "b_radar",
    "m_t72", "watertower", "sandbag", "b_barr_me", "tree1", "tree2", "tree3", "tree4"
]
models_info = {}
for k in target_models:
    pkg = f"/Game/Assets/BakedModels/{k}/{k}/StaticMeshes/{k}"
    if not eal.does_asset_exist(pkg):
        models_info[k] = "MISSING"
        continue
    sm = eal.load_asset(pkg)
    slots = []
    mats = sm.get_editor_property("static_materials")
    for idx, s in enumerate(mats):
        mi = s.material_interface
        sinfo = {
            "idx": idx,
            "slot_name": str(s.material_slot_name),
            "mat_path": mi.get_path_name() if mi else None,
            "mat_class": mi.get_class().get_name() if mi else None,
        }
        if isinstance(mi, unreal.MaterialInstanceConstant):
            sinfo["parent"] = mi.parent.get_path_name() if mi.parent else None
            sinfo["scalar_params"] = {str(p.parameter_info.name): p.parameter_value for p in mi.scalar_parameter_values}
            sinfo["vector_params"] = {
                str(p.parameter_info.name): [round(p.parameter_value.r, 3), round(p.parameter_value.g, 3), round(p.parameter_value.b, 3), round(p.parameter_value.a, 3)]
                for p in mi.vector_parameter_values
            }
            sinfo["tex_params"] = {str(p.parameter_info.name): (p.parameter_value.get_path_name() if p.parameter_value else None) for p in mi.texture_parameter_values}
        slots.append(sinfo)
    models_info[k] = slots
out["models"] = models_info

# 3. Inspect M_WW3_MasterPBR parameters if it exists
m_master = eal.load_asset("/Game/Materials/M_WW3_MasterPBR")
if m_master:
    out["master_pbr_scalars"] = [str(n) for n in mel.get_scalar_parameter_names(m_master)]
    out["master_pbr_vectors"] = [str(n) for n in mel.get_vector_parameter_names(m_master)]
    out["master_pbr_textures"] = [str(n) for n in mel.get_texture_parameter_names(m_master)]

# 4. Inspect L_MainMenu actors
level_sub.load_level("/Game/Maps/L_MainMenu")
menu_actors = []
for a in actor_sub.get_all_level_actors():
    cls = a.get_class().get_name()
    loc = a.get_actor_location()
    rot = a.get_actor_rotation()
    scl = a.get_actor_scale3d()
    entry = {
        "label": a.get_actor_label(),
        "class": cls,
        "loc": [round(loc.x, 1), round(loc.y, 1), round(loc.z, 1)],
        "rot": [round(rot.pitch, 1), round(rot.yaw, 1), round(rot.roll, 1)],
        "scale": [round(scl.x, 3), round(scl.y, 3), round(scl.z, 3)],
    }
    if cls == "StaticMeshActor":
        smc = a.get_component_by_class(unreal.StaticMeshComponent)
        if smc:
            entry["mesh"] = smc.static_mesh.get_path_name() if smc.static_mesh else None
            m0 = smc.get_material(0)
            entry["mat0"] = m0.get_path_name() if m0 else None
    menu_actors.append(entry)
out["L_MainMenu_actors"] = menu_actors

# 5. Check MaterialExpressionDepthFade & TranslucencyLightingMode enum names in UE 5.8
out["has_depth_fade"] = hasattr(unreal, "MaterialExpressionDepthFade")
out["has_world_pos"] = hasattr(unreal, "MaterialExpressionWorldPosition")
out["has_vertex_normal_ws"] = hasattr(unreal, "MaterialExpressionVertexNormalWS")
out["has_time"] = hasattr(unreal, "MaterialExpressionTime")
out["has_sine"] = hasattr(unreal, "MaterialExpressionSine")
out["has_component_mask"] = hasattr(unreal, "MaterialExpressionComponentMask")
out["tlm_values"] = [x for x in dir(unreal.TranslucencyLightingMode) if x.startswith("TLM")] if hasattr(unreal, "TranslucencyLightingMode") else []

Path(r"C:\WW3_Build\_Staging\Logs\ue_inspect_report.json").write_text(json.dumps(out, indent=2), encoding="utf-8")
unreal.log("[InspectUE] DONE -> ue_inspect_report.json")
