import unreal

level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary

# Warm weathered Levant desert-concrete tint (no more sterile flat light-grey!)
mat_conc = eal.load_asset("/Game/Materials/M_WW3_CoH3_Concrete")
t_cc_d = eal.load_asset("/Game/Textures/CoH3/T_concrete_wall_D")
t_cc_n = eal.load_asset("/Game/Textures/CoH3/T_concrete_wall_N")
if mat_conc and t_cc_d:
    mel.delete_all_material_expressions(mat_conc)
    uv = mel.create_material_expression(mat_conc, unreal.MaterialExpressionTextureCoordinate, -800, -100)
    uv.set_editor_property("u_tiling", 6.0)
    uv.set_editor_property("v_tiling", 6.0)
    sd = mel.create_material_expression(mat_conc, unreal.MaterialExpressionTextureSample, -520, -180)
    sd.set_editor_property("texture", t_cc_d)
    mel.connect_material_expressions(uv, "", sd, "UVs")
    tint = mel.create_material_expression(mat_conc, unreal.MaterialExpressionConstant3Vector, -520, 40)
    tint.set_editor_property("constant", unreal.LinearColor(0.76, 0.68, 0.54, 1.0))
    mul = mel.create_material_expression(mat_conc, unreal.MaterialExpressionMultiply, -240, -100)
    mel.connect_material_expressions(sd, "RGB", mul, "A")
    mel.connect_material_expressions(tint, "", mul, "B")
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_BASE_COLOR)
    if t_cc_n:
        sn = mel.create_material_expression(mat_conc, unreal.MaterialExpressionTextureSample, -520, 220)
        sn.set_editor_property("texture", t_cc_n)
        sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv, "", sn, "UVs")
        mel.connect_material_property(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    kr = mel.create_material_expression(mat_conc, unreal.MaterialExpressionConstant, -240, 220)
    kr.set_editor_property("r", 0.90)
    mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat_conc)
    eal.save_asset("/Game/Materials/M_WW3_CoH3_Concrete")

# Remove oversized flat base aprons so sunlit CoH3 desert terrain & paved asphalt highways shine right around the HQ!
level_sub.load_level("/Game/Maps/WW3_Main")
removed = 0
for a in list(actor_sub.get_all_level_actors()):
    lbl = a.get_actor_label()
    if lbl in ("WW3_Env_BaseApron_W", "WW3_Env_BaseApron_E"):
        a.destroy_actor()
        removed += 1

# Add realistic palm/desert trees & sandbag bunkers framing the base approaches
tree_mesh = eal.load_asset("/Game/ImportedFromBrowser/Models/tree1/StaticMeshes/tree1")
tree2_mesh = eal.load_asset("/Game/ImportedFromBrowser/Models/tree2/StaticMeshes/tree2")
sb_mesh = eal.load_asset("/Game/ImportedFromBrowser/Models/sandbag/StaticMeshes/sandbag")

def place_prop(label, mesh, loc, yaw, target_dim):
    if not mesh: return
    a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, loc, unreal.Rotator(roll=0, pitch=0, yaw=yaw))
    a.set_actor_label(label)
    smc = a.get_component_by_class(unreal.StaticMeshComponent)
    smc.set_mobility(unreal.ComponentMobility.STATIC)
    smc.set_static_mesh(mesh)
    b = mesh.get_bounds()
    max_d = max(b.box_extent.x * 2.0, b.box_extent.y * 2.0, b.box_extent.z * 2.0, 1.0)
    sc = target_dim / max_d
    smc.set_world_scale3d(unreal.Vector(sc, sc, sc))
    bottom_z = (b.origin.z - b.box_extent.z) * sc
    a.set_actor_location(unreal.Vector(loc.x, loc.y, -bottom_z), False, False)

# Dress West & East base perimeters with sandbag fighting positions & Mediterranean trees
for side, bx in [("W", -11000.0), ("E", 11000.0)]:
    fwd = 1.0 if side == "W" else -1.0
    place_prop(f"WW3_Env_BaseSB1_{side}", sb_mesh, unreal.Vector(bx + 1500.0 * fwd, -900.0, 0), 0.0, 420.0)
    place_prop(f"WW3_Env_BaseSB2_{side}", sb_mesh, unreal.Vector(bx + 1500.0 * fwd,  900.0, 0), 0.0, 420.0)
    place_prop(f"WW3_Env_BaseTree1_{side}", tree_mesh, unreal.Vector(bx - 1600.0 * fwd, -1400.0, 0), 25.0, 720.0)
    place_prop(f"WW3_Env_BaseTree2_{side}", tree2_mesh, unreal.Vector(bx - 1400.0 * fwd, 1800.0, 0), 110.0, 680.0)
    place_prop(f"WW3_Env_BaseTree3_{side}", tree_mesh, unreal.Vector(bx + 2600.0 * fwd, 1550.0, 0), 210.0, 700.0)
    place_prop(f"WW3_Env_BaseTree4_{side}", tree2_mesh, unreal.Vector(bx + 2800.0 * fwd, -1650.0, 0), 70.0, 660.0)

level_sub.save_current_level()
unreal.log(f"[CoH3] Polished WW3_Main.umap: removed {removed} giant aprons, warmed desert concrete, added base trees & sandbags.")
