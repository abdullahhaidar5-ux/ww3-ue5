"""Resize b3_RefCam_1.png (1600x900) to crisp 1280x720 T_Preview_desertstorm.png via Blender."""
import os
import bpy

SRC = r"C:\WW3_Build\Saved\Screenshots\CohSlice\b3_RefCam_1.png"
DST = r"C:\WW3_Build\Tools\coh_slice\generated\T_Preview_desertstorm.png"
if not os.path.isfile(SRC):
    SRC = r"C:\WW3_Build\Saved\Screenshots\CohSlice\a2b_RefCam_1.png"
img = bpy.data.images.load(SRC)
img.scale(1280, 720)
img.filepath_raw = DST
img.file_format = "PNG"
img.save()
print(f"Saved preview {DST} from {SRC} ({os.path.getsize(DST)} bytes)")
