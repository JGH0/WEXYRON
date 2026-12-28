#!/usr/bin/env python3
"""
Generate the game's Blockbench-style box models as glTF 2.0 binary (.glb).

The game used to draw the player, the bomb and every first-person weapon from
procedural boxes. This script bakes the same box layout into real glTF assets:

    assets/models/player.glb            skinned humanoid + idle/walk/shoot/death
    assets/models/bomb.glb              C4 prop + animated blinking light
    assets/models/weapon_pistol.glb     weapon models (no hands/arms)
    assets/models/weapon_shotgun.glb
    assets/models/weapon_sniper.glb
    assets/models/weapon_grenade.glb
    assets/models/weapon_flashbang.glb
    assets/models/weapon_rpg.glb
    assets/models/weapon_gatling.glb
    assets/models/weapon_ap_mine.glb
    assets/models/weapon_flamethrower.glb

It is intentionally dependency-free: a tiny glTF writer (buffers, bufferViews,
accessors, meshes, materials, skins, animations) on top of the Python standard
library. Re-run it after editing the box lists:

    python3 tools/gen_gltf_models.py

Existing files that were not written by this generator (for example a
Blender-exported model) are preserved. Pass ``--force`` to overwrite them:

    python3 tools/gen_gltf_models.py --force
"""

import json
import math
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "assets", "models")

# glTF component/type constants
FLOAT = 5126
UINT = 5125
ARRAY_BUFFER = 34962
ELEMENT_ARRAY_BUFFER = 34963


# ---------------------------------------------------------------------------
# Small vector / matrix helpers (row-major 4x4)
# ---------------------------------------------------------------------------

def vec_sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def vec_cross(a, b):
    return (a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0])


def vec_dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def vec_normalize(v):
    length = math.sqrt(vec_dot(v, v))
    if length < 1e-9:
        return (0.0, 1.0, 0.0)
    return (v[0] / length, v[1] / length, v[2] / length)


def mat_identity():
    return [[1.0 if i == j else 0.0 for j in range(4)] for i in range(4)]


def mat_mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)]
            for i in range(4)]


def mat_translate(t):
    m = mat_identity()
    m[0][3], m[1][3], m[2][3] = t
    return m


def mat_scale(s):
    m = mat_identity()
    m[0][0], m[1][1], m[2][2] = s
    return m


def mat_rot_x(deg):
    r = math.radians(deg)
    c, s = math.cos(r), math.sin(r)
    m = mat_identity()
    m[1][1], m[1][2] = c, -s
    m[2][1], m[2][2] = s, c
    return m


def mat_rot_y(deg):
    r = math.radians(deg)
    c, s = math.cos(r), math.sin(r)
    m = mat_identity()
    m[0][0], m[0][2] = c, s
    m[2][0], m[2][2] = -s, c
    return m


def mat_rot_z(deg):
    r = math.radians(deg)
    c, s = math.cos(r), math.sin(r)
    m = mat_identity()
    m[0][0], m[0][1] = c, -s
    m[1][0], m[1][1] = s, c
    return m


def mat_euler(deg):
    # Matches the game's translate * rotateX * rotateY * rotateZ * scale order.
    rx, ry, rz = deg
    return mat_mul(mat_mul(mat_rot_x(rx), mat_rot_y(ry)), mat_rot_z(rz))


def mat_apply(m, v):
    return (m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2] + m[0][3],
            m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2] + m[1][3],
            m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2] + m[2][3])


def mat_apply_dir(m, v):
    return (m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
            m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
            m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2])


def mat_inverse(m):
    a = [row[:] + [1.0 if i == j else 0.0 for j in range(4)] for i, row in enumerate(m)]
    for col in range(4):
        pivot = max(range(col, 4), key=lambda r: abs(a[r][col]))
        if abs(a[pivot][col]) < 1e-12:
            return mat_identity()
        a[col], a[pivot] = a[pivot], a[col]
        scale = a[col][col]
        a[col] = [value / scale for value in a[col]]
        for row in range(4):
            if row == col:
                continue
            factor = a[row][col]
            if abs(factor) > 1e-12:
                a[row] = [a[row][k] - factor * a[col][k] for k in range(8)]
    return [row[4:] for row in a]


def quat_axis(axis, deg):
    half = math.radians(deg) * 0.5
    s = math.sin(half)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(half))


def quat_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


# ---------------------------------------------------------------------------
# Box tessellation
# ---------------------------------------------------------------------------

def box_faces(half):
    hx, hy, hz = half
    return [
        ((0, 0, 1), [(-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)]),
        ((0, 0, -1), [(-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz), (hx, -hy, -hz)]),
        ((1, 0, 0), [(hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz), (hx, -hy, hz)]),
        ((-1, 0, 0), [(-hx, -hy, -hz), (-hx, -hy, hz), (-hx, hy, hz), (-hx, hy, -hz)]),
        ((0, 1, 0), [(-hx, hy, -hz), (-hx, hy, hz), (hx, hy, hz), (hx, hy, -hz)]),
        ((0, -1, 0), [(-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (-hx, -hy, hz)]),
    ]


def add_box(vertices, indices, center, size, color, rotation=(0, 0, 0), joint=None):
    rotation_matrix = mat_euler(rotation)
    half = (size[0] * 0.5, size[1] * 0.5, size[2] * 0.5)
    for normal_local, corners in box_faces(half):
        # Force outward (CCW) winding: cross(p1-p0, p2-p0) must match the
        # intended face normal.
        p0, p1, p2 = corners[0], corners[1], corners[2]
        if vec_dot(vec_cross(vec_sub(p1, p0), vec_sub(p2, p0)), normal_local) < 0.0:
            corners = [corners[0], corners[3], corners[2], corners[1]]
        base = len(vertices)
        normal = vec_normalize(mat_apply_dir(rotation_matrix, normal_local))
        for corner in corners:
            world = mat_apply(rotation_matrix, corner)
            vertices.append((
                center[0] + world[0], center[1] + world[1], center[2] + world[2],
                normal[0], normal[1], normal[2],
                color[0], color[1], color[2], 1.0,
                (joint if joint is not None else 0),
            ))
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])


class GltfWriter:
    def __init__(self):
        self.doc = {
            "asset": {"version": "2.0", "generator": "wexyron box-model generator"},
            "scene": 0,
            "scenes": [{"nodes": []}],
            "nodes": [],
            "meshes": [],
            "materials": [],
            "accessors": [],
            "bufferViews": [],
            "buffers": [],
        }
        self.bin = bytearray()
        self.skin_joints = []

    # -- binary plumbing ----------------------------------------------------

    def _append(self, data, target):
        while len(self.bin) % 4:
            self.bin.append(0)
        offset = len(self.bin)
        self.bin.extend(data)
        view = {"buffer": 0, "byteOffset": offset, "byteLength": len(data)}
        if target is not None:
            view["target"] = target
        self.doc["bufferViews"].append(view)
        return len(self.doc["bufferViews"]) - 1

    def add_accessor(self, values, component_type, type_name, components, target,
                     include_bounds=False):
        if component_type == FLOAT:
            data = struct.pack("<%df" % len(values), *values)
        else:
            data = struct.pack("<%dI" % len(values), *values)
        view = self._append(data, target)
        count = len(values) // components
        accessor = {
            "bufferView": view,
            "componentType": component_type,
            "count": count,
            "type": type_name,
        }
        if include_bounds:
            mins = [min(values[i::components]) for i in range(components)]
            maxs = [max(values[i::components]) for i in range(components)]
            accessor["min"] = mins
            accessor["max"] = maxs
        self.doc["accessors"].append(accessor)
        return len(self.doc["accessors"]) - 1

    # -- document objects ---------------------------------------------------

    def add_material(self, name, base_color=(1.0, 1.0, 1.0, 1.0),
                     metallic=0.0, roughness=0.85, emissive=(0.0, 0.0, 0.0)):
        material = {
            "name": name,
            "pbrMetallicRoughness": {
                "baseColorFactor": list(base_color),
                "metallicFactor": metallic,
                "roughnessFactor": roughness,
            },
        }
        if any(component > 0.0 for component in emissive):
            material["emissiveFactor"] = list(emissive)
        self.doc["materials"].append(material)
        return len(self.doc["materials"]) - 1

    def add_node(self, name, parent=None, translation=(0.0, 0.0, 0.0),
                 rotation=(0.0, 0.0, 0.0, 1.0)):
        node = {
            "name": name,
            "translation": list(translation),
        }
        if rotation != (0.0, 0.0, 0.0, 1.0):
            node["rotation"] = list(rotation)
        self.doc["nodes"].append(node)
        index = len(self.doc["nodes"]) - 1
        if parent is not None:
            self.doc["nodes"][parent].setdefault("children", []).append(index)
        return index

    def set_scene_roots(self, roots):
        self.doc["scenes"][0]["nodes"] = list(roots)

    def add_mesh(self, boxes, material_index=0, joint_offset=0, skinned=False):
        """boxes: list of (center, size, color, rotation, joint)."""
        vertices = []
        indices = []
        for center, size, color, rotation, joint in boxes:
            add_box(vertices, indices, center, size, color, rotation,
                    (joint - joint_offset) if skinned and joint is not None else None)

        positions = []
        normals = []
        colors = []
        joints = []
        weights = []
        for v in vertices:
            positions.extend(v[0:3])
            normals.extend(v[3:6])
            colors.extend(v[6:10])
            joints.extend([v[10], 0, 0, 0])
            weights.extend([1.0, 0.0, 0.0, 0.0])

        attributes = {
            "POSITION": self.add_accessor(positions, FLOAT, "VEC3", 3,
                                          ARRAY_BUFFER, include_bounds=True),
            "NORMAL": self.add_accessor(normals, FLOAT, "VEC3", 3, ARRAY_BUFFER),
            "COLOR_0": self.add_accessor(colors, FLOAT, "VEC4", 4, ARRAY_BUFFER),
        }
        if skinned:
            attributes["JOINTS_0"] = self.add_accessor(joints, UINT, "VEC4", 4,
                                                       ARRAY_BUFFER)
            attributes["WEIGHTS_0"] = self.add_accessor(weights, FLOAT, "VEC4", 4,
                                                        ARRAY_BUFFER)

        primitive = {
            "attributes": attributes,
            "indices": self.add_accessor(indices, UINT, "SCALAR", 1,
                                         ELEMENT_ARRAY_BUFFER),
            "material": material_index,
            "mode": 4,
        }
        self.doc["meshes"].append({"primitives": [primitive]})
        return len(self.doc["meshes"]) - 1

    def add_skin(self, joints, inverse_bind):
        skin = {
            "joints": list(joints),
            "inverseBindMatrices": self.add_accessor(inverse_bind, FLOAT, "MAT4", 16,
                                                     None),
        }
        self.doc.setdefault("skins", []).append(skin)
        return len(self.doc["skins"]) - 1

    def add_animation(self, name, channels, duration):
        """channels: list of (node, path, [(time, value), ...])."""
        samplers = []
        targets = []
        for node, path, keys in channels:
            times = [k[0] for k in keys]
            if path == "rotation":
                values = []
                for _, q in keys:
                    values.extend(q)
                type_name, components = "VEC4", 4
            else:
                values = []
                for _, v in keys:
                    values.extend(v)
                type_name, components = "VEC3", 3
            input_accessor = self.add_accessor(times, FLOAT, "SCALAR", 1,
                                               None, include_bounds=True)
            output_accessor = self.add_accessor(values, FLOAT, type_name,
                                                components, None)
            samplers.append({
                "input": input_accessor,
                "output": output_accessor,
                "interpolation": "LINEAR",
            })
            targets.append({
                "sampler": len(samplers) - 1,
                "target": {"node": node, "path": path},
            })
        self.doc.setdefault("animations", []).append({
            "name": name,
            "samplers": samplers,
            "channels": targets,
        })

    # -- output -------------------------------------------------------------

    def finish(self):
        self.doc["buffers"] = [{"byteLength": len(self.bin)}]
        return self.doc, bytes(self.bin)


