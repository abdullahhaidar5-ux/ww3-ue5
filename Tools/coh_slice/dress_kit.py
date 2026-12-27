"""Dress /Game/Maps/Slice/L_DesertStorm with the 35-piece modular desert kit
from /Game/Environment/Desert/Kit/Meshes/.

Layout:
  - West Compound (matching ref1): walled courtyard, gate, breached north wall + wire,
    2F intact house, 2F ruined house (with rubble-feathering decal), 1F courtyard house,
    wooden watchtower, sandbag walls & MG nest, containers, props.
  - Coalition Hesco Firebase / FOB (NW flat pad beside Team 0 start): Quonset hangar,
    2 GP tents, Hesco perimeter arc, sandbag MG nest, generator/ammo/jerrycans.
  - East Refinery (matching Oil/Industrial edge): vertical & horizontal tanks, pipe racks,
    tall flare stack, 20ft/40ft containers, Quonset shed, T-wall perimeter, drums/tire pile.
  - Frontline Czech hedgehogs & concertina wire flanking the wadi ford & approaches,
    leaving drivable lanes completely clear.
"""
from __future__ import annotations

import math
import sys

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import LEVEL_PATH, TerrainSampler, load_layout

KIT_MESH_DIR = "/Game/Environment/Desert/Kit/Meshes"
DECAL_MAT_DIR = "/Game/Environment/Desert/Materials"


def _load_kit(name: str) -> unreal.StaticMesh | None:
    p = f"{KIT_MESH_DIR}/{name}.{name}"
    asset = unreal.EditorAssetLibrary.load_asset(p)
    if not asset:
        asset = unreal.EditorAssetLibrary.load_asset(f"{KIT_MESH_DIR}/{name}")
    return asset if isinstance(asset, unreal.StaticMesh) else None


def _clear_old_kit() -> None:
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for act in list(eas.get_all_level_actors()):
        if act.get_actor_label().startswith(("Kit_", "Decal_Rubble_")):
            eas.destroy_actor(act)


def _place(
    cache: dict,
    sampler: TerrainSampler,
    mesh_name: str,
    label: str,
    folder: str,
    xm: float,
    ym: float,
    yaw_deg: float = 0.0,
    z_off_m: float = -0.04,
    scale: float = 1.0,
) -> unreal.Actor | None:
    if mesh_name not in cache:
        cache[mesh_name] = _load_kit(mesh_name)
    sm = cache[mesh_name]
    if not sm:
        print(f"WARN: Missing kit mesh {mesh_name}")
        return None
    zm = sampler.height_m(xm, ym) + z_off_m
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    act = eas.spawn_actor_from_object(
        sm,
        unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0),
        unreal.Rotator(pitch=0.0, yaw=yaw_deg, roll=0.0),
    )
    if act:
        act.set_actor_label(f"Kit_{label}")
        act.set_folder_path(folder)
        if abs(scale - 1.0) > 0.001:
            act.set_actor_scale3d(unreal.Vector(scale, scale, scale))
        smc = act.get_component_by_class(unreal.StaticMeshComponent)
        if smc:
            smc.set_editor_property("mobility", unreal.ComponentMobility.STATIC)
            smc.set_editor_property("cast_shadow", True)
    return act


def _place_decal(label: str, mat_name: str, sampler: TerrainSampler, xm: float, ym: float, yaw: float, length_cm: float, width_cm: float) -> None:
    mat = unreal.EditorAssetLibrary.load_asset(f"{DECAL_MAT_DIR}/{mat_name}")
    if not mat:
        return
    zm = sampler.height_m(xm, ym)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    da = eas.spawn_actor_from_class(
        unreal.DecalActor,
        unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0 + 40.0),
        unreal.Rotator(pitch=-90.0, yaw=yaw, roll=0.0),
    )
    da.set_actor_label(label)
    da.set_folder_path("Decals")
    dc = da.get_component_by_class(unreal.DecalComponent)
    if dc:
        dc.set_decal_material(mat)
        dc.set_editor_property("decal_size", unreal.Vector(400.0, width_cm * 0.5, length_cm * 0.5))
        dc.set_editor_property("fade_screen_size", 0.0)


