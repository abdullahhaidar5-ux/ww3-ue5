import unreal

eal = unreal.EditorAssetLibrary
paths = [
    "/Game/ImportedFromBrowser/Models/sol_m/sol_m/SkeletalMeshes/sol_m",
    "/Game/ImportedFromBrowser/Models/sol_e/sol_e/SkeletalMeshes/sol_e",
    "/Game/ImportedFromBrowser/Models/sol_w/sol_w/SkeletalMeshes/sol_w",
    "/Game/ImportedFromBrowser/Models/soldier/SkeletalMeshes/Soldat",
    "/Game/ImportedFromBrowser/Models/m_t72/m_t72/StaticMeshes/m_t72",
    "/Game/ImportedFromBrowser/Models/m_abrams/m_abrams/StaticMeshes/m_abrams",
    "/Game/ImportedFromBrowser/Models/b_barr_me/b_barr_me/StaticMeshes/DESERT_HOUSE_01_BRICKS_23_0",
]
for p in paths:
    a = eal.load_asset(p)
    if not a:
        unreal.log(f"[SOL_AUDIT] MISSING: {p}")
        continue
    b = a.get_bounds() if hasattr(a, "get_bounds") else a.get_imported_bounds()
    unreal.log(f"[SOL_AUDIT] {p.split('/')[-1]} ({a.get_class().get_name()}) ext=({b.box_extent.x:.2f},{b.box_extent.y:.2f},{b.box_extent.z:.2f}) org=({b.origin.x:.2f},{b.origin.y:.2f},{b.origin.z:.2f})")