def write_glb(path, doc, binary):
    json_bytes = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    while len(json_bytes) % 4:
        json_bytes += b" "
    bin_bytes = bytearray(binary)
    while len(bin_bytes) % 4:
        bin_bytes.append(0)

    total = 12 + 8 + len(json_bytes) + 8 + len(bin_bytes)
    with open(path, "wb") as handle:
        handle.write(b"glTF")
        handle.write(struct.pack("<II", 2, total))
        handle.write(struct.pack("<I", len(json_bytes)))
        handle.write(b"JSON")
        handle.write(json_bytes)
        handle.write(struct.pack("<I", len(bin_bytes)))
        handle.write(b"BIN\x00")
        handle.write(bin_bytes)
    return total


# ---------------------------------------------------------------------------
# Player: Blockbench-style skeleton
# ---------------------------------------------------------------------------

# Colors are authored as greys so the runtime team tint (uTint) recolours them
# exactly like the old procedural humanoid.
WHITE = (1.00, 1.00, 1.00)
HANDS = (0.55, 0.55, 0.55)
FEET = (0.45, 0.45, 0.45)
FACE = (0.035, 0.035, 0.045)


def build_player():
    writer = GltfWriter()
    body_material = writer.add_material("player_body")

    # Bone pivots (Blockbench-style). All rest rotations are identity; the
    # clips animate local rotations and the root/hips translations.
    root = writer.add_node("root")
    joints_def = [
        ("hips",        None,          (0.0, 0.90, 0.0)),
        ("spine",       "hips",        (0.0, 0.20, 0.0)),
        ("head",        "spine",       (0.0, 0.40, 0.0)),
        ("shoulder_l",  "spine",       (0.295, 0.30, 0.0)),
        ("elbow_l",     "shoulder_l",  (0.0, -0.34, 0.0)),
        ("hand_l",      "elbow_l",     (0.0, -0.30, 0.0)),
        ("shoulder_r",  "spine",       (-0.295, 0.30, 0.0)),
        ("elbow_r",     "shoulder_r",  (0.0, -0.34, 0.0)),
        ("hand_r",      "elbow_r",     (0.0, -0.30, 0.0)),
        ("upper_leg_l", "hips",        (0.17, 0.0, 0.0)),
        ("lower_leg_l", "upper_leg_l", (0.0, -0.40, 0.0)),
        ("foot_l",      "lower_leg_l", (0.0, -0.40, 0.0)),
        ("upper_leg_r", "hips",        (-0.17, 0.0, 0.0)),
        ("lower_leg_r", "upper_leg_r", (0.0, -0.40, 0.0)),
        ("foot_r",      "lower_leg_r", (0.0, -0.40, 0.0)),
    ]

    node_of = {}
    parent_of = {}
    translation_of = {}
    for name, parent_name, translation in joints_def:
        node_of[name] = writer.add_node(
            name,
            root if parent_name is None else node_of[parent_name],
            translation)
        parent_of[name] = parent_name
        translation_of[name] = translation

    joint_order = [name for name, _, _ in joints_def]
    joint_index = {name: index for index, name in enumerate(joint_order)}
    joints = [node_of[name] for name in joint_order]

    # World-space rest positions of the pivots. Rest rotations are all
    # identity, so the chain is a sum of local translations.
    world_pos = {}

    def global_position(name):
        if name in world_pos:
            return world_pos[name]
        parent_name = parent_of[name]
        t = translation_of[name]
        if parent_name is None:
            result = t
        else:
            p = global_position(parent_name)
            result = (p[0] + t[0], p[1] + t[1], p[2] + t[2])
        world_pos[name] = result
        return result

    boxes = []

    def jbox(joint_name, center, size, color, rotation=(0, 0, 0)):
        # glTF skinned vertices live in model space, while this model is
        # authored like a Blockbench cuboid list (joint-local coordinates),
        # so the box centre is moved to the pivot's rest position.
        base = global_position(joint_name)
        boxes.append(((base[0] + center[0], base[1] + center[1], base[2] + center[2]),
                      size, color, rotation, joint_index[joint_name]))

    # Torso and neck (local to the spine pivot at y = 1.10).
    jbox("spine", (0.0, 0.07, 0.0), (0.46, 0.54, 0.28), WHITE)
    jbox("spine", (0.0, 0.37, 0.0), (0.16, 0.06, 0.16), (0.88, 0.88, 0.88))

    # Head and face.
    jbox("head", (0.0, 0.15, 0.0), (0.30, 0.30, 0.30), WHITE)
    jbox("head", (-0.075, 0.19, 0.151), (0.052, 0.050, 0.012), FACE)
    jbox("head", (0.075, 0.19, 0.151), (0.052, 0.050, 0.012), FACE)
    jbox("head", (0.0, 0.080, 0.151), (0.105, 0.018, 0.012), FACE)
    jbox("head", (-0.065, 0.080, 0.151), (0.030, 0.018, 0.012), FACE)
    jbox("head", (0.065, 0.080, 0.151), (0.030, 0.018, 0.012), FACE)

    # Arms.
    for shoulder, elbow, hand in (("shoulder_l", "elbow_l", "hand_l"),
                                  ("shoulder_r", "elbow_r", "hand_r")):
        jbox(shoulder, (0.0, -0.17, 0.0), (0.13, 0.34, 0.16), WHITE)
        jbox(elbow, (0.0, -0.15, 0.0), (0.12, 0.30, 0.14), (0.90, 0.90, 0.90))
        jbox(hand, (0.0, -0.055, 0.0), (0.12, 0.11, 0.14), HANDS)

    # Legs.
    for hip, knee, ankle in (("upper_leg_l", "lower_leg_l", "foot_l"),
                              ("upper_leg_r", "lower_leg_r", "foot_r")):
        jbox(hip, (0.0, -0.20, 0.0), (0.21, 0.40, 0.22), WHITE)
        jbox(knee, (0.0, -0.20, 0.0), (0.19, 0.40, 0.20), (0.82, 0.82, 0.82))
        jbox(ankle, (0.0, -0.05, 0.06), (0.21, 0.10, 0.32), FEET)

    mesh = writer.add_mesh(boxes, body_material, joint_offset=0, skinned=True)

    # Global rest matrix per joint, for the inverse bind matrices.
    global_rest = {}

    def global_matrix(name):
        if name in global_rest:
            return global_rest[name]
        local = mat_translate(translation_of[name])
        parent_name = parent_of[name]
        result = local if parent_name is None else mat_mul(global_matrix(parent_name), local)
        global_rest[name] = result
        return result

    inverse_bind = []
    for name in joint_order:
        inverse = mat_inverse(global_matrix(name))
        inverse_bind.extend(inverse[r][c] for c in range(4) for r in range(4))

    skin = writer.add_skin(joints, inverse_bind)
    mesh_node = writer.add_node("player_mesh")
    writer.doc["nodes"][mesh_node]["mesh"] = mesh
    writer.doc["nodes"][mesh_node]["skin"] = skin
    writer.set_scene_roots([root, mesh_node])

    # ── Clips ───────────────────────────────────────────────────────────
    def qx(deg):
        return quat_axis((1, 0, 0), deg)

    hips = node_of["hips"]
    spine = node_of["spine"]
    head = node_of["head"]
    shoulder_l = node_of["shoulder_l"]
    shoulder_r = node_of["shoulder_r"]
    elbow_l = node_of["elbow_l"]
    elbow_r = node_of["elbow_r"]
    upper_leg_l = node_of["upper_leg_l"]
    upper_leg_r = node_of["upper_leg_r"]
    lower_leg_l = node_of["lower_leg_l"]
    lower_leg_r = node_of["lower_leg_r"]

    # Idle: a gentle breathing sway.
    writer.add_animation("Idle", [
        (shoulder_l, "rotation", [(0.0, qx(2)), (1.0, qx(-2)), (2.0, qx(2))]),
        (shoulder_r, "rotation", [(0.0, qx(-2)), (1.0, qx(2)), (2.0, qx(-2))]),
        (head, "rotation", [(0.0, qx(-1)), (1.0, qx(2)), (2.0, qx(-1))]),
        (hips, "translation", [(0.0, (0.0, 0.90, 0.0)),
                               (1.0, (0.0, 0.912, 0.0)),
                               (2.0, (0.0, 0.90, 0.0))]),
    ], 2.0)

    # Walk: one full stride per second.
    walk_times = [0.0, 0.25, 0.5, 0.75, 1.0]
    writer.add_animation("Walk", [
        (upper_leg_l, "rotation", [(t, qx(v)) for t, v in zip(walk_times, [25, 0, -25, 0, 25])]),
        (upper_leg_r, "rotation", [(t, qx(v)) for t, v in zip(walk_times, [-25, 0, 25, 0, -25])]),
        (lower_leg_l, "rotation", [(t, qx(v)) for t, v in zip(walk_times, [0, 28, 0, 0, 0])]),
        (lower_leg_r, "rotation", [(t, qx(v)) for t, v in zip(walk_times, [0, 0, 0, 28, 0])]),
        (shoulder_l, "rotation", [(t, qx(v)) for t, v in zip(walk_times, [-20, 0, 20, 0, -20])]),
        (shoulder_r, "rotation", [(t, qx(v)) for t, v in zip(walk_times, [20, 0, -20, 0, 20])]),
        (spine, "rotation", [(t, qx(v)) for t, v in zip(walk_times, [0, 2, 0, -2, 0])]),
        (hips, "translation", [(0.0, (0.0, 0.90, 0.0)),
                               (0.25, (0.0, 0.916, 0.0)),
                               (0.5, (0.0, 0.90, 0.0)),
                               (0.75, (0.0, 0.916, 0.0)),
                               (1.0, (0.0, 0.90, 0.0))]),
    ], 1.0)

    # Shoot: arms come up to aim. The game blends this in by anim.shoot.
    writer.add_animation("Shoot", [
        (shoulder_l, "rotation", [(0.0, qx(-58)), (0.35, qx(0))]),
        (shoulder_r, "rotation", [(0.0, qx(-72)), (0.35, qx(0))]),
        (elbow_l, "rotation", [(0.0, qx(-14)), (0.35, qx(0))]),
        (elbow_r, "rotation", [(0.0, qx(-10)), (0.35, qx(0))]),
        (spine, "rotation", [(0.0, quat_axis((0, 1, 0), 8)), (0.35, qx(0))]),
    ], 0.35)

    # Jump / air pose: knees up, arms forward/out. Held while off the ground.
    writer.add_animation("Jump", [
        (upper_leg_l, "rotation", [(0.0, qx(-18)), (1.0, qx(-18))]),
        (upper_leg_r, "rotation", [(0.0, qx(-14)), (1.0, qx(-14))]),
        (lower_leg_l, "rotation", [(0.0, qx(30)), (1.0, qx(30))]),
        (lower_leg_r, "rotation", [(0.0, qx(26)), (1.0, qx(26))]),
        (shoulder_l, "rotation", [(0.0, qx(-32)), (1.0, qx(-32))]),
        (shoulder_r, "rotation", [(0.0, qx(-38)), (1.0, qx(-38))]),
        (spine, "rotation", [(0.0, qx(-5)), (1.0, qx(-5))]),
        (hips, "translation", [(0.0, (0.0, 0.90, 0.0)), (1.0, (0.0, 0.90, 0.0))]),
    ], 1.0)

    # Hit flinch: torso back, arms out. Blended in by anim.damage.
    writer.add_animation("Hit", [
        (spine, "rotation", [(0.0, qx(-13)), (0.35, qx(0))]),
        (head, "rotation", [(0.0, qx(-8)), (0.35, qx(0))]),
        (shoulder_l, "rotation", [(0.0, quat_mul(quat_axis((0, 0, 1), 15), qx(-18))),
                                  (0.35, qx(0))]),
        (shoulder_r, "rotation", [(0.0, quat_mul(quat_axis((0, 0, 1), -15), qx(-18))),
                                  (0.35, qx(0))]),
    ], 0.35)

    # Death: fall backwards around the feet, arms limp.
    writer.add_animation("Death", [
        (root, "rotation", [(0.0, qx(0)), (1.0, qx(-82))]),
        (root, "translation", [(0.0, (0.0, 0.0, 0.0)), (1.0, (0.0, 0.10, 0.0))]),
        (shoulder_l, "rotation", [(0.0, qx(0)), (1.0, quat_axis((0, 0, 1), 30))]),
        (shoulder_r, "rotation", [(0.0, qx(0)), (1.0, quat_axis((0, 0, 1), -30))]),
        (lower_leg_l, "rotation", [(0.0, qx(0)), (1.0, qx(20))]),
        (lower_leg_r, "rotation", [(0.0, qx(0)), (1.0, qx(20))]),
    ], 1.0)

    return writer


