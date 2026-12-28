#!/usr/bin/env python3
"""Optimize the Ghost Lady boss glTF for the game runtime.

The CC-BY "Ghost Lady v2" model by Loves_Art is a high-detail Sketchfab export
with ~2200 cloth/hair simulation bones and dense animation tracks. This script
keeps the original cloth/hair skeleton and animation fidelity while making the
asset practical for real-time rendering:

  * all original bones and animations are preserved (no cloth/hair baking or
    reskinning, so clothing no longer clips through the body),
  * high-bone-count skinned meshes are partitioned into multiple draw parts,
    each using at most 192 bones (the engine's per-draw palette limit) while
    sharing the same skeleton and animations,
  * animation tracks keep only runtime node paths, drop static tracks, and
    share duplicate time accessors (full cloth/hair keyframes preserved),
  * unused vertex attributes / morph targets / unreferenced source data are
    discarded, and duplicate animation time arrays are shared,
  * removes the unused Pratfall/GetUp clips and adds a synthetic CrawlAttack
    clip derived from Crawl with a low forward lunge for crawling melee.

Run from the project root:

    python3 tools/optimize_ghost_lady.py tmp/ghost_lady_v2.glb \
        assets/models/undead_ghost_lady.glb
"""
import hashlib
import json
import os
import struct
import sys

import numpy as np
from scipy.spatial import cKDTree

MAX_BONES_PER_DRAW = 192
CLOTH_PREFIXES = ("Cloth_", "SeamBack_", "SeamSwitch_", "SeamTip_")
HAIR_PREFIX = "Hair"

CORE_BONE_NAMES = {
    "mixamorig:Hips_220", "mixamorig:Spine_193", "mixamorig:Spine1_191",
    "mixamorig:Spine2_183", "mixamorig:Neck_151", "mixamorig:Head_150",
    "mixamorig:LeftShoulder_71", "mixamorig:LeftArm_69",
    "mixamorig:LeftForeArm_67", "mixamorig:LeftHand_66",
    "mixamorig:RightShoulder_181", "mixamorig:RightArm_179",
    "mixamorig:RightForeArm_177", "mixamorig:RightHand_176",
    "mixamorig:LeftUpLeg_14", "mixamorig:LeftLeg_12",
    "mixamorig:LeftFoot_10", "mixamorig:LeftToeBase_8",
    "mixamorig:RightUpLeg_23", "mixamorig:RightLeg_21",
    "mixamorig:RightFoot_19", "mixamorig:RightToeBase_17",
}

COMPONENT_DTYPES = {
    5120: np.int8,
    5121: np.uint8,
    5122: np.int16,
    5123: np.uint16,
    5125: np.uint32,
    5126: np.float32,
}
TYPE_COUNTS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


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


def read_accessor(doc, binary, accessor_index, cache=None):
    if cache is not None and accessor_index in cache:
        return cache[accessor_index]
    a = doc["accessors"][accessor_index]
    bv = doc["bufferViews"][a["bufferView"]]
    dtype = np.dtype(COMPONENT_DTYPES[a["componentType"]]).newbyteorder("<")
    ncomp = TYPE_COUNTS[a["type"]]
    count = a["count"]
    stride = bv.get("byteStride", ncomp * dtype.itemsize)
    start = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
    if stride == ncomp * dtype.itemsize:
        arr = np.frombuffer(binary, dtype=dtype, count=count * ncomp, offset=start)
        arr = arr.reshape(count, ncomp).copy()
    else:
        arr = np.stack([
            np.frombuffer(binary, dtype=dtype, count=ncomp,
                          offset=start + i * stride) for i in range(count)
        ])
    if cache is not None:
        cache[accessor_index] = arr
    return arr


