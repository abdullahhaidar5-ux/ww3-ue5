"""Polishes UH-60 Black Hawk, Mi-8 Hip, and T-72 PBR finishes to match ww3rts.pages.dev step_22 realism."""
import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary

OVERRIDES = {
    "MI_Baked_m_uh60_": (unreal.LinearColor(0.20, 0.24, 0.19, 1.0), 0.72, 0.50, 0.86, 0.22),
    "MI_Baked_m_mi8_":  (unreal.LinearColor(0.28, 0.34, 0.24, 1.0), 0.85, 0.54, 0.88, 0.20),
    "MI_Baked_m_t72_":  (unreal.LinearColor(0.34, 0.38, 0.28, 1.0), 0.95, 0.58, 0.90, 0.16),
    "MI_Baked_b_radar_":(unreal.LinearColor(0.46, 0.48, 0.45, 1.0), 1.05, 0.56, 0.88, 0.28),
    "MI_Baked_b_barr_me_":(unreal.LinearColor(0.62, 0.56, 0.45, 1.0), 1.05, 0.72, 0.95, 0.06),
}

updated = 0
for a in eal.list_assets("/Game/Assets/BakedModels/Materials", recursive=False, include_folder=False):
    pkg = a.split(".")[0]
    name = pkg.split("/")[-1]
    for pref, (col, boost, rmin, rmax, met) in OVERRIDES.items():
        if name.startswith(pref):
            mi = eal.load_asset(pkg)
            if isinstance(mi, unreal.MaterialInstanceConstant):
                mel.set_material_instance_vector_parameter_value(mi, "TintColor", col)
                mel.set_material_instance_scalar_parameter_value(mi, "BrightnessBoost", boost)
                mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMin", rmin)
                mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMax", rmax)
                mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", met)
                mel.update_material_instance(mi)
                eal.save_asset(pkg)
                updated += 1
            break

unreal.log(f"[WW3 Polish] Refined {updated} hero PBR material instances (UH-60, Mi-8, T-72, b_radar, b_barr_me).")