# ---------------------------------------------------------------------------
# Bomb
# ---------------------------------------------------------------------------

def build_bomb():
    writer = GltfWriter()
    body_material = writer.add_material("bomb_body")
    light_material = writer.add_material("bomb_light", base_color=(1.0, 0.12, 0.08, 1.0),
                                         metallic=0.0, roughness=0.4,
                                         emissive=(1.0, 0.05, 0.02))

    root = writer.add_node("bomb_root")
    body_boxes = [
        ((0.0, 0.15, 0.0), (0.60, 0.30, 0.60), (0.30, 0.30, 0.25), (0, 0, 0), None),
        ((0.0, 0.35, 0.0), (0.40, 0.15, 0.40), (0.50, 0.50, 0.40), (0, 0, 0), None),
        ((0.0, 0.15, 0.305), (0.24, 0.13, 0.02), (0.05, 0.07, 0.05), (0, 0, 0), None),
        ((-0.17, 0.27, 0.305), (0.03, 0.03, 0.02), (0.65, 0.10, 0.08), (0, 0, 0), None),
        ((0.17, 0.10, 0.305), (0.03, 0.03, 0.02), (0.15, 0.55, 0.20), (0, 0, 0), None),
        ((0.21, 0.11, 0.0), (0.02, 0.02, 0.55), (0.55, 0.15, 0.10), (0, 0, 0), None),
        ((-0.21, 0.12, 0.0), (0.02, 0.02, 0.55), (0.15, 0.20, 0.60), (0, 0, 0), None),
    ]
    body_mesh = writer.add_mesh(body_boxes, body_material)
    writer.doc["nodes"][root]["mesh"] = body_mesh

    light = writer.add_node("light", root, (0.0, 0.45, 0.0))
    light_boxes = [
        ((0.0, 0.0, 0.0), (0.15, 0.08, 0.15), (1.0, 0.12, 0.08), (0, 0, 0), None),
    ]
    light_mesh = writer.add_mesh(light_boxes, light_material)
    writer.doc["nodes"][light]["mesh"] = light_mesh
    writer.set_scene_roots([root])

    writer.add_animation("Blink", [
        (light, "scale", [(0.0, (1.0, 1.0, 1.0)),
                          (0.5, (0.35, 0.35, 0.35)),
                          (1.0, (1.0, 1.0, 1.0))]),
    ], 1.0)
    return writer


# ---------------------------------------------------------------------------
# First-person weapons
# ---------------------------------------------------------------------------

def build_weapon(name, body):
    writer = GltfWriter()
    material = writer.add_material(name)
    boxes = []
    body(boxes)
    mesh = writer.add_mesh(boxes, material)
    node = writer.add_node(name + "_root")
    writer.doc["nodes"][node]["mesh"] = mesh
    writer.set_scene_roots([node])
    return writer


def pistol_boxes(boxes):
    metal = (0.40, 0.42, 0.46)
    dark = (0.20, 0.20, 0.22)
    boxes += [
        ((0.0, 0.025, -0.16), (0.075, 0.065, 0.36), metal, (0, 0, 0), None),
        ((0.0, -0.015, -0.05), (0.070, 0.045, 0.20), dark, (0, 0, 0), None),
        ((0.0, 0.025, -0.365), (0.040, 0.040, 0.070), dark, (0, 0, 0), None),
        ((0.0, -0.100, 0.035), (0.078, 0.180, 0.090), (0.24, 0.20, 0.14), (-12, 0, 0), None),
        ((0.0, -0.105, 0.040), (0.060, 0.115, 0.055), (0.42, 0.29, 0.15), (-12, 0, 0), None),
        ((0.0, 0.070, -0.315), (0.014, 0.020, 0.022), (0.62, 0.62, 0.62), (0, 0, 0), None),
        ((0.0, 0.070, 0.005), (0.050, 0.018, 0.020), (0.50, 0.50, 0.50), (0, 0, 0), None),
        ((0.0, 0.060, 0.060), (0.028, 0.035, 0.028), dark, (0, 0, 0), None),
        ((0.0, -0.050, -0.020), (0.055, 0.012, 0.095), dark, (0, 0, 0), None),
        ((0.0, -0.072, -0.065), (0.050, 0.032, 0.012), dark, (0, 0, 0), None),
    ]


def shotgun_boxes(boxes):
    metal = (0.22, 0.23, 0.25)
    dark = (0.10, 0.10, 0.11)
    wood = (0.38, 0.23, 0.12)
    boxes += [
        ((0.0, 0.030, -0.31), (0.055, 0.055, 0.62), metal, (0, 0, 0), None),
        ((0.0, -0.005, -0.28), (0.045, 0.045, 0.52), dark, (0, 0, 0), None),
        ((0.0, 0.020, -0.02), (0.090, 0.090, 0.28), metal, (0, 0, 0), None),
        ((0.0, 0.000, -0.20), (0.100, 0.075, 0.20), wood, (0, 0, 0), None),
        ((0.0, -0.020, 0.160), (0.085, 0.120, 0.30), wood, (8, 0, 0), None),
        ((0.0, -0.100, 0.030), (0.070, 0.160, 0.090), wood, (-12, 0, 0), None),
        ((0.052, 0.030, -0.04), (0.010, 0.030, 0.10), dark, (0, 0, 0), None),
        ((0.0, 0.065, -0.590), (0.018, 0.018, 0.018), (1.0, 0.80, 0.20), (0, 0, 0), None),
        ((0.0, -0.050, -0.010), (0.055, 0.012, 0.095), dark, (0, 0, 0), None),
        ((0.0, -0.072, -0.055), (0.050, 0.032, 0.012), dark, (0, 0, 0), None),
    ]