def dress_all(sampler: TerrainSampler) -> int:
    _clear_old_kit()
    cache: dict = {}
    count = 0

    def put(mesh_name, label, folder, xm, ym, yaw=0.0, z_off=-0.04, scale=1.0):
        nonlocal count
        if _place(cache, sampler, mesh_name, label, folder, xm, ym, yaw, z_off, scale):
            count += 1

    # ============================================================
    # 1. WEST COMPOUND (ref1: x=-174..-136, y=-4..+28, flat pad!)
    #    Clear drivable lane through gates along y ~ 10..16
    # ============================================================
    fc = "Kit/Compound"
    # Corners (wall straight = 4.06 m along local Y, thick along local X)
    put("SM_CompoundWall_Corner", "C_NW", fc, -174.0, -4.0, yaw=0.0)
    put("SM_CompoundWall_Corner", "C_NE", fc, -136.0, -4.0, yaw=90.0)
    put("SM_CompoundWall_Corner", "C_SE", fc, -136.0, 28.0, yaw=180.0)
    put("SM_CompoundWall_Corner", "C_SW", fc, -174.0, 28.0, yaw=-90.0)

    # North wall (y=-4, along X -> rotate yaw=90) with Breach at x=-150
    for i, wx in enumerate([-170.8, -166.7, -162.6, -158.5, -154.4, -145.6, -141.5, -139.0]):
        put("SM_CompoundWall_Straight", f"C_WallN_{i}", fc, wx, -4.0, yaw=90.0)
    put("SM_CompoundWall_Breached", "C_WallN_Breach", fc, -150.0, -4.0, yaw=90.0)
    put("SM_ConcertinaWire_5m", "C_BreachWire", fc, -150.0, -7.2, yaw=90.0)

    # South wall (y=28, along X -> rotate yaw=90)
    for i, wx in enumerate([-170.8, -166.7, -162.6, -158.5, -154.4, -150.3, -146.2, -142.1, -139.0]):
        put("SM_CompoundWall_Straight", f"C_WallS_{i}", fc, wx, 28.0, yaw=-90.0)

    # West wall (x=-174, along Y -> yaw=0) with Gate gap at y=12..17
    for i, wy in enumerate([0.0, 4.1, 7.6, 20.4, 24.4]):
        put("SM_CompoundWall_Straight", f"C_WallW_{i}", fc, -174.0, wy, yaw=0.0)
    put("SM_CompoundWall_Gate", "C_GateW", fc, -174.0, 14.0, yaw=180.0, scale=1.22)

    # East wall (x=-136, along Y -> yaw=0) with main Gate facing East road at y=10..15
    for i, wy in enumerate([0.0, 4.1, 18.4, 22.5, 24.8]):
        put("SM_CompoundWall_Straight", f"C_WallE_{i}", fc, -136.0, wy, yaw=0.0)
    put("SM_CompoundWall_Gate", "C_GateE", fc, -136.0, 11.4, yaw=0.0, scale=1.25)

    # Buildings inside compound (matching ref1 silhouette!)
    put("SM_House2F_Ruined", "C_House2F_Ruined", fc, -165.0, 21.5, yaw=18.0, z_off=-0.06)
    put("SM_House2F_Intact", "C_House2F_Intact", fc, -165.5, 2.5, yaw=0.0, z_off=-0.06)
    put("SM_House1F_Courtyard", "C_House1F_Courtyard", fc, -145.5, 22.0, yaw=180.0, z_off=-0.06)
    put("SM_Watchtower_Wood", "C_Watchtower", fc, -140.5, 1.0, yaw=-35.0, z_off=-0.06)

    # Cover & props inside compound (dense ref1 courtyard clutter, leaving y=7..16 drive lane clear!)
    put("SM_Sandbag_MGNest", "C_MGNest", fc, -145.5, 4.2, yaw=18.0)
    put("SM_Sandbag_Curved", "C_Sandbag1", fc, -152.5, 2.5, yaw=15.0)
    put("SM_Sandbag_Straight", "C_Sandbag2", fc, -154.0, 18.5, yaw=82.0)
    put("SM_Sandbag_Straight", "C_Sandbag3", fc, -151.8, 18.9, yaw=88.0)
    put("SM_Sandbag_Straight", "C_Sandbag4", fc, -140.5, 20.8, yaw=4.0)
    put("SM_Prop_DrumCluster", "C_Drums1", fc, -144.0, -0.5, yaw=25.0)
    put("SM_Prop_DrumCluster", "C_Drums2", fc, -155.5, 25.0, yaw=118.0)
    put("SM_Prop_DrumCluster", "C_Drums3", fc, -138.8, 5.2, yaw=64.0)
    put("SM_Prop_AmmoCrates", "C_Ammo1", fc, -158.0, -0.8, yaw=8.0)
    put("SM_Prop_AmmoCrates", "C_Ammo2", fc, -142.8, 2.8, yaw=-22.0)
    put("SM_Prop_AmmoCrates", "C_Ammo3", fc, -151.5, 24.4, yaw=42.0)
    put("SM_Prop_PalletJerrycans", "C_Cans1", fc, -156.2, -1.2, yaw=14.0)
    put("SM_Prop_PalletJerrycans", "C_Cans2", fc, -143.2, 18.5, yaw=-35.0)
    put("SM_Prop_PalletJerrycans", "C_Cans3", fc, -169.8, 19.2, yaw=68.0)
    put("SM_Prop_Generator", "C_Gen1", fc, -169.0, 7.0, yaw=90.0)
    put("SM_Prop_SatDish", "C_SatDish", fc, -160.2, 6.2, yaw=40.0)
    put("SM_Prop_TirePile", "C_Tires1", fc, -141.5, 17.5, yaw=10.0)
    put("SM_Prop_TirePile", "C_Tires2", fc, -170.2, 24.5, yaw=52.0)
    put("SM_Hesco_Single", "C_Hesco1", fc, -139.2, 16.5, yaw=0.0)
    put("SM_Hesco_Single", "C_Hesco2", fc, -139.2, 18.1, yaw=8.0)
    put("SM_Hesco_Single", "C_Hesco3", fc, -156.8, 5.5, yaw=12.0)
    put("SM_Container20_Tan", "C_Cont20_Out", fc, -158.0, 32.0, yaw=0.0)
    put("SM_Container20_RustRed", "C_Cont20_Out2", fc, -165.0, 32.2, yaw=4.0)
    put("SM_Container20_Green", "C_Cont20_Yard", fc, -144.2, -7.2, yaw=90.0)

    # Debris / rubble rock piles & wood/branch clutter around ruined house & breached wall (ref1 feel!)
    rubble_rock_paths = [
        "/Game/Environment/Desert/Meshes/Props/rocks/namaqualand_rocks_01_2k/namaqualand_rocks_01_2k/StaticMeshes/namaqualand_rocks_02_a",
        "/Game/Environment/Desert/Meshes/Props/rocks/namaqualand_rocks_01_2k/namaqualand_rocks_01_2k/StaticMeshes/namaqualand_rocks_02_d",
    ]
    plank_paths = [
        "/Game/Environment/Desert/Meshes/Props/scrub/dry_branches_medium_01_2k/dry_branches_medium_01_2k/StaticMeshes/dry_branches_medium_01_a",
        "/Game/Environment/Desert/Meshes/Props/scrub/dry_branches_medium_01_2k/dry_branches_medium_01_2k/StaticMeshes/dry_branches_medium_01_b",
    ]
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    rubble_spots = [
        (-160.2, 21.0, 2.2), (-159.4, 22.8, 1.8), (-161.8, 17.6, 2.4), (-163.0, 25.0, 2.0),
        (-150.2, -2.5, 2.3), (-148.5, -5.4, 2.0), (-152.0, -4.8, 1.9), (-146.8, -2.8, 1.5),
        (-141.0, 25.4, 1.8), (-168.5, -2.0, 1.6), (-156.5, 19.6, 1.4),
    ]
    for ri, (rx, ry, sc) in enumerate(rubble_spots):
        rp = rubble_rock_paths[ri % len(rubble_rock_paths)]
        rsm = unreal.EditorAssetLibrary.load_asset(rp)
        if isinstance(rsm, unreal.StaticMesh):
            rz = sampler.height_m(rx, ry) - 0.04
            ra = eas.spawn_actor_from_object(rsm, unreal.Vector(rx * 100.0, ry * 100.0, rz * 100.0), unreal.Rotator(pitch=0.0, yaw=ri * 53.0, roll=0.0))
            if ra:
                ra.set_actor_label(f"Kit_Rubble_{ri}")
                ra.set_folder_path(fc)
                ra.set_actor_scale3d(unreal.Vector(sc, sc, sc * 0.85))
    plank_spots = [
        (-159.8, 19.2, 28.0, 2.2), (-162.4, 20.4, 114.0, 2.0), (-149.4, -1.8, 62.0, 2.1),
        (-151.6, -5.8, 18.0, 1.8), (-147.0, 24.5, 88.0, 1.9), (-167.2, 17.8, 145.0, 1.8),
    ]
    for pi, (px, py, pyaw, sc) in enumerate(plank_spots):
        pp = plank_paths[pi % len(plank_paths)]
        psm = unreal.EditorAssetLibrary.load_asset(pp)
        if isinstance(psm, unreal.StaticMesh):
            pz = sampler.height_m(px, py) + 0.01
            pa = eas.spawn_actor_from_object(psm, unreal.Vector(px * 100.0, py * 100.0, pz * 100.0), unreal.Rotator(pitch=0.0, yaw=pyaw, roll=0.0))
            if pa:
                pa.set_actor_label(f"Kit_DebrisWood_{pi}")
                pa.set_folder_path(fc)
                pa.set_actor_scale3d(unreal.Vector(sc, sc, sc * 0.65))

    # Burnt technical / car hulk outside breached wall / compound SE edge (ref1/ref7 storytelling!)
    hulk_sm = unreal.EditorAssetLibrary.load_asset("/Game/Assets/BakedModels/technical/technical/StaticMeshes/technical")
    if isinstance(hulk_sm, unreal.StaticMesh):
        m_char_path = "/Game/Environment/Desert/Materials/M_BurntHulk"
        if not unreal.EditorAssetLibrary.does_asset_exist(m_char_path):
            m_char = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_BurntHulk", "/Game/Environment/Desert/Materials", unreal.Material, unreal.MaterialFactoryNew())
            c_col = unreal.MaterialEditingLibrary.create_material_expression(m_char, unreal.MaterialExpressionConstant3Vector, 0, -100)
            c_col.set_editor_property("constant", unreal.LinearColor(0.06, 0.05, 0.045, 1.0))
            unreal.MaterialEditingLibrary.connect_material_property(c_col, "", unreal.MaterialProperty.MP_BASE_COLOR)
            c_r = unreal.MaterialEditingLibrary.create_material_expression(m_char, unreal.MaterialExpressionConstant, 0, 60)
            c_r.set_editor_property("r", 0.94)
            unreal.MaterialEditingLibrary.connect_material_property(c_r, "", unreal.MaterialProperty.MP_ROUGHNESS)
            c_m = unreal.MaterialEditingLibrary.create_material_expression(m_char, unreal.MaterialExpressionConstant, 0, 140)
            c_m.set_editor_property("r", 0.15)
            unreal.MaterialEditingLibrary.connect_material_property(c_m, "", unreal.MaterialProperty.MP_METALLIC)
            unreal.MaterialEditingLibrary.recompile_material(m_char)
            unreal.EditorAssetLibrary.save_loaded_asset(m_char)
        else:
            m_char = unreal.EditorAssetLibrary.load_asset(m_char_path)
        for hi, (hx, hy, hyaw, hpitch, hroll) in enumerate([(-127.0, -9.0, 38.0, 3.0, -6.0), (-52.0, -18.0, -142.0, -4.0, 8.0)]):
            hz = sampler.height_m(hx, hy) - 0.10
            ha = eas.spawn_actor_from_object(hulk_sm, unreal.Vector(hx * 100.0, hy * 100.0, hz * 100.0), unreal.Rotator(pitch=hpitch, yaw=hyaw, roll=hroll))
            if ha:
                ha.set_actor_label(f"Kit_BurntHulk_{hi}")
                ha.set_folder_path("Kit/Wrecks")
                hsmc = ha.get_component_by_class(unreal.StaticMeshComponent)
                if hsmc and isinstance(m_char, unreal.Material):
                    for si in range(hsmc.get_num_materials()):
                        hsmc.set_material(si, m_char)
                _place_decal(f"Decal_Rubble_Wreck_{hi}", "M_Decal_Scorch", sampler, hx, hy, hyaw, 720.0, 620.0)
                count += 1

    # Feather ruined house rubble and wall breach into packed dirt
    _place_decal("Decal_Rubble_RuinedHouse", "M_Decal_Scorch", sampler, -160.5, 22.0, 32.0, 1080.0, 1080.0)
    _place_decal("Decal_Rubble_Breach", "M_Decal_Crater", sampler, -150.0, -3.5, 102.0, 780.0, 720.0)

    # ============================================================
    # 2. COALITION HESCO FIREBASE / FOB (NW flat pad beside Team 0 start)
    # ============================================================
    ff = "Kit/FOB"
    put("SM_Hangar_Quonset", "FOB_Quonset", ff, -189.0, -17.0, yaw=-8.0, z_off=-0.06)
    put("SM_Tent_GPMedium", "FOB_Tent1", ff, -165.0, -21.0, yaw=4.0, z_off=-0.06)
    put("SM_Tent_GPMedium", "FOB_Tent2", ff, -150.0, -21.0, yaw=-5.0, z_off=-0.06)
    # Hesco perimeter arc facing East/North (ref4 feel!)
    for i, hx in enumerate([-194.0, -189.8, -185.6, -181.4, -177.2, -173.0, -168.8, -164.6, -160.4, -156.2, -152.0, -147.8, -143.6]):
        put("SM_Hesco_Row3", f"FOB_HescoN_{i}", ff, hx, -29.5, yaw=90.0)
    put("SM_Hesco_Corner", "FOB_HescoC_NE", ff, -140.2, -28.0, yaw=90.0)
    put("SM_Hesco_Row3", "FOB_HescoE_0", ff, -138.8, -23.5, yaw=0.0)
    put("SM_Hesco_Row3", "FOB_HescoE_1", ff, -138.8, -19.5, yaw=0.0)
    put("SM_Hesco_Corner", "FOB_HescoC_NW", ff, -197.5, -28.0, yaw=0.0)
    put("SM_Sandbag_MGNest", "FOB_MGNest", ff, -142.2, -14.0, yaw=0.0)
    put("SM_Container20_Green", "FOB_Cont20", ff, -198.0, -7.0, yaw=90.0)
    put("SM_Prop_Generator", "FOB_Gen", ff, -178.0, -19.0, yaw=0.0)
    put("SM_Prop_AmmoCrates", "FOB_Ammo", ff, -157.5, -14.0, yaw=20.0)
    put("SM_Prop_PalletJerrycans", "FOB_Cans", ff, -172.0, -15.0, yaw=-15.0)
    put("SM_Prop_DrumCluster", "FOB_Drums", ff, -182.0, -25.0, yaw=50.0)

    # ============================================================
    # 3. EAST REFINERY (cx=180, cy=-15, flat pad x:120..240, y:-63..+33)
    #    Keep main road lane clear around y = -22..-8
    # ============================================================
    fr = "Kit/Refinery"
    # Tank farm (North side)
    put("SM_Refinery_TankVert", "Ref_TankV1", fr, 152.0, -45.0, yaw=0.0, z_off=-0.08)
    put("SM_Refinery_TankVert", "Ref_TankV2", fr, 165.0, -45.0, yaw=40.0, z_off=-0.08)
    put("SM_Refinery_TankVert", "Ref_TankV3", fr, 178.0, -45.0, yaw=120.0, z_off=-0.08)
    put("SM_Refinery_PipeRack_10m", "Ref_Pipe1", fr, 158.0, -35.0, yaw=90.0, z_off=-0.06)
    put("SM_Refinery_PipeRack_10m", "Ref_Pipe2", fr, 168.5, -35.0, yaw=90.0, z_off=-0.06)
    put("SM_Refinery_PipeRack_10m", "Ref_Pipe3", fr, 179.0, -35.0, yaw=90.0, z_off=-0.06)
    put("SM_Refinery_TankHoriz", "Ref_TankH1", fr, 198.0, -44.0, yaw=0.0, z_off=-0.06)
    put("SM_Refinery_TankHoriz", "Ref_TankH2", fr, 198.0, -36.0, yaw=0.0, z_off=-0.06)
    put("SM_Refinery_FlareStack", "Ref_FlareStack", fr, 218.0, -46.0, yaw=0.0, z_off=-0.08)

    # Yard & Containers (South side)
    put("SM_Hangar_Quonset", "Ref_Hangar", fr, 198.0, 12.0, yaw=180.0, z_off=-0.06)
    put("SM_Container40_RustRed", "Ref_C40_Red", fr, 154.0, 6.0, yaw=0.0)
    put("SM_Container40_Tan", "Ref_C40_Tan", fr, 154.0, 10.2, yaw=2.0)
    put("SM_Container20_Green", "Ref_C20_Grn", fr, 171.0, 18.0, yaw=90.0)
    put("SM_Container20_RustRed", "Ref_C20_Red", fr, 175.2, 18.0, yaw=90.0)
    put("SM_Container20_Tan", "Ref_C20_Tan", fr, 162.0, -28.0, yaw=0.0)
    put("SM_Watchtower_Wood", "Ref_Watchtower", fr, 134.0, -29.0, yaw=160.0, z_off=-0.06)
    put("SM_Prop_DrumCluster", "Ref_Drums1", fr, 165.0, 2.0, yaw=12.0)
    put("SM_Prop_DrumCluster", "Ref_Drums2", fr, 184.0, -32.0, yaw=70.0)
    put("SM_Prop_Generator", "Ref_Gen", fr, 182.0, 8.0, yaw=90.0)
    put("SM_Prop_TirePile", "Ref_Tires", fr, 146.0, 14.0, yaw=0.0)
    put("SM_Prop_PalletJerrycans", "Ref_Cans", fr, 177.0, 4.0, yaw=35.0)
    put("SM_Prop_SatDish", "Ref_SatDish", fr, 206.0, -32.0, yaw=140.0)

    # T-Walls flanking refinery entrance (leaving wide road gap y=-20..-4!)
    for i, wy in enumerate([-52.0, -48.0, -44.0, -40.0, -36.0, -32.0, -26.0, 2.0, 6.0, 10.0, 14.0, 18.0]):
        put("SM_TWall_360", f"Ref_TWall_{i}", fr, 127.0, wy, yaw=0.0)

    # Oil decals under tank farm
    _place_decal("Decal_Rubble_RefOil1", "M_Decal_OilStain", sampler, 165.0, -38.0, 15.0, 720.0, 600.0)
    _place_decal("Decal_Rubble_RefOil2", "M_Decal_OilStain", sampler, 198.0, -40.0, 110.0, 640.0, 540.0)

    # ============================================================
    # 4. FRONTLINE HEDGEHOGS & CONCERTINA WIRE (clear central road lane!)
    # ============================================================
    fl = "Kit/Frontline"
    # North of wadi ford
    for i, (hx, hy) in enumerate([(-28.0, 0.0), (-23.0, -3.5), (-18.0, -6.5), (-13.0, -3.0), (-8.0, 0.5)]):
        put("SM_CzechHedgehog", f"FL_HedgeN_{i}", fl, hx, hy, yaw=i * 29.0, z_off=-0.05)
    put("SM_ConcertinaWire_5m", "FL_WireN_1", fl, -20.5, -1.5, yaw=22.0)
    put("SM_ConcertinaWire_5m", "FL_WireN_2", fl, -14.5, 0.5, yaw=14.0)

    # South of wadi ford
    for i, (hx, hy) in enumerate([(-24.0, 36.0), (-18.5, 38.5), (-12.5, 37.0), (-6.5, 39.5), (-0.5, 37.5)]):
        put("SM_CzechHedgehog", f"FL_HedgeS_{i}", fl, hx, hy, yaw=i * 37.0 + 11.0, z_off=-0.05)
    put("SM_ConcertinaWire_5m", "FL_WireS_1", fl, -16.0, 35.0, yaw=84.0)
    put("SM_ConcertinaWire_5m", "FL_WireS_2", fl, -9.0, 36.0, yaw=96.0)
    put("SM_Sandbag_MGNest", "FL_MGNest_Ford", fl, -40.0, 32.0, yaw=15.0)
    put("SM_Sandbag_Curved", "FL_Sandbag_East", fl, 42.0, 8.0, yaw=172.0)

    # Flanking East compound gate (outside road y=6..18)
    put("SM_TWall_360", "FL_CompTWallN", fl, -124.0, 1.5, yaw=18.0)
    put("SM_TWall_360", "FL_CompTWallS", fl, -124.0, 21.5, yaw=-15.0)
    put("SM_CzechHedgehog", "FL_CompHedge1", fl, -118.0, 2.0, yaw=15.0, z_off=-0.05)
    put("SM_CzechHedgehog", "FL_CompHedge2", fl, -118.0, 21.0, yaw=52.0, z_off=-0.05)

    # Oasis southern perimeter forward line
    put("SM_Sandbag_Curved", "FL_Oasis_SB", fl, 6.0, -134.0, yaw=-95.0)
    put("SM_CzechHedgehog", "FL_Oasis_H1", fl, 14.0, -132.0, yaw=20.0, z_off=-0.05)
    put("SM_CzechHedgehog", "FL_Oasis_H2", fl, 19.0, -133.5, yaw=45.0, z_off=-0.05)
    put("SM_ConcertinaWire_5m", "FL_Oasis_W1", fl, 24.0, -134.0, yaw=90.0)

    print(f"Dressed L_DesertStorm with {count} kit pieces.")
    return count


def main() -> None:
    print("=== DRESS KIT START ===")
    layout = load_layout()
    sampler = TerrainSampler(layout)
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    dress_all(sampler)
    lvl_sub.save_current_level()
    print("=== DRESS KIT END ===")


if __name__ == "__main__":
    main()
