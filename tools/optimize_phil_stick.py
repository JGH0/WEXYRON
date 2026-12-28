#!/usr/bin/env python3
"""Prepare the Phil the Stick (Stickbug) boss model for the game runtime.

The CC-BY "Stickbug (Animated) - PSX Analog Creature" export by RunBun Studios
is already lightweight (980 triangles, 35 bones, 1.9 MB), but this script:
  * strips the Sketchfab action prefix from clip names
    (Creature_Rig|Idle -> Idle, etc.),
  * switches all texture samplers to nearest/point filtering for the PSX look,
  * scales the root by 1.8 / 2.6 so the 2.6 m creature uses the same scaled
    character convention as the other undead models,
  * detaches the skinned mesh to an identity scene root so the runtime's
    skinning path renders it upright instead of lying flat,
  * preserves the embedded CC-BY attribution metadata.

Run from the project root:
    python3 tools/optimize_phil_stick.py tmp/phil_the_stick.glb \
        assets/models/undead_phil_the_stick.glb
"""
import json
import os
import struct
import sys


def load_glb(path):
    with open(path, "rb") as f:
        magic, version, length = struct.unpack("<4sII", f.read(12))
        if magic != b"glTF" or version != 2:
            raise ValueError("not a glTF 2.0 binary")
        json_len, json_type = struct.unpack("<II", f.read(8))
        if json_type != 0x4E4F534A:
            raise ValueError("missing JSON chunk")
        doc = json.loads(f.read(json_len).decode("utf-8").rstrip("\x00 \t\r\n"))
        bin_len, bin_type = struct.unpack("<II", f.read(8))
        if bin_type != 0x004E4942:
            raise ValueError("missing BIN chunk")
        binary = f.read(bin_len)
    return doc, binary


def write_glb(path, doc, binary):
    json_bytes = json.dumps(doc, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    while len(json_bytes) % 4:
        json_bytes += b" "
    while len(binary) % 4:
        binary += b"\x00"
    total = 12 + 8 + len(json_bytes) + 8 + len(binary)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, total))
        f.write(struct.pack("<II", len(json_bytes), 0x4E4F534A))
        f.write(json_bytes)
        f.write(struct.pack("<II", len(binary), 0x004E4942))
        f.write(binary)


def optimize(src_path, dst_path):
    doc, binary = load_glb(src_path)
    # Rename Sketchfab action tracks to the runtime clip names.
    for anim in doc.get("animations", []):
        name = anim.get("name", "")
        if "|" in name:
            name = name.rsplit("|", 1)[-1]
        anim["name"] = name
    # PSX-style nearest/point filtering.
    for sampler in doc.get("samplers", []):
        sampler["magFilter"] = 9728   # NEAREST
        sampler["minFilter"] = 9728   # NEAREST
    # The source hierarchy puts the skinned mesh under rotated rig nodes.
    # The runtime skinning path expects skinned vertices to already be in
    # world/upright space (it does not re-apply the mesh node transform), and
    # standard glTF viewers ignore a skinned mesh node's transform anyway.
    # Detach the mesh node to an unscaled scene root so its global transform
    # is identity while the joint chain keeps the upright pose and scale.
    nodes = doc["nodes"]
    mesh_nodes = [i for i, n in enumerate(nodes) if "mesh" in n]
    scene_roots = doc["scenes"][doc.get("scene", 0)]["nodes"]
    for mesh_node in mesh_nodes:
        for n in nodes:
            if mesh_node in n.get("children", []):
                n["children"].remove(mesh_node)
        if mesh_node not in scene_roots:
            scene_roots.append(mesh_node)
        for key in ("matrix", "translation", "rotation", "scale"):
            nodes[mesh_node].pop(key, None)

    # Normalize the 2.6 m source model to the 1.8 m character bind height;
    # undead::def(PHIL).scale then brings it back to ~2.6 m in game.
    root = doc["nodes"][0]
    if "matrix" in root:
        m = root["matrix"]
        s = 1.8 / 2.6
        for col in range(3):
            for row in range(3):
                m[col * 4 + row] *= s
    else:
        s = root.get("scale", [1.0, 1.0, 1.0])
        root["scale"] = [s[0] * 1.8 / 2.6, s[1] * 1.8 / 2.6, s[2] * 1.8 / 2.6]
    doc.setdefault("asset", {}).setdefault("extras", {})
    doc["asset"]["extras"]["optimized_for_wexyron"] = (
        "clip names normalized, nearest texture filtering, root scaled to 1.8m bind height, skinned mesh detached to identity scene root"
    )
    write_glb(dst_path, doc, binary)
    print("optimized %s -> %s (%d bytes, %d clips)" % (
        src_path, dst_path, os.path.getsize(dst_path), len(doc.get("animations", []))))


def main(argv):
    src = argv[0] if len(argv) > 0 else "tmp/phil_the_stick.glb"
    dst = argv[1] if len(argv) > 1 else "assets/models/undead_phil_the_stick.glb"
    optimize(src, dst)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
