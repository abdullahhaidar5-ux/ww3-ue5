"""Probe UE 5.8 Python APIs for Landscape, RVT, PCG, Decals, and HighResShot."""
import unreal

def show_attrs(obj, label, keywords):
    found = [a for a in dir(obj) if any(k in a.lower() for k in keywords)]
    print(f"[{label}] {len(found)} matches:")
    for f in found[:80]:
        print("  ", f)

print("=== UE5.8 API PROBE START ===")
for name in [
    "Landscape",
    "LandscapeProxy",
    "LandscapeEditorSubsystem",
    "LandscapeSubsystem",
    "LandscapeHeightmapFileFormat",
    "RuntimeVirtualTexture",
    "RuntimeVirtualTextureVolume",
    "VirtualTextureBuilder",
    "MaterialExpressionRuntimeVirtualTextureOutput",
    "MaterialExpressionRuntimeVirtualTextureSample",
    "MaterialExpressionLandscapeLayerBlend",
    "MaterialExpressionLandscapeLayerCoords",
    "MaterialExpressionWorldPosition",
    "MaterialExpressionVertexNormalWS",
    "PCGGraph",
    "PCGVolume",
    "PCGComponent",
    "PCGSurfaceSamplerSettings",
    "PCGStaticMeshSpawnerSettings",
    "PCGDensityFilterSettings",
    "PCGTransformPointsSettings",
    "PCGGetLandscapeSettings",
    "PCGBoundsModifierSettings",
    "DecalActor",
    "SplineComponent",
    "SplineMeshComponent",
]:
    exists = hasattr(unreal, name)
    print(f"  unreal.{name}: {exists}")

show_attrs(unreal.EditorLevelLibrary, "EditorLevelLibrary", ["load", "new", "save", "spawn"])
show_attrs(unreal.LevelEditorSubsystem, "LevelEditorSubsystem", ["load", "new", "save"])
if hasattr(unreal, "LandscapeEditorSubsystem"):
    sub = unreal.get_editor_subsystem(unreal.LandscapeEditorSubsystem)
    print("  LandscapeEditorSubsystem instance:", sub)
    show_attrs(sub, "LandscapeEditorSubsystem", ["height", "import", "create", "landscape", "layer", "edit", "brush", "export", "size"])
if hasattr(unreal, "LandscapeProxy"):
    show_attrs(unreal.LandscapeProxy, "LandscapeProxy", ["height", "import", "render", "virtual", "material", "spline", "export"])
if hasattr(unreal, "Landscape"):
    show_attrs(unreal.Landscape, "Landscape", ["height", "import", "create", "virtual", "material", "spline"])
if hasattr(unreal, "LandscapeEditorLibrary"):
    show_attrs(unreal.LandscapeEditorLibrary, "LandscapeEditorLibrary", ["height", "import", "create", "landscape"])

# Also check HighResShot helpers
if hasattr(unreal, "AutomationLibrary"):
    show_attrs(unreal.AutomationLibrary, "AutomationLibrary", ["shot", "screen", "camera", "capture"])

print("=== CHECK PLUGINS ===")
for p in ["PCG", "Water", "Landscape"]:
    print(f"  has {p}?", any(p.lower() in n.lower() for n in dir(unreal)))

print("=== UE5.8 API PROBE END ===")
