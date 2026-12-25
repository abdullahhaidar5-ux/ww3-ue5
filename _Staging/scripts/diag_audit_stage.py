import unreal

eal = unreal.EditorAssetLibrary
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
level_sub.load_level("/Game/Maps/L_AuditStage")

# Check AssetCompilingManager / shader compile helpers
for name in dir(unreal):
    if "compil" in name.lower() or "shader" in name.lower() or "nanite" in name.lower():
        unreal.log(f"[DIAG_API] unreal.{name}")

# Check M_WW3_MasterPBR compilation
m = eal.load_asset("/Game/Materials/M_WW3_MasterPBR")
unreal.log(f"[DIAG_MAT] M_WW3_MasterPBR={m}")

# Check bounds of barrel vs b_hq vs m_abrams vs m_t55 vs sol_m
paths = [
    ("barrel", "/Game/ImportedFromBrowser/Models/barrel/StaticMeshes/barrel"),
    ("m_t55", "/Game/ImportedFromBrowser/Models/m_t55/StaticMeshes/m_t55"),
    ("b_hq", "/Game/ImportedFromBrowser/Models/b_hq/StaticMeshes/b_hq"),
    ("m_abrams", "/Game/ImportedFromBrowser/Models/m_abrams/m_abrams/StaticMeshes/m_abrams"),
    ("sol_m", "/Game/ImportedFromBrowser/Models/sol_m_pose/sol_m_pose/StaticMeshes/sol_m_pose"),
]
for k, p in paths:
    sm = eal.load_asset(p)
    bb = sm.get_bounding_box()
    bd = sm.get_bounds()
    a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
    smc = a.static_mesh_component
    smc.set_mobility(unreal.ComponentMobility.MOVABLE)
    smc.set_static_mesh(sm)
    o0, e0 = a.get_actor_bounds(False)
    ns = sm.get_editor_property("nanite_settings")
    unreal.log(f"[DIAG_MESH] {k}: bb=({bb.min.x:.1f},{bb.min.y:.1f},{bb.min.z:.1f})->({bb.max.x:.1f},{bb.max.y:.1f},{bb.max.z:.1f}) | bd.orig=({bd.origin.x:.1f},{bd.origin.y:.1f},{bd.origin.z:.1f}) bd.ext=({bd.box_extent.x:.1f},{bd.box_extent.y:.1f},{bd.box_extent.z:.1f}) | actor_o0=({o0.x:.1f},{o0.y:.1f},{o0.z:.1f}) e0=({e0.x:.1f},{e0.y:.1f},{e0.z:.1f}) | nanite={ns.enabled}")
    actor_sub.destroy_actor(a)