def sniper_boxes(boxes):
    metal = (0.22, 0.24, 0.26)
    dark = (0.09, 0.10, 0.11)
    stock = (0.17, 0.20, 0.16)
    boxes += [
        ((0.0, 0.030, -0.52), (0.042, 0.042, 0.86), metal, (0, 0, 0), None),
        ((0.0, 0.020, -0.24), (0.075, 0.075, 0.44), dark, (0, 0, 0), None),
        ((0.058, 0.035, -0.10), (0.055, 0.022, 0.022), metal, (0, 0, 0), None),
        ((0.0, 0.105, -0.23), (0.070, 0.070, 0.30), dark, (0, 0, 0), None),
        ((0.0, 0.105, -0.39), (0.090, 0.090, 0.055), metal, (0, 0, 0), None),
        ((0.0, 0.105, -0.07), (0.080, 0.080, 0.055), metal, (0, 0, 0), None),
        ((0.0, 0.065, -0.15), (0.028, 0.050, 0.028), metal, (0, 0, 0), None),
        ((0.0, 0.065, -0.31), (0.028, 0.050, 0.028), metal, (0, 0, 0), None),
        ((0.0, -0.005, 0.175), (0.085, 0.115, 0.34), stock, (7, 0, 0), None),
        ((0.0, -0.100, 0.035), (0.070, 0.160, 0.090), dark, (-12, 0, 0), None),
        ((-0.030, -0.075, -0.49), (0.016, 0.095, 0.016), dark, (0, 0, 18), None),
        ((0.030, -0.075, -0.49), (0.016, 0.095, 0.016), dark, (0, 0, -18), None),
    ]


def grenade_boxes(boxes):
    boxes += [
        ((0.0, -0.010, -0.060), (0.100, 0.130, 0.100), (0.20, 0.35, 0.15), (0, 0, 0), None),
        ((0.0, 0.070, -0.060), (0.060, 0.035, 0.060), (0.35, 0.36, 0.38), (0, 0, 0), None),
        ((0.045, 0.045, -0.060), (0.018, 0.018, 0.090), (0.55, 0.56, 0.58), (0, 0, 0), None),
        ((0.078, 0.055, -0.060), (0.014, 0.014, 0.060), (0.62, 0.62, 0.62), (0, 0, 0), None),
        ((0.040, 0.055, -0.010), (0.030, 0.012, 0.012), (0.62, 0.62, 0.62), (0, 0, 0), None),
    ]


def flashbang_boxes(boxes):
    boxes += [
        ((0.0, -0.010, -0.060), (0.075, 0.140, 0.075), (0.58, 0.59, 0.62), (0, 0, 0), None),
        ((0.0, 0.015, -0.060), (0.080, 0.022, 0.080), (0.25, 0.26, 0.28), (0, 0, 0), None),
        ((0.0, -0.040, -0.060), (0.080, 0.018, 0.080), (0.25, 0.26, 0.28), (0, 0, 0), None),
        ((0.0, 0.078, -0.060), (0.040, 0.040, 0.040), (0.35, 0.36, 0.38), (0, 0, 0), None),
        ((0.045, 0.052, -0.060), (0.016, 0.016, 0.085), (0.55, 0.55, 0.55), (0, 0, 0), None),
        ((0.075, 0.062, -0.060), (0.013, 0.013, 0.055), (0.62, 0.62, 0.62), (0, 0, 0), None),
    ]


def flamethrower_boxes(boxes):
    """First-person flamethrower: projector tube, twin fuel tanks, hose."""
    steel = (0.40, 0.42, 0.45)
    dark = (0.14, 0.15, 0.16)
    olive = (0.20, 0.24, 0.18)
    tank_red = (0.42, 0.13, 0.09)
    tank_green = (0.17, 0.27, 0.16)
    pilot = (1.00, 0.55, 0.12)
    boxes += [
        # Long projector tube along -Z with a flared muzzle and pilot nozzle.
        ((0.0, 0.020, -0.420), (0.060, 0.060, 0.640), dark, (0, 0, 0), None),
        ((0.0, 0.020, -0.770), (0.100, 0.100, 0.100), steel, (0, 0, 0), None),
        ((0.0, 0.020, -0.840), (0.050, 0.050, 0.070), dark, (0, 0, 0), None),
        # Heat-shield rings around the front tube.
        ((0.0, 0.020, -0.300), (0.082, 0.082, 0.030), steel, (0, 0, 0), None),
        ((0.0, 0.020, -0.430), (0.082, 0.082, 0.030), steel, (0, 0, 0), None),
        ((0.0, 0.020, -0.560), (0.082, 0.082, 0.030), steel, (0, 0, 0), None),
        # Receiver block and angled grip.
        ((0.0, -0.010, 0.020), (0.140, 0.130, 0.240), dark, (0, 0, 0), None),
        ((0.0, -0.120, 0.035), (0.070, 0.180, 0.090), dark, (-12, 0, 0), None),
        # Twin pressurized fuel tanks (one red fuel, one green pressurant).
        ((-0.105, -0.055, 0.090), (0.110, 0.250, 0.220), tank_red, (0, 0, 0), None),
        ((0.105, -0.055, 0.090), (0.110, 0.250, 0.220), tank_green, (0, 0, 0), None),
        # Metal straps holding the tanks in place.
        ((-0.105, -0.125, 0.090), (0.122, 0.030, 0.232), steel, (0, 0, 0), None),
        ((0.105, -0.125, 0.090), (0.122, 0.030, 0.232), steel, (0, 0, 0), None),
        ((-0.105, 0.015, 0.090), (0.122, 0.030, 0.232), steel, (0, 0, 0), None),
        ((0.105, 0.015, 0.090), (0.122, 0.030, 0.232), steel, (0, 0, 0), None),
        # Fuel feed hose looping under the projector, carry handle and light.
        ((0.0, -0.095, -0.080), (0.045, 0.045, 0.340), dark, (0, 0, 0), None),
        ((0.0, 0.100, -0.160), (0.060, 0.035, 0.200), olive, (0, 0, 0), None),
        ((0.0, 0.020, -0.885), (0.030, 0.030, 0.030), pilot, (0, 0, 0), None),
    ]


def rpg_boxes(boxes):
    olive = (0.24, 0.30, 0.16)
    metal = (0.22, 0.23, 0.25)
    dark = (0.10, 0.10, 0.11)
    warhead = (0.55, 0.18, 0.12)
    boxes += [
        # Main launch tube, pointing down local -Z like the other guns.
        ((0.0, 0.030, -0.34), (0.080, 0.080, 0.82), olive, (0, 0, 0), None),
        # Fat rear exhaust bell.
        ((0.0, 0.030, 0.120), (0.110, 0.110, 0.14), dark, (0, 0, 0), None),
        # Front warhead cone (approximated with two stacked boxes).
        ((0.0, 0.030, -0.780), (0.095, 0.095, 0.16), warhead, (0, 0, 0), None),
        ((0.0, 0.030, -0.880), (0.060, 0.060, 0.08), warhead, (0, 0, 0), None),
        # Muzzle ring just behind the warhead.
        ((0.0, 0.030, -0.690), (0.090, 0.090, 0.030), metal, (0, 0, 0), None),
        # Optic/sight rail on top.
        ((0.0, 0.095, -0.20), (0.030, 0.030, 0.24), dark, (0, 0, 0), None),
        # Shoulder grip and trigger grip underneath.
        ((0.0, -0.100, 0.040), (0.070, 0.160, 0.090), dark, (-12, 0, 0), None),
        ((0.0, -0.060, -0.300), (0.055, 0.100, 0.070), dark, (-8, 0, 0), None),
    ]


def build_gatling():
    """Gatling with a real spinning-barrel clip.

    The barrel cluster lives on its own node (``gatling_barrels``) whose pivot
    sits on the bore axis.  A ``Spin`` rotation channel turns that node around
    Z, so the runtime can play a genuine glTF animation instead of faking the
    rotation with overlaid boxes.
    """
    writer = GltfWriter()
    material = writer.add_material("weapon_gatling")
    metal = (0.30, 0.32, 0.36)
    dark = (0.11, 0.11, 0.12)
    steel = (0.42, 0.44, 0.47)

    # Pivot on the barrel bore axis so rotating the node spins in place.
    pivot_y = 0.020

    root = writer.add_node("weapon_gatling_root")
    body_node = writer.add_node("gatling_body", root)
    barrel_node = writer.add_node("gatling_barrels", root,
                                  translation=(0.0, pivot_y, 0.0))

    # Fixed receiver, grip and support.
    body_boxes = [
        # Rear motor housing (a fat block).
        ((0.0, 0.020, 0.100), (0.150, 0.150, 0.26), metal, (0, 0, 0), None),
        # Grip under the motor block.
        ((0.0, -0.100, 0.040), (0.070, 0.160, 0.090), dark, (-12, 0, 0), None),
    ]
    body_mesh = writer.add_mesh(body_boxes, material)
    writer.doc["nodes"][body_node]["mesh"] = body_mesh

    # Authored relative to the pivot at (0, pivot_y, 0): six barrels around the
    # axis plus the front/rear retaining rings, all turning together.
    barrel_boxes = [
        ((0.000, 0.050, -0.420), (0.022, 0.022, 0.70), steel, (0, 0, 0), None),
        ((0.000, -0.050, -0.420), (0.022, 0.022, 0.70), steel, (0, 0, 0), None),
        ((0.050, 0.000, -0.420), (0.022, 0.022, 0.70), steel, (0, 0, 0), None),
        ((-0.050, 0.000, -0.420), (0.022, 0.022, 0.70), steel, (0, 0, 0), None),
        ((0.028, 0.042, -0.420), (0.022, 0.022, 0.70), steel, (0, 0, 0), None),
        ((-0.028, 0.042, -0.420), (0.022, 0.022, 0.70), steel, (0, 0, 0), None),
        # Front and rear support rings that hold the barrels together.
        ((0.0, 0.0, -0.760), (0.120, 0.120, 0.040), dark, (0, 0, 0), None),
        ((0.0, 0.0, -0.120), (0.120, 0.120, 0.040), dark, (0, 0, 0), None),
    ]
    barrel_mesh = writer.add_mesh(barrel_boxes, material)
    writer.doc["nodes"][barrel_node]["mesh"] = barrel_mesh
    writer.set_scene_roots([root])

    # 0 -> 180 -> 360 degrees keeps the slerp direction unambiguous across the
    # full turn; wrapping from 360 back to 0 is visually seamless.
    writer.add_animation("Spin", [
        (barrel_node, "rotation", [
            (0.0, quat_axis((0, 0, 1), 0)),
            (0.5, quat_axis((0, 0, 1), 180)),
            (1.0, quat_axis((0, 0, 1), 360)),
        ]),
    ], 1.0)
    return writer


