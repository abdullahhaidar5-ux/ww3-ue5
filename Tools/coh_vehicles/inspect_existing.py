"""Render quick contact sheet of existing vehicle GLBs to judge reuse vs rebuild."""
import math
import os
import bpy
from mathutils import Vector

OUT_IMG = r"C:\WW3_Build\Tools\coh_vehicles\previews\_existing_vehicles_audit.png"
os.makedirs(os.path.dirname(OUT_IMG), exist_ok=True)

ITEMS = [
    ("MBT_West_HD", r"C:\WW3_Build\_Staging\Converted\Cycle6_Units\SM_WW3_Unit_MBT_West_HD.glb"),
    ("MBT_East_HD", r"C:\WW3_Build\_Staging\Converted\Cycle6_Units\SM_WW3_Unit_MBT_East_HD.glb"),
    ("IFV_HD", r"C:\WW3_Build\_Staging\Converted\Cycle5_Units\SM_WW3_Unit_IFV_HD.glb"),
    ("MilTechnical_HD", r"C:\WW3_Build\_Staging\Converted\Cycle3_Vehicles\SM_WW3_Unit_MilTechnical_HD.glb"),
    ("JLTV_MRAP_HD", r"C:\WW3_Build\_Staging\Converted\Cycle6_Units\SM_WW3_Unit_JLTV_MRAP_HD.glb"),
    ("m_abrams_split", r"C:\WW3_Build\_Staging\Converted\Turrets\m_abrams_hull.glb"),
    ("m_t72_split", r"C:\WW3_Build\_Staging\Converted\Turrets\m_t72_hull.glb"),
    ("m_t55", r"C:\WW3_Build\_Staging\Converted\Models\m_t55.glb"),
    ("m_humvee", r"C:\WW3_Build\_Staging\Converted\Models\m_humvee.glb"),
    ("m_hilux", r"C:\WW3_Build\_Staging\Converted\Models\m_hilux.glb"),
]

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "BLENDER_EEVEE"
scene.render.resolution_x = 1600
scene.render.resolution_y = 800
scene.render.image_settings.file_format = "PNG"
scene.view_settings.view_transform = "AgX"

# Ground
bpy.ops.mesh.primitive_plane_add(size=120, location=(0, 0, 0))
g = bpy.context.active_object
gm = bpy.data.materials.new("Sand")
gm.use_nodes = True
gm.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.58, 0.45, 0.30, 1)
gm.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 0.92
g.data.materials.append(gm)

# Light
bpy.ops.object.light_add(type="SUN", location=(0, 0, 20), rotation=(math.radians(48), math.radians(15), math.radians(-35)))
sun = bpy.context.active_object
sun.data.energy = 3.5
sun.data.color = (1.0, 0.93, 0.80)
w = bpy.data.worlds.new("W")
scene.world = w
w.use_nodes = True
bg = w.node_tree.nodes["Background"]
bg.inputs["Color"].default_value = (0.45, 0.56, 0.72, 1)
bg.inputs["Strength"].default_value = 0.8

cols = 5
dx = 12.0
dy = 12.0
for idx, (label, path) in enumerate(ITEMS):
    r, c = divmod(idx, cols)
    tx = (c - 2.0) * dx
    ty = (0.5 - r) * dy
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=path)
    if label == "m_abrams_split":
        bpy.ops.import_scene.gltf(filepath=r"C:\WW3_Build\_Staging\Converted\Turrets\m_abrams_turret.glb")
    elif label == "m_t72_split":
        bpy.ops.import_scene.gltf(filepath=r"C:\WW3_Build\_Staging\Converted\Turrets\m_t72_turret.glb")
    new_objs = [o for o in bpy.data.objects if o not in before and o.type == "MESH"]
    if not new_objs:
        continue
    # Compute combined world bbox
    bpy.context.view_layer.update()
    pts = [o.matrix_world @ Vector(corner) for o in new_objs for corner in o.bound_box]
    mn = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
    mx = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
    sz = mx - mn
    max_dim = max(sz.x, sz.y, sz.z, 1e-4)
    sc = 8.0 / max_dim if max_dim > 15 or max_dim < 1.0 else 1.0
    if label == "m_abrams_split":
        # put turret on top roughly
        pass
    cx = (mn.x + mx.x) * 0.5
    cy = (mn.y + mx.y) * 0.5
    cz = mn.z
    parent = bpy.data.objects.new(label, None)
    scene.collection.objects.link(parent)
    for o in new_objs:
        if o.parent is None or o.parent not in new_objs:
            wm = o.matrix_world.copy()
            o.parent = parent
            o.matrix_world = wm
    parent.scale = (sc, sc, sc)
    parent.location = (tx - cx * sc, ty - cy * sc, -cz * sc)
    print(f"Loaded {label}: raw_size=({sz.x:.2f},{sz.y:.2f},{sz.z:.2f}) scale={sc:.4f}")

# Camera elevated front-3/4 view covering all 10
cam_data = bpy.data.cameras.new("Cam")
cam_data.lens = 38
cam_obj = bpy.data.objects.new("Cam", cam_data)
scene.collection.objects.link(cam_obj)
cam_obj.location = (0, -40, 26)
direction = Vector((0, 0, 1.0)) - cam_obj.location
cam_obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
scene.camera = cam_obj

scene.render.filepath = OUT_IMG
bpy.ops.render.render(write_still=True)
print("Saved", OUT_IMG)