def weighted_kmeans(points, count, seed=20261228, iterations=35):
    points = np.asarray(points, dtype=np.float64)
    count = max(1, min(count, len(points)))
    rng = np.random.default_rng(seed)
    centers = [points[rng.integers(len(points))]]
    for _ in range(1, count):
        d2 = np.min([np.sum((points - c) ** 2, axis=1) for c in centers], axis=0)
        if d2.sum() <= 1e-12:
            centers.append(points[rng.integers(len(points))])
        else:
            centers.append(points[rng.choice(len(points), p=d2 / d2.sum())])
    centers = np.stack(centers)
    labels = np.zeros(len(points), dtype=np.int32)
    for _ in range(iterations):
        d2 = np.sum((points[:, None, :] - centers[None, :, :]) ** 2, axis=2)
        labels = np.argmin(d2, axis=1)
        changed = False
        for k in range(count):
            mask = labels == k
            if not np.any(mask):
                far = int(np.argmax(np.min(d2, axis=1)))
                if labels[far] != k:
                    labels[far] = k
                    changed = True
                centers[k] = points[far]
                continue
            nc = points[mask].mean(axis=0)
            if np.linalg.norm(nc - centers[k]) > 1e-6:
                centers[k] = nc
                changed = True
        if not changed:
            break
    return labels