def ap_mine_boxes(boxes):
    olive = (0.22, 0.27, 0.14)
    dark = (0.10, 0.10, 0.11)
    metal = (0.42, 0.44, 0.47)
    red = (0.75, 0.16, 0.12)
    boxes += [
        # Flat square mine body.
        ((0.0, -0.020, -0.060), (0.180, 0.060, 0.180), olive, (0, 0, 0), None),
        # Pressure plate on top.
        ((0.0, 0.020, -0.060), (0.120, 0.020, 0.120), dark, (0, 0, 0), None),
        # Central detonator plug.
        ((0.0, 0.045, -0.060), (0.045, 0.030, 0.045), metal, (0, 0, 0), None),
        # Tiny red status lamp.
        ((0.030, 0.055, -0.060), (0.012, 0.012, 0.012), red, (0, 0, 0), None),
        # Folding trip-wire posts at the corners.
        ((0.080, 0.020, 0.020), (0.014, 0.070, 0.014), metal, (0, 0, 0), None),
        ((-0.080, 0.020, 0.020), (0.014, 0.070, 0.014), metal, (0, 0, 0), None),
    ]



# ---------------------------------------------------------------------------
# Bespoke Undead / boss models
# ---------------------------------------------------------------------------
#
# Every undead archetype gets its own baked mesh instead of sharing the
# layered player rig. The silhouettes are authored around the same 1.8 m body
# footprint the hit boxes and movement code use, with +Y up and +Z forward
# (matching humanoid::rootTransform). Glowing eyes/cores use bright vertex
# colours so they read through the standard glTF lighting path on both
# backends without extra textures.

def _shade(color, factor):
    return (max(0.0, min(1.0, color[0] * factor)),
            max(0.0, min(1.0, color[1] * factor)),
            max(0.0, min(1.0, color[2] * factor)))


def _undead_body(boxes, body, dark, torso_w=0.52, torso_h=0.62,
                 torso_d=0.30, torso_y=1.10, head_y=1.62, head_size=0.30,
                 leg_top=0.74, leg_w=0.20, arm_len=0.74, arm_w=0.15,
                 arm_sep=0.31, foot_h=0.10, lean=0.0):
    """Shared upright box skeleton; each archetype then adds its own parts.

    Every limb overlaps its parent by a few centimetres. The earlier layout
    placed the arms outside the torso and started the legs well below the
    waist, so some archetypes appeared to have floating arms and legs.
    """
    def b(center, size, color, rot=(0, 0, 0)):
        boxes.append((center, size, color, rot, None))

    torso_top = torso_y + torso_h * 0.5
    torso_bottom = torso_y - torso_h * 0.5
    if torso_h > 0:
        b((0.0, torso_y, 0.0), (torso_w, torso_h, torso_d), body,
          (lean, 0, 0))
        b((0.0, torso_y - torso_h * 0.42, 0.0),
          (torso_w * 0.92, torso_h * 0.20, torso_d * 0.96), dark,
          (lean, 0, 0))
    if head_size > 0:
        b((0.0, head_y, 0.0), (head_size, head_size, head_size),
          _shade(body, 1.12))
        if torso_h > 0:
            # Neck joins the head to the torso instead of leaving a gap.
            neck_top = head_y - head_size * 0.5 + 0.03
            neck_bottom = torso_top - 0.04
            if neck_top > neck_bottom:
                neck_w = min(head_size * 0.55, torso_w * 0.45)
                b((0.0, (neck_top + neck_bottom) * 0.5, 0.0),
                  (neck_w, neck_top - neck_bottom, neck_w * 0.90),
                  _shade(body, 0.86))
    if leg_top > 0:
        # Anchor the hips inside the pelvis instead of using leg_top as an
        # isolated height that can fall short of the torso.
        top = max(leg_top, torso_bottom + 0.04) if torso_h > 0 else leg_top
        top += 0.02
        knee = max(foot_h + 0.06, top * 0.52)
        upper_top = top
        upper_bottom = knee - 0.03
        lower_top = knee + 0.03
        lower_bottom = max(0.02, foot_h * 0.45)
        for side in (-1.0, 1.0):
            x = side * torso_w * 0.25
            b((x, (upper_bottom + upper_top) * 0.5, 0.0),
              (leg_w, upper_top - upper_bottom, leg_w * 1.05),
              _shade(body, 0.90))
            b((x, (lower_bottom + lower_top) * 0.5, 0.0),
              (leg_w * 0.88, lower_top - lower_bottom, leg_w * 0.95),
              _shade(body, 0.78))
            b((x, foot_h * 0.5, 0.06),
              (leg_w * 1.02, foot_h, leg_w * 1.55), dark)
    if arm_len > 0 and arm_w > 0:
        shoulder_y = torso_y + torso_h * 0.34
        # Overlap the shoulder into the torso side; arm_sep still controls
        # the archetype silhouette through the torso/arm dimensions.
        shoulder_x = torso_w * 0.5 + arm_w * 0.5 - 0.035
        upper_top = shoulder_y + arm_len * 0.03
        upper_bottom = shoulder_y - arm_len * 0.47
        lower_top = shoulder_y - arm_len * 0.42
        lower_bottom = shoulder_y - arm_len * 0.88
        hand_h = arm_w * 0.84
        hand_center_y = lower_bottom + 0.02 - hand_h * 0.5
        for side in (-1.0, 1.0):
            x = side * shoulder_x
            b((x, (upper_top + upper_bottom) * 0.5, 0.0),
              (arm_w, upper_top - upper_bottom, arm_w * 1.06),
              _shade(body, 0.94), (0, 0, side * -4.0))
            b((x + side * arm_w * 0.12, (lower_top + lower_bottom) * 0.5, 0.02),
              (arm_w * 0.88, lower_top - lower_bottom, arm_w * 0.95),
              _shade(body, 0.82), (8, 0, side * -3.0))
            b((x + side * arm_w * 0.16, hand_center_y, 0.06),
              (arm_w * 0.98, hand_h, arm_w * 1.04), dark)


