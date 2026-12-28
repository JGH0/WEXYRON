#!/usr/bin/env python3
"""Optional Blender batch decimation for the heavy extracted prop models.

Run after tools/extract_props.py when Blender is available:
    python3 tools/decimate_props.py

Only the medieval ruins and subway shells are reduced; forest foliage uses
alpha cards, and the rock pack's overlapping shells break under Blender's
collapse decimator, so both are left at full geometry.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BLENDER_SCRIPT = r'''
import bpy, sys
src, dst, ratio = sys.argv[-3], sys.argv[-2], float(sys.argv[-1])
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=src)
for obj in list(bpy.context.scene.objects):
    if obj.type == 'MESH':
        dec = obj.modifiers.new(name='Decimate', type='DECIMATE')
        dec.decimate_type = 'COLLAPSE'
        dec.ratio = ratio
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.select_all(action='DESELECT')
        obj.select_set(True)
        bpy.ops.object.modifier_apply(modifier=dec.name)
bpy.ops.export_scene.gltf(
    filepath=dst, export_format='GLB', export_apply=True,
    export_materials='EXPORT', export_image_format='AUTO',
    export_normals=True, export_texcoords=True, export_tangents=False)
'''

RATIOS = {
    "medieval": 0.20,
    "subway": 0.30,
}


def main():
    tmp_script = "/tmp/wexyron_decimate.py"
    with open(tmp_script, "w") as f:
        f.write(BLENDER_SCRIPT)
    base = os.path.join(ROOT, "assets", "models", "props")
    for category, ratio in RATIOS.items():
        folder = os.path.join(base, category)
        if not os.path.isdir(folder):
            continue
        for name in sorted(os.listdir(folder)):
            if not name.endswith(".glb"):
                continue
            src = os.path.join(folder, name)
            if category == "rocks" and os.path.getsize(src) < 180_000:
                continue
            dst = src + ".tmp.glb"
            subprocess.run(["blender", "-b", "--python", tmp_script, "--",
                            src, dst, str(ratio)], check=True,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            os.replace(dst, src)
            print("decimated", category + "/" + name)


if __name__ == "__main__":
    main()