def optimize(src_path, dst_path):
    doc, src_bin = load_glb(src_path)
    nodes = doc["nodes"]
    old_parent = {}
    for i, n in enumerate(nodes):
        for c in n.get("children", []):
            old_parent[c] = i
    old_mesh_nodes = [i for i, n in enumerate(nodes) if "mesh" in n]

    old_skin = doc["skins"][0]
    old_joints = old_skin["joints"]
    old_joint_index_by_node = {node: i for i, node in enumerate(old_joints)}
    old_ibm = read_accessor(doc, src_bin, old_skin["inverseBindMatrices"])
    old_ibm_mat = np.transpose(old_ibm.reshape(-1, 4, 4), (0, 2, 1))

    # Keep every skeleton/root node; old mesh nodes are replaced by split parts.
    keep_old = [i for i in range(len(nodes)) if i not in set(old_mesh_nodes)]
    old_to_new = {old: new for new, old in enumerate(keep_old)}

    out = {
        "asset": doc.get("asset", {"version": "2.0"}),
        "scene": doc.get("scene", 0),
        "scenes": [],
        "nodes": [],
        "meshes": [],
        "materials": doc.get("materials", []),
        "textures": doc.get("textures", []),
        "images": doc.get("images", []),
        "samplers": doc.get("samplers", []),
        "skins": [],
        "animations": [],
        "accessors": [],
        "bufferViews": [],
        "buffers": [],
    }
    if doc.get("extensionsUsed"):
        out["extensionsUsed"] = doc["extensionsUsed"]

    out_bin = bytearray()
    old_bv_map = {}
    time_accessor_cache = {}

    def append_view(data, target=None):
        while len(out_bin) % 4:
            out_bin.append(0)
        off = len(out_bin)
        out_bin.extend(data)
        view = {"buffer": 0, "byteOffset": off, "byteLength": len(data)}
        if target is not None:
            view["target"] = target
        out["bufferViews"].append(view)
        return len(out["bufferViews"]) - 1

    def add_accessor(data, component_type, type_name, count, target=None,
                     with_bounds=False, normalized=False):
        bv = append_view(data, target)
        acc = {
            "bufferView": bv,
            "componentType": component_type,
            "count": int(count),
            "type": type_name,
        }
        if normalized:
            acc["normalized"] = True
        if with_bounds:
            dtype = np.dtype(COMPONENT_DTYPES[component_type]).newbyteorder("<")
            arr = np.frombuffer(data, dtype=dtype).reshape(count, TYPE_COUNTS[type_name])
            acc["min"] = [float(v) for v in arr.min(axis=0)]
            acc["max"] = [float(v) for v in arr.max(axis=0)]
        out["accessors"].append(acc)
        return len(out["accessors"]) - 1

    def add_float_accessor(values, type_name, target=34962, with_bounds=False):
        arr = np.asarray(values, dtype="<f4")
        return add_accessor(arr.tobytes(), 5126, type_name, arr.shape[0],
                            target=target, with_bounds=with_bounds)

    def remap_view(old_bv):
        if old_bv in old_bv_map:
            return old_bv_map[old_bv]
        bv = doc["bufferViews"][old_bv]
        off = bv.get("byteOffset", 0)
        data = src_bin[off:off + bv["byteLength"]]
        new_bv = append_view(data, bv.get("target"))
        view = {
            "buffer": 0,
            "byteOffset": out["bufferViews"][new_bv]["byteOffset"],
            "byteLength": len(data),
        }
        if "byteStride" in bv:
            view["byteStride"] = bv["byteStride"]
        if "target" in bv:
            view["target"] = bv["target"]
        out["bufferViews"][new_bv] = view
        old_bv_map[old_bv] = new_bv
        return new_bv

    # Copy images/textures/materials.
    for image in out["images"]:
        if "bufferView" in image:
            image["bufferView"] = remap_view(image["bufferView"])
            image.pop("uri", None)

    # Nodes: keep all non-mesh source nodes with original names/transforms.
    for old in keep_old:
        n = nodes[old]
        node = {"name": n.get("name", "")}
        for key in ("translation", "rotation", "scale", "matrix"):
            if key in n:
                node[key] = n[key]
        children = [old_to_new[c] for c in n.get("children", []) if c in old_to_new]
        if children:
            node["children"] = children
        out["nodes"].append(node)
    for scene in doc.get("scenes", []):
        s = dict(scene)
        s["nodes"] = [old_to_new[n] for n in scene.get("nodes", []) if n in old_to_new]
        out["scenes"].append(s)

    # Rebuild each source mesh primitive as one or more <=192-bone skin parts.
    def attributes_for_part(old_attrs, local_positions=None):
        attrs = {}
        if "POSITION" in old_attrs:
            pos = read_accessor(doc, src_bin, old_attrs["POSITION"]).astype("<f4")
            if local_positions is not None:
                pos = local_positions
            attrs["POSITION"] = add_float_accessor(pos, "VEC3", with_bounds=True)
        if "NORMAL" in old_attrs:
            nrm = read_accessor(doc, src_bin, old_attrs["NORMAL"]).astype("<f4")
            if local_positions is not None:
                # local_positions may include duplicated vertices via an index map
                pass
            attrs["NORMAL"] = add_float_accessor(nrm, "VEC3")
        if "TEXCOORD_0" in old_attrs:
            uv = read_accessor(doc, src_bin, old_attrs["TEXCOORD_0"]).astype("<f4")
            attrs["TEXCOORD_0"] = add_float_accessor(uv, "VEC2")
        if "COLOR_0" in old_attrs:
            col = read_accessor(doc, src_bin, old_attrs["COLOR_0"]).astype("<f4")
            if col.shape[1] == 3:
                col = np.concatenate([col, np.ones((len(col), 1), dtype=np.float32)], axis=1)
            attrs["COLOR_0"] = add_float_accessor(col, "VEC4")
        return attrs

    def make_mesh_and_node(part_name, primitive, parent_old_node):
        out_mesh = {"name": part_name, "primitives": [primitive]}
        out["meshes"].append(out_mesh)
        mesh_index = len(out["meshes"]) - 1
        out["nodes"].append({
            "name": part_name,
            "mesh": mesh_index,
            "skin": len(out["skins"]) - 1,
        })
        node_index = len(out["nodes"]) - 1
        parent_new = old_to_new.get(parent_old_node)
        if parent_new is not None:
            out["nodes"][parent_new].setdefault("children", []).append(node_index)
        return node_index

    def build_part(old_mesh_node, prim, pos, nrm, uv, col, joints_arr, weights_arr,
                   indices, used_bone_old_nodes, part_name):
        # Skin local joint list and remapped vertex joints/weights.
        joint_list = sorted(used_bone_old_nodes)
        local_slot = {node: i for i, node in enumerate(joint_list)}
        node_to_skin_joint = {old_joints[i]: i for i in range(len(old_joints))}
        # Map source skin-joint indices to output local slots.
        src_j_to_old_node = [old_joints[i] for i in range(len(old_joints))]
        src_j_to_local = {ji: local_slot[src_j_to_old_node[ji]]
                          for ji in range(len(old_joints))
                          if src_j_to_old_node[ji] in local_slot}
        # IBMs for local joints from original skin rows.
        ibm_rows = []
        for node in joint_list:
            src_j = node_to_skin_joint[node]
            ibm_rows.append(old_ibm[src_j])

        attrs = {}
        attrs["POSITION"] = add_float_accessor(pos, "VEC3", with_bounds=True)
        if nrm is not None:
            attrs["NORMAL"] = add_float_accessor(nrm, "VEC3")
        if uv is not None:
            attrs["TEXCOORD_0"] = add_float_accessor(uv, "VEC2")
        if col is not None:
            attrs["COLOR_0"] = add_float_accessor(col, "VEC4")
        remapped = np.zeros_like(joints_arr, dtype=np.int32)
        for r in range(len(joints_arr)):
            for c in range(4):
                ji = int(joints_arr[r, c])
                remapped[r, c] = src_j_to_local.get(ji, 0)
        # Normalize weights.
        w = weights_arr.astype(np.float32).copy()
        s = w.sum(axis=1, keepdims=True)
        w = np.where(s > 1e-8, w / np.maximum(s, 1e-8), 0.0)
        attrs["JOINTS_0"] = add_accessor(
            remapped.astype(np.uint8).tobytes(), 5121, "VEC4", len(pos), target=34962)
        attrs["WEIGHTS_0"] = add_float_accessor(w, "VEC4")
        # Indices as uint32.
        index_acc = add_accessor(
            indices.astype(np.uint32).tobytes(), 5125, "SCALAR", len(indices),
            target=34963)
        out_prim = {
            "attributes": attrs,
            "indices": index_acc,
            "material": prim.get("material", 0),
            "mode": 4,
        }
        # Skin.
        ibm = np.stack(ibm_rows).astype("<f4") if ibm_rows else np.zeros((1, 16), dtype="<f4")
        ibm_acc = add_accessor(ibm.tobytes(), 5126, "MAT4", len(ibm_rows))
        out["skins"].append({
            "inverseBindMatrices": ibm_acc,
            "joints": [old_to_new[node] for node in joint_list],
        })
        parent_old = old_parent.get(old_mesh_node, -1)
        make_mesh_and_node(part_name, out_prim, parent_old)

    for old_mesh_node in old_mesh_nodes:
        old_mesh = doc["meshes"][nodes[old_mesh_node]["mesh"]]
        for prim_i, prim in enumerate(old_mesh["primitives"]):
            if prim.get("mode", 4) != 4:
                continue
            attrs = prim["attributes"]
            if "JOINTS_0" not in attrs or "WEIGHTS_0" not in attrs:
                # Unskinned fallback: keep as a normal mesh node.
                pos = read_accessor(doc, src_bin, attrs["POSITION"]).astype("<f4")
                nrm = (read_accessor(doc, src_bin, attrs["NORMAL"]).astype("<f4")
                       if "NORMAL" in attrs else None)
                uv = (read_accessor(doc, src_bin, attrs["TEXCOORD_0"]).astype("<f4")
                      if "TEXCOORD_0" in attrs else None)
                col = None
                if "COLOR_0" in attrs:
                    col = read_accessor(doc, src_bin, attrs["COLOR_0"]).astype("<f4")
                    if col.shape[1] == 3:
                        col = np.concatenate([col, np.ones((len(col), 1), dtype=np.float32)], axis=1)
                part_attrs = attributes_for_part(attrs)
                idx = read_accessor(doc, src_bin, prim["indices"]).astype(np.uint32).reshape(-1)
                index_acc = add_accessor(idx.tobytes(), 5125, "SCALAR", len(idx), target=34963)
                out_mesh = {"name": nodes[old_mesh_node].get("name", "mesh"),
                            "primitives": [{"attributes": part_attrs, "indices": index_acc,
                                            "material": prim.get("material", 0), "mode": 4}]}
                out["meshes"].append(out_mesh)
                out["nodes"].append({"name": nodes[old_mesh_node].get("name", "mesh"),
                                     "mesh": len(out["meshes"]) - 1})
                parent_old = old_parent.get(old_mesh_node, -1)
                if parent_old in old_to_new:
                    out["nodes"][old_to_new[parent_old]].setdefault("children", []).append(len(out["nodes"]) - 1)
                continue

            pos = read_accessor(doc, src_bin, attrs["POSITION"]).astype("<f4")
            nrm = (read_accessor(doc, src_bin, attrs["NORMAL"]).astype("<f4")
                   if "NORMAL" in attrs else None)
            uv = (read_accessor(doc, src_bin, attrs["TEXCOORD_0"]).astype("<f4")
                  if "TEXCOORD_0" in attrs else None)
            col = None
            if "COLOR_0" in attrs:
                col = read_accessor(doc, src_bin, attrs["COLOR_0"]).astype("<f4")
                if col.shape[1] == 3:
                    col = np.concatenate([col, np.ones((len(col), 1), dtype=np.float32)], axis=1)
            joints_arr = read_accessor(doc, src_bin, attrs["JOINTS_0"]).astype(np.int32)
            weights_arr = read_accessor(doc, src_bin, attrs["WEIGHTS_0"]).astype("<f4")
            idx = read_accessor(doc, src_bin, prim["indices"]).astype(np.int64).reshape(-1)
            tris = idx.reshape(-1, 3)
            # Unique source bones referenced by this primitive.
            used_mask = weights_arr > 1e-4
            used_j = np.unique(joints_arr[used_mask])
            used_bones = {old_joints[int(j)] for j in used_j
                          if 0 <= int(j) < len(old_joints)}
            base_name = nodes[old_mesh_node].get("name", "mesh") + "_p%d" % prim_i
            if len(used_bones) <= MAX_BONES_PER_DRAW:
                build_part(old_mesh_node, prim, pos, nrm, uv, col,
                           joints_arr, weights_arr, idx, used_bones, base_name)
            else:
                # Partition triangles until each part's union of bones fits the
                # per-draw palette limit.
                tri_centroids = pos[tris].mean(axis=1)
                groups = [np.arange(len(tris), dtype=np.int64)]

                def bones_in_tris(tri_indices):
                    vids = np.unique(tris[tri_indices].reshape(-1))
                    js = np.unique(joints_arr[vids][weights_arr[vids] > 1e-4])
                    return {old_joints[int(j)] for j in js
                            if 0 <= int(j) < len(old_joints)}

                def split_group(tri_indices, seed):
                    labels = weighted_kmeans(tri_centroids[tri_indices], 2, seed=seed, iterations=20)
                    return [tri_indices[labels == 0], tri_indices[labels == 1]]

                ready = []
                seed = 1
                work = [(groups[0], bones_in_tris(groups[0]))]
                while work:
                    tri_group, bone_set = work.pop()
                    if len(bone_set) <= MAX_BONES_PER_DRAW or len(tri_group) <= 200:
                        ready.append((tri_group, bone_set))
                        continue
                    for sub in split_group(tri_group, seed):
                        seed += 1
                        if len(sub):
                            work.append((sub, bones_in_tris(sub)))
                print("split %s into %d cloth parts (bones: %s)" % (
                    base_name, len(ready), sorted(len(b) for _, b in ready)))
                for part_i, (tri_group, bone_set) in enumerate(ready):
                    local_verts, inverse = np.unique(tris[tri_group].reshape(-1),
                                                     return_inverse=True)
                    local_tris = inverse.reshape(-1, 3)
                    build_part(old_mesh_node, prim,
                               pos[local_verts],
                               nrm[local_verts] if nrm is not None else None,
                               uv[local_verts] if uv is not None else None,
                               col[local_verts] if col is not None else None,
                               joints_arr[local_verts],
                               weights_arr[local_verts],
                               local_tris.reshape(-1),
                               bone_set, "%s_%02d" % (base_name, part_i))

    # ── Animations ──────────────────────────────────────────────────────────
    # Every node that is skinned or an ancestor of a skinned node needs its
    # animation tracks kept. All helper cloth/hair bones are real skin joints
    # in the multi-part meshes.
    used_skin_nodes = set()
    for skin in out["skins"]:
        used_skin_nodes.update(skin["joints"])
    needed_bones = set()
    for old in range(len(nodes)):
        if old not in old_to_new:
            continue
        # Check if this node is a joint in any output skin (by old->new map).
        pass
    needed_new_nodes = set()
    for skin in out["skins"]:
        for node in skin["joints"]:
            cur = node
            while cur >= 0:
                if cur in needed_new_nodes:
                    break
                needed_new_nodes.add(cur)
                # parent of output node from original map inverse is complex;
                # derive parent map below.
                break
    # Build output parent map including new mesh nodes.
    out_parent = {}
    for i, n in enumerate(out["nodes"]):
        for c in n.get("children", []):
            out_parent[c] = i
    for node in list(needed_new_nodes):
        cur = out_parent.get(node, -1)
        while cur >= 0 and cur not in needed_new_nodes:
            needed_new_nodes.add(cur)
            cur = out_parent.get(cur, -1)
    # Translate needed new nodes back to old node identity for rest comparison.
    new_to_old = {new: old for old, new in old_to_new.items()}

    def node_rest_value(old_node, path):
        n = nodes[old_node]
        if path == "translation":
            return np.array(n.get("translation", [0.0, 0.0, 0.0]), dtype=np.float64)
        if path == "rotation":
            return np.array(n.get("rotation", [0.0, 0.0, 0.0, 1.0]), dtype=np.float64)
        return np.array(n.get("scale", [1.0, 1.0, 1.0]), dtype=np.float64)

    def write_time_accessor(values):
        arr = np.asarray(values, dtype="<f4")
        key = hashlib.blake2b(arr.tobytes(), digest_size=16).digest()
        if key in time_accessor_cache:
            return time_accessor_cache[key]
        acc = add_accessor(arr.tobytes(), 5126, "SCALAR", len(arr),
                           with_bounds=False)
        out["accessors"][acc]["min"] = [float(arr[0])]
        out["accessors"][acc]["max"] = [float(arr[-1])]
        time_accessor_cache[key] = acc
        return acc

    for anim in doc.get("animations", []):
        if anim.get("name") in ("Pratfall", "GetUp"):
            continue
        smp_old = anim.get("samplers", [])
        channels = []
        samplers = []
        acc_cache = {}
        for ch in anim.get("channels", []):
            target = ch.get("target", {})
            old_node = target.get("node", -1)
            path = target.get("path", "")
            if path not in ("translation", "rotation", "scale"):
                continue
            new_node = old_to_new.get(old_node)
            if new_node is None or new_node not in needed_new_nodes:
                continue
            src_sampler = smp_old[ch.get("sampler", -1)] if ch.get("sampler", -1) < len(smp_old) else None
            if src_sampler is None:
                continue
            times = read_accessor(doc, src_bin, src_sampler["input"], acc_cache).reshape(-1).astype(np.float64)
            values = read_accessor(doc, src_bin, src_sampler["output"], acc_cache).astype(np.float64)
            comps = values.shape[1]
            rest = node_rest_value(old_node, path)
            # Static track: skip if it matches rest; otherwise keep two keys.
            if np.max(np.abs(values - values[0])) < 1e-5:
                if np.max(np.abs(values[0] - rest)) < 1e-5:
                    continue
                times = np.array([0.0, max(1e-4, float(times[-1]))], dtype=np.float64)
                values = np.stack([values[0], values[0]])
            else:
                if len(times) > 2 and times[0] > 1e-6:
                    times = np.concatenate([[0.0], times])
                    values = np.concatenate([values[:1], values], axis=0)
            input_acc = write_time_accessor(times.astype("<f4"))
            output_acc = add_float_accessor(values.astype("<f4"), "VEC%d" % comps,
                                            target=None)
            sampler_index = len(samplers)
            samplers.append({
                "input": input_acc,
                "output": output_acc,
                "interpolation": src_sampler.get("interpolation", "LINEAR"),
            })
            channels.append({
                "sampler": sampler_index,
                "target": {"node": new_node, "path": path},
            })
        if channels:
            out["animations"].append({
                "name": anim.get("name", ""),
                "channels": channels,
                "samplers": samplers,
            })

    # ── Synthetic CrawlAttack clip ──────────────────────────────────────────
    # Sample the source Crawl animation and apply a short low forward lunge to
    # every bone, preserving cloth/hair consistency.
    src_crawl = next((a for a in doc.get("animations", []) if a.get("name") == "Crawl"), None)
    if src_crawl is not None:
        attack_duration = 0.9
        sample_count = max(2, int(round(attack_duration * 30.0)) + 1)
        attack_times = np.linspace(0.0, attack_duration, sample_count)
        u = attack_times / attack_duration
        pulse = np.sin(np.pi * u) ** 1.15
        crawl_times = 0.30 + u * 1.35
        smp = src_crawl.get("samplers", [])
        lookup = {}
        for ch in src_crawl.get("channels", []):
            target = ch.get("target", {})
            path = target.get("path", "")
            oi = ch.get("sampler", -1)
            if path in ("translation", "rotation", "scale") and 0 <= oi < len(smp):
                lookup[(target.get("node", -1), path)] = smp[oi]
        acc_cache = {}

        def sample_src(old_node, path, comps):
            if (old_node, path) in lookup:
                s = lookup[(old_node, path)]
                tv = read_accessor(doc, src_bin, s["input"], acc_cache).reshape(-1).astype(np.float64)
                vv = read_accessor(doc, src_bin, s["output"], acc_cache).reshape(-1, comps).astype(np.float64)
                return np.stack([np.interp(crawl_times, tv, vv[:, c])
                                 for c in range(comps)], axis=-1)
            return np.broadcast_to(node_rest_value(old_node, path),
                                   (sample_count, comps)).copy()

        def qnorm(q):
            n = np.linalg.norm(q, axis=-1, keepdims=True)
            return q / np.maximum(n, 1e-12)

        def trs_to_mats(t, q, s):
            q = qnorm(q)
            x, y, z, w = q[:, 0], q[:, 1], q[:, 2], q[:, 3]
            R = np.empty((len(t), 3, 3), dtype=np.float64)
            R[:, 0, 0] = 1 - 2 * (y * y + z * z)
            R[:, 0, 1] = 2 * (x * y - z * w)
            R[:, 0, 2] = 2 * (x * z + y * w)
            R[:, 1, 0] = 2 * (x * y + z * w)
            R[:, 1, 1] = 1 - 2 * (x * x + z * z)
            R[:, 1, 2] = 2 * (y * z - x * w)
            R[:, 2, 0] = 2 * (x * z - y * w)
            R[:, 2, 1] = 2 * (y * z + x * w)
            R[:, 2, 2] = 1 - 2 * (x * x + y * y)
            R *= s[:, None, :]
            M = np.zeros((len(t), 4, 4), dtype=np.float64)
            M[:, :3, :3] = R
            M[:, :3, 3] = t
            M[:, 3, 3] = 1.0
            return M

        local_cache = {}

        def local_anim(old_node):
            if old_node in local_cache:
                return local_cache[old_node]
            n = nodes[old_node]
            if "matrix" in n:
                M = np.array(n["matrix"], dtype=np.float64).reshape(4, 4).T
                res = np.broadcast_to(M, (sample_count, 4, 4)).copy()
            else:
                t = sample_src(old_node, "translation", 3)
                q = qnorm(sample_src(old_node, "rotation", 4))
                s = sample_src(old_node, "scale", 3)
                res = trs_to_mats(t, q, s)
            local_cache[old_node] = res
            return res

        global_cache = {}

        def global_anim(old_node):
            if old_node in global_cache:
                return global_cache[old_node]
            local = local_anim(old_node)
            p = old_parent.get(old_node, -1)
            res = global_anim(p) @ local if p >= 0 else local
            global_cache[old_node] = res
            return res

        # Forward (+Z) pounce + slight downward-forward pitch.
        ang = np.radians(16.0) * pulse
        ca, sa = np.cos(ang), np.sin(ang)
        motion = np.zeros((sample_count, 4, 4), dtype=np.float64)
        motion[:, 0, 0] = 1.0
        motion[:, 1, 1] = ca
        motion[:, 1, 2] = -sa
        motion[:, 2, 1] = sa
        motion[:, 2, 2] = ca
        motion[:, 3, 3] = 1.0
        motion[:, 1, 3] = 0.08 * pulse
        motion[:, 2, 3] = 0.55 * pulse

        def mat_to_trs(mats):
            t = mats[:, :3, 3]
            cols = mats[:, :3, :3]
            sx = np.maximum(np.linalg.norm(cols[:, :, 0], axis=1), 1e-6)
            sy = np.maximum(np.linalg.norm(cols[:, :, 1], axis=1), 1e-6)
            sz = np.maximum(np.linalg.norm(cols[:, :, 2], axis=1), 1e-6)
            r = cols.copy()
            r[:, :, 0] /= sx[:, None]
            r[:, :, 1] /= sy[:, None]
            r[:, :, 2] /= sz[:, None]
            r[:, :, 0] /= np.maximum(np.linalg.norm(r[:, :, 0], axis=1, keepdims=True), 1e-9)
            dot = np.sum(r[:, :, 0] * r[:, :, 1], axis=1, keepdims=True)
            r[:, :, 1] -= dot * r[:, :, 0]
            r[:, :, 1] /= np.maximum(np.linalg.norm(r[:, :, 1], axis=1, keepdims=True), 1e-9)
            r[:, :, 2] = np.cross(r[:, :, 0], r[:, :, 1])
            q = np.zeros((len(mats), 4), dtype=np.float64)
            for i in range(len(mats)):
                R = r[i]
                a00, a01, a02 = R[0]
                a10, a11, a12 = R[1]
                a20, a21, a22 = R[2]
                tr = a00 + a11 + a22
                if tr > 0:
                    s = np.sqrt(tr + 1.0) * 2.0
                    q[i] = ((a21 - a12) / s, (a02 - a20) / s,
                            (a10 - a01) / s, 0.25 * s)
                elif a00 > a11 and a00 > a22:
                    s = np.sqrt(1.0 + a00 - a11 - a22) * 2.0
                    q[i] = (0.25 * s, (a01 + a10) / s,
                            (a02 + a20) / s, (a21 - a12) / s)
                elif a11 > a22:
                    s = np.sqrt(1.0 + a11 - a00 - a22) * 2.0
                    q[i] = ((a01 + a10) / s, 0.25 * s,
                            (a12 + a21) / s, (a02 - a20) / s)
                else:
                    s = np.sqrt(1.0 + a22 - a00 - a11) * 2.0
                    q[i] = ((a02 + a20) / s, (a12 + a21) / s,
                            0.25 * s, (a10 - a01) / s)
            return t, qnorm(q), np.stack([sx, sy, sz], axis=1)

        # Build output clip by evaluating all animated output bones.
        anim_channels = []
        anim_samplers = []
        time_acc = write_time_accessor(attack_times.astype("<f4"))

        def add_ch(node_index, path, values, comps):
            out_acc = add_float_accessor(values.astype("<f4"), "VEC%d" % comps, target=None)
            si = len(anim_samplers)
            anim_samplers.append({"input": time_acc, "output": out_acc, "interpolation": "LINEAR"})
            anim_channels.append({"sampler": si, "target": {"node": node_index, "path": path}})

        # Animate every skeleton node that has a parent chain from root; only
        # joints plus their ancestors are needed by the skinning pipeline.
        for old_node, new_node in old_to_new.items():
            if new_node not in needed_new_nodes:
                continue
            n = nodes[old_node]
            if "matrix" in n:
                continue
            # Local transform from Crawl; for Hips apply the root-space lunge.
            t = sample_src(old_node, "translation", 3)
            q = qnorm(sample_src(old_node, "rotation", 4))
            s = sample_src(old_node, "scale", 3)
            if old_node == next(i for i, nd in enumerate(nodes)
                                if nd.get("name") == "mixamorig:Hips_220"):
                local_m = trs_to_mats(t, q, s)
                posed = motion @ local_m
                t, q, s = mat_to_trs(posed)
            # Skip channels that only differ from rest by nothing? Write all.
            add_ch(new_node, "translation", t, 3)
            add_ch(new_node, "rotation", q, 4)
            add_ch(new_node, "scale", s, 3)
        out["animations"].append({
            "name": "CrawlAttack",
            "channels": anim_channels,
            "samplers": anim_samplers,
        })

    out["asset"].setdefault("extras", {})
    out["asset"]["extras"]["optimized_for_wexyron"] = (
        "multi-part <=192-bone skinning; exact source cloth/hair skeleton and "
        "animation retained; CrawlAttack derived from Crawl"
    )
    out["buffers"] = [{"byteLength": len(out_bin)}]
    write_glb(dst_path, out, bytes(out_bin))
    print("optimized %s -> %s (%d bytes, %d nodes, %d parts/skins, %d clips)" % (
        src_path, dst_path, os.path.getsize(dst_path), len(out["nodes"]),
        len(out["skins"]), len(out["animations"])))


def main(argv):
    src = argv[0] if len(argv) > 0 else "tmp/ghost_lady_v2.glb"
    dst = argv[1] if len(argv) > 1 else "assets/models/undead_ghost_lady.glb"
    optimize(src, dst)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