def undead_boxes(kind):
    boxes = []
    def b(center, size, color, rot=(0, 0, 0)):
        boxes.append((center, size, color, rot, None))

    if kind == "walker":
        body = (0.36, 0.52, 0.22); dark = (0.13, 0.15, 0.10)
        cloth = (0.28, 0.24, 0.17); bone = (0.78, 0.74, 0.61)
        glow = (1.0, 0.55, 0.16)
        _undead_body(boxes, body, dark, torso_w=0.50, torso_h=0.60,
                     torso_y=1.08, head_y=1.61, leg_top=0.74, arm_len=0.78,
                     lean=6.0)
        b((0.0, 1.14, 0.16), (0.44, 0.28, 0.025), cloth)          # torn shirt
        for i in range(4):                                          # rags
            b((-0.18 + i * 0.12, 0.82 - (i % 2) * 0.06, 0.13),
              (0.09, 0.26 + (i % 2) * 0.08, 0.025), cloth)
        b((-0.075, 1.67, 0.156), (0.055, 0.045, 0.02), glow)        # eyes
        b((0.075, 1.67, 0.156), (0.055, 0.045, 0.02), glow)
        b((0.0, 1.53, 0.156), (0.13, 0.025, 0.02), dark)           # mouth
        b((0.28, 1.30, 0.05), (0.08, 0.08, 0.08), bone)            # elbow bone

    elif kind == "runner":
        body = (0.62, 0.62, 0.24); dark = (0.18, 0.16, 0.09)
        cloth = (0.48, 0.25, 0.15); glow = (1.0, 0.64, 0.20)
        _undead_body(boxes, body, dark, torso_w=0.40, torso_h=0.56,
                     torso_d=0.24, torso_y=1.16, head_y=1.65, head_size=0.27,
                     leg_top=0.84, leg_w=0.17, arm_len=0.90, arm_w=0.12,
                     arm_sep=0.28, lean=13.0)
        b((0.0, 1.48, 0.0), (0.33, 0.10, 0.28), cloth)             # scarf
        b((0.20, 1.43, -0.22), (0.10, 0.11, 0.48), cloth,
          (18, -12, 0))                                             # scarf tail
        b((-0.07, 1.70, 0.141), (0.05, 0.055, 0.02), glow)
        b((0.07, 1.70, 0.141), (0.05, 0.055, 0.02), glow)
        for side in (-1.0, 1.0):                                    # lean ribs
            b((side * 0.12, 1.20, 0.13), (0.045, 0.30, 0.025),
              _shade(body, 0.70), (0, 0, side * 16.0))

    elif kind == "brute":
        body = (0.50, 0.24, 0.18); dark = (0.15, 0.08, 0.07)
        armor = (0.32, 0.28, 0.25); bone = (0.86, 0.80, 0.65)
        glow = (1.0, 0.72, 0.18)
        _undead_body(boxes, body, dark, torso_w=0.78, torso_h=0.74,
                     torso_d=0.44, torso_y=1.12, head_y=1.64, head_size=0.34,
                     leg_top=0.72, leg_w=0.27, arm_len=0.88, arm_w=0.24,
                     arm_sep=0.40, lean=12.0)
        for side in (-1.0, 1.0):                                    # pauldrons
            b((side * 0.57, 1.46, 0.0), (0.34, 0.20, 0.42), armor,
              (0, 0, side * -10.0))
            b((side * 0.62, 1.34, 0.0), (0.20, 0.24, 0.36), _shade(armor, .75))
            b((side * 0.18, 1.78, 0.0), (0.11, 0.28, 0.12), bone,
              (0, 0, side * -26.0))                                 # horns
            b((side * 0.09, 1.54, 0.19), (0.075, 0.16, 0.065), bone,
              (16, 0, 0))                                           # tusks
            b((side * 0.09, 1.69, 0.176), (0.06, 0.05, 0.025), glow)
        b((0.0, 1.18, 0.23), (0.55, 0.34, 0.06), _shade(armor, .88))# chest plate

    elif kind == "boss":
        body = (0.40, 0.14, 0.52); dark = (0.12, 0.05, 0.16)
        gold = (0.92, 0.72, 0.18); armor = (0.24, 0.20, 0.30)
        cloak = (0.20, 0.06, 0.28); glow = (1.0, 0.42, 1.0)
        _undead_body(boxes, body, dark, torso_w=0.78, torso_h=0.78,
                     torso_d=0.44, torso_y=1.18, head_y=1.72, head_size=0.36,
                     leg_top=0.78, leg_w=0.28, arm_len=0.94, arm_w=0.23,
                     arm_sep=0.40, lean=5.0)
        b((0.0, 1.12, -0.30), (0.92, 1.20, 0.10), cloak, (10, 0, 0))# cloak
        b((0.0, 1.10, 0.27), (0.56, 0.46, 0.08), armor)             # chest
        b((0.0, 1.26, 0.33), (0.20, 0.20, 0.07), glow)              # core
        for i in range(5):                                          # crown
            b((-0.22 + i * 0.11, 2.01, 0.0), (0.055, 0.22, 0.09), gold)
        for side in (-1.0, 1.0):                                    # horns
            b((side * 0.23, 1.92, 0.0), (0.13, 0.34, 0.14), gold,
              (0, 0, side * -32.0))
            b((side * 0.55, 1.50, 0.0), (0.34, 0.22, 0.46), armor,
              (0, 0, side * -12.0))
            b((side * 0.09, 1.77, 0.19), (0.065, 0.055, 0.025), glow)
        b((0.0, 1.57, 0.19), (0.16, 0.03, 0.025), dark)

    elif kind == "crawler":
        body = (0.50, 0.42, 0.34); dark = (0.20, 0.14, 0.11)
        bone = (0.80, 0.75, 0.62); glow = (1.0, 0.42, 0.15)
        b((0.0, 0.48, 0.0), (0.42, 0.30, 0.72), body)               # low torso
        b((0.0, 0.44, 0.44), (0.32, 0.26, 0.28), _shade(body, 1.12))# head
        b((-0.075, 0.50, 0.59), (0.055, 0.045, 0.02), glow)
        b((0.075, 0.50, 0.59), (0.055, 0.045, 0.02), glow)
        for side in (-1.0, 1.0):
            for z in (-0.24, 0.22):                                 # legs
                b((side * 0.27, 0.28, z), (0.11, 0.42, 0.13), _shade(body, .82),
                  (0, 0, side * 22.0))
                b((side * 0.38, 0.08, z + 0.08), (0.15, 0.08, 0.24), dark)
            b((side * 0.34, 0.58, 0.26), (0.30, 0.10, 0.12), body,
              (0, 0, side * -28.0))                                 # front arms
            for k in range(3):                                      # claws
                b((side * 0.49, 0.52, 0.38 + k * 0.06), (0.05, 0.09, 0.16),
                  bone, (12, 0, 0))
            b((side * 0.18, 0.66, -0.18), (0.10, 0.16, 0.10), bone,
              (-30, 0, side * 15.0))                                # back spikes

    elif kind == "spitter":
        body = (0.42, 0.68, 0.25); dark = (0.16, 0.22, 0.10)
        acid = (0.58, 1.0, 0.20); glow = (0.75, 1.0, 0.25)
        _undead_body(boxes, body, dark, torso_w=0.48, torso_h=0.58,
                     torso_d=0.30, torso_y=1.10, head_y=1.70, head_size=0.29,
                     leg_top=0.76, arm_len=0.74, arm_w=0.14, lean=14.0)
        b((0.0, 1.86, 0.14), (0.28, 0.26, 0.26), acid)              # throat sac
        b((0.0, 1.60, 0.18), (0.22, 0.18, 0.16), _shade(acid, .82))
        b((0.0, 1.26, -0.20), (0.34, 0.34, 0.22), _shade(acid, .72))# acid back
        for side in (-1.0, 1.0):
            b((side * 0.075, 1.75, 0.16), (0.055, 0.045, 0.02), glow)
            b((side * 0.77 * 0.25, 1.45, 0.0), (0.09, 0.14, 0.09), acid)

    elif kind == "bloater":
        body = (0.52, 0.50, 0.25); dark = (0.18, 0.16, 0.08)
        sick = (0.86, 0.82, 0.25); blister = (0.72, 0.86, 0.28)
        _undead_body(boxes, body, dark, torso_w=0.68, torso_h=0.62,
                     torso_d=0.44, torso_y=1.04, head_y=1.52, head_size=0.27,
                     leg_top=0.62, leg_w=0.22, arm_len=0.66, arm_w=0.16,
                     arm_sep=0.44, lean=8.0)
        b((0.0, 1.02, 0.25), (0.72, 0.62, 0.48), sick)              # belly
        for i, (x, y, z) in enumerate(((-0.24, 1.22, 0.50), (0.22, 1.10, 0.50),
                                       (0.0, 0.90, 0.52), (-0.18, 0.82, 0.46),
                                       (0.28, 1.34, 0.36))):
            b((x, y, z), (0.15, 0.15, 0.09), blister)               # boils
        b((0.0, 1.53, 0.14), (0.16, 0.04, 0.03), dark)              # mouth
        for side in (-1.0, 1.0):
            b((side * 0.07, 1.56, 0.14), (0.045, 0.04, 0.02), (1, .8, .2))

    elif kind == "stalker":
        body = (0.28, 0.26, 0.34); dark = (0.09, 0.08, 0.12)
        bone = (0.72, 0.68, 0.64); glow = (0.85, 0.45, 1.0)
        _undead_body(boxes, body, dark, torso_w=0.38, torso_h=0.58,
                     torso_d=0.22, torso_y=1.16, head_y=1.66, head_size=0.26,
                     leg_top=0.82, leg_w=0.15, arm_len=1.16, arm_w=0.11,
                     arm_sep=0.26, lean=17.0)
        b((0.0, 1.46, -0.19), (0.36, 0.14, 0.22), _shade(body, .74))# mantle
        for i in range(3):                                          # back spikes
            b((0.0, 1.30 + i * 0.15, -0.29), (0.08, 0.18, 0.12), bone,
              (-28, 0, 0))
        for side in (-1.0, 1.0):
            b((side * 0.07, 1.71, 0.136), (0.06, 0.035, 0.02), glow)
            hand_x = side * (0.19 + 0.16)
            for k in range(3):                                      # claws
                b((hand_x + side * 0.03, 0.16, 0.04 + k * 0.05),
                  (0.035, 0.24, 0.035), bone, (10, 0, side * 8.0))

    elif kind == "shielder":
        body = (0.34, 0.42, 0.55); dark = (0.12, 0.14, 0.18)
        steel = (0.42, 0.47, 0.54); trim = (0.88, 0.70, 0.24)
        _undead_body(boxes, body, dark, torso_w=0.52, torso_h=0.64,
                     torso_d=0.32, torso_y=1.10, head_y=1.62, head_size=0.30,
                     leg_top=0.76, arm_len=0.74, arm_w=0.16, lean=4.0)
        # Large riot shield matching the player's shield: covers the face,
        # leaves a gap at the feet and a narrow horizontal peek slit at eye
        # level. Built as panels around the opening so the slit is real.
        shield_x = 0.03
        shield_z = 0.43
        plate_t = 0.10
        # Bottom plate: y 0.38 .. 1.64 (gap at feet below 0.38).
        b((shield_x, 1.01, shield_z), (0.88, 1.26, plate_t), steel)
        # Top plate above the slit: y 1.71 .. 1.78.
        b((shield_x, 1.745, shield_z), (0.88, 0.07, plate_t), steel)
        # Side pieces beside the slit: slit x -0.15..0.21 (width 0.36).
        b((shield_x - 0.32, 1.675, shield_z), (0.24, 0.07, plate_t), steel)
        b((shield_x + 0.32, 1.675, shield_z), (0.24, 0.07, plate_t), steel)
        # Front reinforcement face, rim and hazard stripes.
        b((shield_x, 0.92, shield_z + 0.058), (0.70, 0.94, 0.035),
          _shade(steel, .82))
        b((shield_x, 1.60, shield_z + 0.075), (0.44, 0.035, 0.025), trim)
        b((shield_x, 1.73, shield_z + 0.075), (0.44, 0.025, 0.025), trim)
        b((shield_x - 0.34, 0.92, shield_z + 0.06), (0.09, 0.86, 0.025), trim)
        b((shield_x + 0.34, 0.92, shield_z + 0.06), (0.09, 0.86, 0.025), trim)
        b((shield_x, 0.42, shield_z + 0.06), (0.76, 0.07, 0.025), dark)
        b((0.0, 1.72, 0.0), (0.36, 0.16, 0.36), steel)              # helm
        b((0.0, 1.68, 0.185), (0.22, 0.06, 0.025), dark)
        b((-0.075, 1.70, 0.20), (0.045, 0.035, 0.02), trim)
        b((0.075, 1.70, 0.20), (0.045, 0.035, 0.02), trim)

    elif kind == "howler":
        body = (0.55, 0.36, 0.62); dark = (0.16, 0.09, 0.18)
        bone = (0.85, 0.80, 0.70); glow = (0.92, 0.55, 1.0)
        _undead_body(boxes, body, dark, torso_w=0.44, torso_h=0.62,
                     torso_d=0.25, torso_y=1.12, head_y=1.62, head_size=0.29,
                     leg_top=0.78, arm_len=0.76, arm_w=0.12, lean=10.0)
        b((0.0, 1.66, 0.24), (0.30, 0.32, 0.28), _shade(body, .75)) # gaping jaw
        b((0.0, 1.59, 0.40), (0.22, 0.15, 0.05), dark)
        b((0.0, 1.75, 0.37), (0.24, 0.06, 0.05), bone)
        for side in (-1.0, 1.0):
            b((side * 0.16, 1.82, 0.0), (0.10, 0.24, 0.12), bone,
              (0, 0, side * -30.0))                                 # crest
            b((side * 0.08, 1.75, 0.15), (0.05, 0.045, 0.025), glow)
        b((0.0, 1.28, 0.17), (0.34, 0.12, 0.08), _shade(body, 1.12))# chest

    elif kind == "wraith":
        body = (0.55, 0.72, 0.82); dark = (0.14, 0.20, 0.26)
        shroud = (0.24, 0.36, 0.44); glow = (0.65, 0.95, 1.0)
        _undead_body(boxes, body, dark, torso_w=0.44, torso_h=0.64,
                     torso_d=0.24, torso_y=1.28, head_y=1.78, head_size=0.29,
                     leg_top=0.0, arm_len=0.82, arm_w=0.11, arm_sep=0.27,
                     lean=4.0)
        # Tattered trailing shroud strips instead of legs.
        for i in range(6):
            x = -0.25 + i * 0.10
            b((x, 0.50, -0.03 + (i % 2) * 0.04),
              (0.10, 0.82 - (i % 3) * 0.10, 0.06), shroud,
              (4 + (i % 2) * 4, 0, (i - 2.5) * 2.0))
        b((0.0, 1.42, -0.17), (0.64, 0.56, 0.08), shroud, (6, 0, 0))# cloak
        b((0.0, 1.70, 0.0), (0.42, 0.18, 0.40), dark)               # hood
        b((-0.075, 1.80, 0.15), (0.05, 0.04, 0.02), glow)
        b((0.075, 1.80, 0.15), (0.05, 0.04, 0.02), glow)
        b((0.0, 1.35, 0.14), (0.14, 0.14, 0.05), glow)              # core

    elif kind == "screamer":
        body = (0.72, 0.34, 0.20); dark = (0.20, 0.11, 0.08)
        core = (1.0, 0.55, 0.12); glow = (1.0, 0.82, 0.25)
        _undead_body(boxes, body, dark, torso_w=0.56, torso_h=0.60,
                     torso_d=0.34, torso_y=1.02, head_y=1.54, head_size=0.27,
                     leg_top=0.64, leg_w=0.20, arm_len=0.64, arm_w=0.15,
                     arm_sep=0.38, lean=8.0)
        b((0.0, 1.06, 0.26), (0.44, 0.48, 0.30), _shade(core, .56))# bomb torso
        b((0.0, 1.04, 0.44), (0.20, 0.20, 0.07), core)              # lit core
        b((0.0, 1.30, 0.42), (0.12, 0.12, 0.08), glow)
        b((0.0, 1.52, 0.0), (0.24, 0.16, 0.24), dark)               # fuse cap
        b((0.0, 1.72, 0.02), (0.05, 0.28, 0.05), dark, (8, 0, 0))  # fuse
        b((0.03, 1.88, 0.06), (0.11, 0.11, 0.11), glow)             # spark
        for side in (-1.0, 1.0):
            b((side * 0.075, 1.59, 0.14), (0.05, 0.04, 0.02), glow)
            b((side * 0.20, 1.18, 0.36), (0.09, 0.09, 0.09), core)

    elif kind == "juggernaut":
        body = (0.28, 0.24, 0.22); dark = (0.08, 0.08, 0.09)
        iron = (0.34, 0.36, 0.40); brass = (0.76, 0.55, 0.20)
        glow = (1.0, 0.62, 0.16)
        _undead_body(boxes, body, dark, torso_w=0.86, torso_h=0.80,
                     torso_d=0.48, torso_y=1.18, head_y=1.72, head_size=0.36,
                     leg_top=0.78, leg_w=0.30, arm_len=0.98, arm_w=0.27,
                     arm_sep=0.46, lean=7.0)
        b((0.0, 1.20, 0.31), (0.70, 0.62, 0.10), iron)              # slab plate
        b((0.0, 1.34, 0.37), (0.32, 0.12, 0.04), brass)
        b((0.0, 1.06, 0.37), (0.26, 0.10, 0.04), _shade(iron, .7))
        for side in (-1.0, 1.0):
            b((side * 0.62, 1.55, 0.0), (0.38, 0.25, 0.48), iron,
              (0, 0, side * -8.0))
            b((side * 0.68, 1.35, 0.0), (0.22, 0.26, 0.38), _shade(iron, .74))
            b((side * 0.22, 1.94, 0.0), (0.16, 0.34, 0.16), iron,
              (0, 0, side * -30.0))
            b((side * 0.27, 2.10, 0.0), (0.09, 0.22, 0.10), brass,
              (0, 0, side * -48.0))
            b((side * 0.085, 1.79, 0.19), (0.055, 0.045, 0.025), glow)
            for z in (-0.16, 0.0, 0.16):                            # chains
                b((side * 0.24, 1.20, z), (0.06, 0.50, 0.06), brass,
                  (0, 0, side * 18.0))
        b((0.0, 1.59, 0.19), (0.20, 0.08, 0.035), dark)

    elif kind == "necromancer":
        body = (0.30, 0.22, 0.48); dark = (0.10, 0.07, 0.17)
        robe = (0.18, 0.12, 0.30); bone = (0.82, 0.78, 0.66)
        glow = (0.55, 1.0, 0.58)
        _undead_body(boxes, body, dark, torso_w=0.46, torso_h=0.62,
                     torso_d=0.28, torso_y=1.18, head_y=1.70, head_size=0.30,
                     leg_top=0.0, arm_len=0.80, arm_w=0.13, arm_sep=0.28,
                     lean=4.0)
        b((0.0, 0.74, 0.0), (0.64, 1.30, 0.42), robe)               # long robe
        b((0.0, 0.45, 0.21), (0.46, 0.50, 0.025), _shade(robe, .72))
        b((0.0, 1.78, 0.0), (0.44, 0.22, 0.42), _shade(robe, .82))  # hood
        b((0.0, 1.70, 0.15), (0.20, 0.20, 0.06), dark)
        b((-0.07, 1.72, 0.19), (0.05, 0.04, 0.02), glow)
        b((0.07, 1.72, 0.19), (0.05, 0.04, 0.02), glow)
        b((0.0, 1.48, 0.18), (0.07, 0.07, 0.03), glow)              # third eye
        # Staff held on the right side with a glowing orb.
        b((0.46, 1.04, 0.06), (0.075, 1.82, 0.075), (0.28, 0.20, 0.12),
          (0, 0, -4.0))
        b((0.40, 1.98, 0.06), (0.19, 0.19, 0.19), glow)
        b((0.40, 1.98, 0.06), (0.27, 0.05, 0.27), bone, (0, 0, 45.0))

    elif kind == "hound":
        body = (0.48, 0.30, 0.20); dark = (0.17, 0.10, 0.07)
        bone = (0.82, 0.76, 0.62); glow = (1.0, 0.48, 0.16)
        b((0.0, 0.62, 0.0), (0.38, 0.30, 0.86), body)               # torso
        b((0.0, 0.68, 0.52), (0.34, 0.28, 0.34), _shade(body, 1.10))# head
        b((0.0, 0.62, 0.72), (0.25, 0.17, 0.20), _shade(body, .86)) # snout
        b((0.0, 0.60, 0.825), (0.15, 0.09, 0.035), dark)           # nose/mouth
        b((0.0, 0.56, 0.76), (0.24, 0.05, 0.06), bone)             # teeth
        for side in (-1.0, 1.0):
            b((side * 0.13, 0.86, 0.43), (0.10, 0.22, 0.10), _shade(body, .82),
              (0, 0, side * -18.0))                                 # ears
            b((side * 0.085, 0.73, 0.69), (0.05, 0.04, 0.02), glow)
            for z in (-0.28, 0.30):                                 # legs
                b((side * 0.20, 0.32, z), (0.13, 0.48, 0.15), _shade(body, .88))
                b((side * 0.20, 0.08, z + 0.05), (0.17, 0.09, 0.25), dark)
            for i in range(3):                                      # back spikes
                b((side * 0.08, 0.84, -0.34 + i * 0.20),
                  (0.08, 0.20, 0.08), bone, (-22, 0, 0))
        b((0.0, 0.68, -0.54), (0.13, 0.13, 0.42), _shade(body, .82),
          (-18, 0, 0))                                              # tail
        b((0.0, 0.74, 0.0), (0.42, 0.08, 0.90), _shade(body, .78),
          (0, 0, 0))                                                # saddle spine

    elif kind == "gas_ghoul":
        body = (0.40, 0.58, 0.20); dark = (0.14, 0.18, 0.09)
        gas = (0.48, 0.88, 0.26); glow = (0.62, 1.0, 0.30)
        _undead_body(boxes, body, dark, torso_w=0.60, torso_h=0.62,
                     torso_d=0.36, torso_y=1.08, head_y=1.58, head_size=0.28,
                     leg_top=0.68, leg_w=0.22, arm_len=0.70, arm_w=0.17,
                     arm_sep=0.40, lean=12.0)
        b((0.0, 1.08, 0.24), (0.56, 0.46, 0.24), _shade(gas, .74))  # bloated
        for i, (x, z) in enumerate(((-0.26, -0.24), (0.28, -0.22),
                                    (-0.12, -0.32), (0.16, -0.30))):
            b((x, 1.24, z), (0.17, 0.42, 0.17), _shade(gas, .58))   # gas tanks
            b((x, 1.48, z), (0.10, 0.10, 0.10), glow)
        b((0.0, 1.05, 0.40), (0.20, 0.18, 0.10), gas)              # vent sac
        for i in range(3):                                          # vents
            b((-0.10 + i * 0.10, 0.88, 0.30), (0.05, 0.12, 0.05), glow)
        for side in (-1.0, 1.0):
            b((side * 0.07, 1.64, 0.14), (0.05, 0.04, 0.02), glow)
            b((side * 0.31, 1.18, 0.0), (0.10, 0.10, 0.10), glow)

    elif kind == "banshee":
        body = (0.68, 0.68, 0.82); dark = (0.20, 0.18, 0.28)
        hair = (0.82, 0.80, 0.95); dress = (0.36, 0.34, 0.54)
        glow = (1.0, 0.95, 1.0)
        _undead_body(boxes, body, dark, torso_w=0.42, torso_h=0.60,
                     torso_d=0.24, torso_y=1.24, head_y=1.72, head_size=0.29,
                     leg_top=0.0, arm_len=0.86, arm_w=0.10, arm_sep=0.26,
                     lean=2.0)
        # Flowing ragged dress strips.
        for i in range(7):
            x = -0.27 + i * 0.09
            b((x, 0.50, -0.02), (0.10, 1.02 - (i % 3) * 0.12, 0.07), dress,
              (3 + (i % 2) * 5, 0, (i - 3) * 2.5))
        # Long spectral hair framing a screaming face.
        for side in (-1.0, 1.0):
            for k in range(3):
                b((side * (0.18 + k * 0.04), 1.70 - k * 0.10, -0.04 - k * 0.03),
                  (0.09, 0.66 + k * 0.12, 0.08), hair, (-6, 0, side * -4.0))
            b((side * 0.07, 1.76, 0.155), (0.045, 0.045, 0.02), glow)
        b((0.0, 1.57, 0.15), (0.12, 0.16, 0.035), dark)            # wailing mouth
        b((0.0, 1.50, 0.17), (0.09, 0.05, 0.025), glow)            # inner glow
        b((0.0, 1.32, 0.14), (0.14, 0.14, 0.04), glow)             # chest sigil

    elif kind == "behemoth":
        body = (0.32, 0.18, 0.16); dark = (0.10, 0.06, 0.06)
        plate = (0.24, 0.14, 0.12); bone = (0.88, 0.78, 0.62)
        glow = (1.0, 0.48, 0.14)
        _undead_body(boxes, body, dark, torso_w=0.96, torso_h=0.88,
                     torso_d=0.54, torso_y=1.24, head_y=1.80, head_size=0.42,
                     leg_top=0.84, leg_w=0.34, arm_len=1.06, arm_w=0.30,
                     arm_sep=0.52, lean=9.0)
        b((0.0, 1.26, 0.34), (0.78, 0.66, 0.12), plate)            # chest slab
        b((0.0, 1.36, 0.41), (0.28, 0.28, 0.06), glow)             # molten core
        b((0.0, 1.12, 0.41), (0.42, 0.12, 0.05), _shade(plate, .72))
        for side in (-1.0, 1.0):
            b((side * 0.68, 1.62, 0.0), (0.44, 0.30, 0.54), plate,
              (0, 0, side * -10.0))
            b((side * 0.74, 1.38, 0.0), (0.26, 0.30, 0.44), _shade(plate, .74))
            b((side * 0.25, 2.06, 0.0), (0.18, 0.46, 0.18), bone,
              (0, 0, side * -30.0))
            b((side * 0.36, 2.30, 0.0), (0.11, 0.30, 0.12), bone,
              (0, 0, side * -52.0))
            b((side * 0.095, 1.89, 0.22), (0.07, 0.055, 0.03), glow)
            for i in range(4):                                      # back spikes
                b((side * 0.30, 1.50 - i * 0.12, -0.40 - i * 0.02),
                  (0.14, 0.26, 0.20), bone, (-24 - i * 8, 0, side * 10.0))
        b((0.0, 1.64, 0.22), (0.26, 0.08, 0.04), dark)             # maw
        for side in (-1.0, 1.0):
            b((side * 0.10, 1.61, 0.24), (0.07, 0.15, 0.06), bone, (14, 0, 0))

    elif kind == "thrower":
        body = (0.48, 0.38, 0.28); dark = (0.17, 0.13, 0.10)
        leather = (0.28, 0.19, 0.11); sack = (0.38, 0.34, 0.26)
        glow = (1.0, 0.68, 0.28)
        _undead_body(boxes, body, dark, torso_w=0.58, torso_h=0.64,
                     torso_d=0.32, torso_y=1.12, head_y=1.62, head_size=0.28,
                     leg_top=0.76, leg_w=0.22, arm_len=1.02, arm_w=0.19,
                     arm_sep=0.42, lean=8.0)
        # Leather throwing harness / straps.
        b((0.0, 1.24, 0.0), (0.66, 0.10, 0.38), leather)
        b((0.0, 1.02, 0.0), (0.60, 0.08, 0.34), leather)
        for side in (-1.0, 1.0):
            b((side * 0.30, 1.18, 0.17), (0.08, 0.50, 0.06), leather,
              (0, 0, side * 12.0))
            b((side * 0.24, 1.42, -0.22), (0.22, 0.26, 0.18), sack)
            b((side * 0.07, 1.67, 0.145), (0.055, 0.045, 0.02), glow)
            # Additional heavy throwing arm / oversized hand.
            b((side * 0.52, 1.36, 0.10), (0.20, 0.24, 0.24), _shade(body, .86))
            b((side * 0.56, 1.18, 0.20), (0.26, 0.20, 0.28), dark)
        b((0.0, 1.55, 0.15), (0.16, 0.035, 0.03), dark)
        b((0.0, 1.82, -0.16), (0.28, 0.28, 0.20), sack)            # carried body
        b((0.0, 1.82, -0.03), (0.16, 0.16, 0.12), _shade(body, .8))

    else:
        body = (0.36, 0.52, 0.22); dark = (0.12, 0.14, 0.10)
        _undead_body(boxes, body, dark)

    return boxes


UNDEAD_MODEL_NAMES = [
    "walker", "runner", "brute", "boss", "crawler", "spitter", "bloater",
    "stalker", "shielder", "howler", "wraith", "screamer", "juggernaut",
    "necromancer", "hound", "gas_ghoul", "banshee", "behemoth", "thrower",
    # External CC-BY boss/monster models (see docs/ATTRIBUTION.md), preserved
    # by the generator unless --force is passed.
    "ghost_lady", "phil_the_stick",
]


def build_undead(name):
    writer = GltfWriter()
    material = writer.add_material("undead_" + name, roughness=0.88)
    mesh = writer.add_mesh(undead_boxes(name), material)
    root = writer.add_node("undead_" + name + "_root")
    writer.doc["nodes"][root]["mesh"] = mesh
    writer.set_scene_roots([root])
    return writer


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

def is_external_model(path):
    """True when `path` exists but was not written by this box generator."""
    if not os.path.exists(path):
        return False
    try:
        with open(path, "rb") as handle:
            header = handle.read(20)
            if len(header) < 20 or header[:4] != b"glTF":
                return True
            json_length = struct.unpack("<I", header[12:16])[0]
            doc = json.loads(handle.read(json_length))
        generator = doc.get("asset", {}).get("generator", "")
        return not generator.startswith("wexyron box-model generator")
    except Exception:
        return True


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    force = "--force" in sys.argv

    jobs = [
        ("player.glb", build_player()),
        ("bomb.glb", build_bomb()),
        ("weapon_pistol.glb", build_weapon("weapon_pistol", pistol_boxes)),
        ("weapon_shotgun.glb", build_weapon("weapon_shotgun", shotgun_boxes)),
        ("weapon_sniper.glb", build_weapon("weapon_sniper", sniper_boxes)),
        ("weapon_grenade.glb", build_weapon("weapon_grenade", grenade_boxes)),
        ("weapon_flashbang.glb", build_weapon("weapon_flashbang", flashbang_boxes)),
        ("weapon_rpg.glb", build_weapon("weapon_rpg", rpg_boxes)),
        ("weapon_gatling.glb", build_gatling()),
        ("weapon_ap_mine.glb", build_weapon("weapon_ap_mine", ap_mine_boxes)),
        ("weapon_flamethrower.glb",
         build_weapon("weapon_flamethrower", flamethrower_boxes)),
    ]
    jobs += [("undead_%s.glb" % name, build_undead(name))
             for name in UNDEAD_MODEL_NAMES]

    for filename, writer in jobs:
        path = os.path.join(OUT_DIR, filename)
        if not force and is_external_model(path):
            print(f"{filename:28s} preserved (external model; use --force to overwrite)")
            continue
        doc, binary = writer.finish()
        size = write_glb(path, doc, binary)
        animation_names = [a.get("name", "") for a in doc.get("animations", [])]
        print("%-26s %6d bytes  meshes=%d nodes=%d skins=%d animations=%s"
              % (filename, size, len(doc["meshes"]), len(doc["nodes"]),
                 len(doc.get("skins", [])), animation_names or "[]"))


if __name__ == "__main__":
    main()
