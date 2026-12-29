#!/usr/bin/env python3
"""Extract the drivable vehicle models from tmp/cars&vehicles/.

Outputs normalised GLBs under assets/models/vehicles/ with separate named
wheel (and turret, where present) nodes so the runtime can spin/steer them.
Each vehicle is oriented with +Z forward, +Y up, bottom-centre origin, metres.
"""
import copy
import json
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract_props as ep

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TMP = os.path.join(ROOT, "tmp", "cars&vehicles")
OUT = os.path.join(ROOT, "assets", "models", "vehicles")


# ---------------------------------------------------------------------------
# Source extraction
# ---------------------------------------------------------------------------

def read_source_parts(doc, binary):
    """Return one dict per source primitive with world-space geometry."""
    nodes = doc.get("nodes", [])
    meshes = doc.get("meshes", [])
    globals_ = ep.global_matrices(doc)
    parent = {}
    for i, n in enumerate(nodes):
        for c in n.get("children", []):
            parent[c] = i

    def ancestors(i):
        out = []
        cur = i
        while cur is not None:
            name = nodes[cur].get("name", "")
            if name:
                out.append(name)
            cur = parent.get(cur)
        return out

    parts = []
    for i, n in enumerate(nodes):
        if "mesh" not in n:
            continue
        g = globals_[i]
        rot = g[:3, :3].copy()
        try:
            nrm_mat = np.linalg.inv(rot).T
        except np.linalg.LinAlgError:
            nrm_mat = rot
        names = ancestors(i)
        for prim in meshes[n["mesh"]].get("primitives", []):
            if prim.get("mode", 4) != 4:
                continue
            pos = ep.read_accessor(doc, binary, prim["attributes"]["POSITION"]).astype(np.float64)
            p4 = np.concatenate([pos, np.ones((len(pos), 1))], axis=1)
            wpos = (g @ p4.T).T[:, :3]
            if "NORMAL" in prim["attributes"]:
                nrm = ep.read_accessor(doc, binary, prim["attributes"]["NORMAL"]).astype(np.float64)
                wn = (nrm_mat @ nrm.T).T
                lens = np.linalg.norm(wn, axis=1, keepdims=True)
                wn = wn / np.maximum(lens, 1e-9)
            else:
                wn = np.zeros_like(wpos)
            if "TEXCOORD_0" in prim["attributes"]:
                uv = ep.read_accessor(doc, binary, prim["attributes"]["TEXCOORD_0"]).astype(np.float64)
            else:
                uv = np.zeros((len(pos), 2), dtype=np.float64)
            if "indices" in prim:
                idx = ep.read_accessor(doc, binary, prim["indices"]).astype(np.int64).reshape(-1)
            else:
                idx = np.arange(len(pos), dtype=np.int64)
            # Make sure the reference triangles cover the actual vertex bounds.
            used = np.unique(idx)
            lo = wpos[used].min(axis=0)
            hi = wpos[used].max(axis=0)
            parts.append({
                "node": i,
                "node_name": n.get("name", ""),
                "names": names,
                "pos": wpos,
                "normal": wn,
                "uv": uv,
                "indices": idx,
                "material": prim.get("material", -1),
                "min": lo,
                "max": hi,
                "center": (lo + hi) * 0.5,
            })
    return parts


def names_text(part):
    return " ".join(part["names"]).lower()


def subset_part(part, tri_mask, keep=True):
    """Split a primitive by a boolean mask over triangles."""
    tris = part["indices"].reshape(-1, 3)
    sel = tris[tri_mask if keep else ~tri_mask]
    out = dict(part)
    if len(sel) == 0:
        return None
    out["indices"] = sel.reshape(-1).copy()
    used = np.unique(out["indices"])
    out["min"] = part["pos"][used].min(axis=0)
    out["max"] = part["pos"][used].max(axis=0)
    out["center"] = (out["min"] + out["max"]) * 0.5
    return out


# ---------------------------------------------------------------------------
# Output GLB builder
# ---------------------------------------------------------------------------

class GlbBuilder:
    def __init__(self, source_doc, source_binary, attribution):
        self.src_doc = source_doc
        self.src_bin = source_binary
        self.doc = {
            "asset": {"version": "2.0", "generator": "wexyron extract_vehicles.py",
                      "extras": {"attribution": attribution}},
            "scene": 0,
            "scenes": [{"name": "Scene", "nodes": [0]}],
            "nodes": [{"name": "vehicle", "children": []}],
            "meshes": [],
            "materials": [],
            "textures": [],
            "images": [],
            "samplers": [],
            "accessors": [],
            "bufferViews": [],
            "buffers": [],
        }
        self.bin = bytearray()
        self.mat_map = {}
        self.tex_map = {}
        self.img_map = {}
        self.sampler_map = {}

    def append_view(self, data, target=None, stride=None):
        while len(self.bin) % 4:
            self.bin.append(0)
        off = len(self.bin)
        self.bin.extend(data)
        bv = {"buffer": 0, "byteOffset": off, "byteLength": len(data)}
        if target is not None:
            bv["target"] = target
        if stride is not None:
            bv["byteStride"] = stride
        self.doc["bufferViews"].append(bv)
        return len(self.doc["bufferViews"]) - 1

    def add_accessor(self, data, comp_type, type_name, count, target=None, minmax=None):
        bv = self.append_view(data, target)
        acc = {"bufferView": bv, "componentType": comp_type,
               "count": int(count), "type": type_name}
        if minmax is not None:
            acc["min"], acc["max"] = minmax
        self.doc["accessors"].append(acc)
        return len(self.doc["accessors"]) - 1

    def _get_image(self, src_img_idx, sampler_idx):
        if src_img_idx in self.img_map:
            img_out = self.img_map[src_img_idx]
        else:
            im = self.src_doc["images"][src_img_idx]
            if "bufferView" not in im:
                raise ValueError("external vehicle images are not supported")
            sbv = self.src_doc["bufferViews"][im["bufferView"]]
            off = sbv.get("byteOffset", 0)
            data = self.src_bin[off:off + sbv["byteLength"]]
            bv = self.append_view(data)
            self.doc["images"].append({"bufferView": bv,
                                       "mimeType": im.get("mimeType", "image/png")})
            img_out = len(self.doc["images"]) - 1
            self.img_map[src_img_idx] = img_out

        src_textures = self.src_doc.get("textures", [])
        src_samplers = self.src_doc.get("samplers", [])
        if sampler_idx is None and src_textures:
            sampler_idx = src_textures[0].get("sampler")
        key = (img_out, sampler_idx)
        if key in self.tex_map:
            return self.tex_map[key]
        sampler_out = None
        if sampler_idx is not None and sampler_idx < len(src_samplers):
            s = {k: src_samplers[sampler_idx][k] for k in
                 ("magFilter", "minFilter", "wrapS", "wrapT")
                 if k in src_samplers[sampler_idx]}
            if s not in self.doc["samplers"]:
                self.doc["samplers"].append(s)
            sampler_out = self.doc["samplers"].index(s)
        tex = {"source": img_out}
        if sampler_out is not None:
            tex["sampler"] = sampler_out
        self.doc["textures"].append(tex)
        self.tex_map[key] = len(self.doc["textures"]) - 1
        return self.tex_map[key]

    def get_material(self, src_mat_idx):
        if src_mat_idx in self.mat_map:
            return self.mat_map[src_mat_idx]
        mats = self.src_doc.get("materials", [])
        name = "material"
        new_mat = {
            "name": name,
            "doubleSided": True,
            "pbrMetallicRoughness": {
                "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
                "metallicFactor": 0.0,
                "roughnessFactor": 0.8,
            },
        }
        if 0 <= src_mat_idx < len(mats):
            src = mats[src_mat_idx]
            name = src.get("name", name)
            pbr = src.get("pbrMetallicRoughness", {})
            new_mat["name"] = name
            new_mat["pbrMetallicRoughness"]["baseColorFactor"] = list(
                pbr.get("baseColorFactor", [1.0, 1.0, 1.0, 1.0]))
            new_mat["pbrMetallicRoughness"]["metallicFactor"] = float(
                pbr.get("metallicFactor", 0.0))
            new_mat["pbrMetallicRoughness"]["roughnessFactor"] = float(
                pbr.get("roughnessFactor", 0.8))
            if "baseColorTexture" in pbr:
                ti = pbr["baseColorTexture"].get("index")
                src_tex = self.src_doc.get("textures", [])[ti] if ti is not None else {}
                if "source" in src_tex:
                    out_ti = self._get_image(src_tex["source"], src_tex.get("sampler"))
                    new_mat["pbrMetallicRoughness"]["baseColorTexture"] = {"index": out_ti}
            if "emissiveFactor" in src:
                new_mat["emissiveFactor"] = list(src["emissiveFactor"])
            if "emissiveTexture" in src:
                ti = src["emissiveTexture"].get("index")
                src_tex = self.src_doc.get("textures", [])[ti] if ti is not None else {}
                if "source" in src_tex:
                    out_ti = self._get_image(src_tex["source"], src_tex.get("sampler"))
                    new_mat["emissiveTexture"] = {"index": out_ti}
            if "alphaMode" in src:
                new_mat["alphaMode"] = src["alphaMode"]
            if "alphaCutoff" in src:
                new_mat["alphaCutoff"] = src["alphaCutoff"]
        self.doc["materials"].append(new_mat)
        self.mat_map[src_mat_idx] = len(self.doc["materials"]) - 1
        return self.mat_map[src_mat_idx]

    def add_solid_material(self, name, rgba):
        mat = {
            "name": name,
            "doubleSided": True,
            "pbrMetallicRoughness": {
                "baseColorFactor": list(rgba),
                "metallicFactor": 0.0,
                "roughnessFactor": 0.8,
            },
        }
        self.doc["materials"].append(mat)
        idx = len(self.doc["materials"]) - 1
        self.mat_map[idx] = idx
        return idx

    def add_node(self, name, translation, prim_groups):
        """prim_groups: list of dicts pos/normal/uv/indices/material."""
        grouped = {}
        for p in prim_groups:
            if len(p["indices"]) == 0:
                continue
            m = self.get_material(p["material"]) if not isinstance(p["material"], str) else p["material"]
            grouped.setdefault(m, []).append(p)
        prims = []
        for mat_idx, plist in grouped.items():
            pos_list, nrm_list, uv_list, idx_list = [], [], [], []
            base = 0
            for p in plist:
                pos_list.append(p["pos"].astype("<f4"))
                nrm_list.append(p["normal"].astype("<f4"))
                uv_list.append(p["uv"].astype("<f4"))
                idx_list.append((p["indices"].astype(np.uint32) + base))
                base += len(p["pos"])
            pos = np.concatenate(pos_list)
            nrm = np.concatenate(nrm_list)
            uv = np.concatenate(uv_list)
            idx = np.concatenate(idx_list)
            pos_acc = self.add_accessor(pos.tobytes(), 5126, "VEC3", len(pos), 34962,
                                        ([float(x) for x in pos.min(0)], [float(x) for x in pos.max(0)]))
            nrm_acc = self.add_accessor(nrm.tobytes(), 5126, "VEC3", len(nrm), 34962)
            uv_acc = self.add_accessor(uv.tobytes(), 5126, "VEC2", len(uv), 34962)
            idx_acc = self.add_accessor(idx.tobytes(), 5125, "SCALAR", len(idx), 34963)
            prims.append({"attributes": {"POSITION": pos_acc, "NORMAL": nrm_acc,
                                         "TEXCOORD_0": uv_acc},
                          "indices": idx_acc, "mode": 4, "material": mat_idx})
        if not prims:
            return None
        self.doc["meshes"].append({"name": name, "primitives": prims})
        mesh_index = len(self.doc["meshes"]) - 1
        node = {"name": name, "mesh": mesh_index}
        if translation is not None and any(abs(float(x)) > 1e-6 for x in translation):
            node["translation"] = [float(x) for x in translation]
        self.doc["nodes"].append(node)
        self.doc["nodes"][0]["children"].append(len(self.doc["nodes"]) - 1)
        return len(self.doc["nodes"]) - 1

    def write(self, path):
        for key in ("materials", "textures", "images", "samplers"):
            if not self.doc[key]:
                del self.doc[key]
        self.doc["buffers"] = [{"byteLength": len(self.bin)}]
        os.makedirs(os.path.dirname(path), exist_ok=True)
        ep.write_glb(path, self.doc, bytes(self.bin))
        print("wrote", path)


# ---------------------------------------------------------------------------
# Geometry helpers
# ---------------------------------------------------------------------------

def local_transform(source_to_local_fn, source_to_normal_fn):
    return source_to_local_fn, source_to_normal_fn


def make_local_fn(origin, mode):
    """Transform source coordinates to local +Z-forward, bottom-centre space.

    `mode` is "-X" (front along source -X), "+Z" (front along source +Z), or a
    tuple (fx, fz) giving the source-space forward direction.
    """
    ox, oy, oz = [float(x) for x in origin]
    if mode == "-X":
        fx, fz = -1.0, 0.0
    elif mode == "+Z":
        fx, fz = 0.0, 1.0
    else:
        fx, fz = mode
        length = math.hypot(fx, fz)
        fx, fz = fx / length, fz / length
    if abs(fx) < 1e-9 and abs(fz - 1.0) < 1e-9:
        def pos_fn(p):
            out = p.copy()
            out[:, 0] -= ox
            out[:, 1] -= oy
            out[:, 2] -= oz
            return out
        def nrm_fn(n):
            return n.copy()
        return pos_fn, nrm_fn

    # local_x = fz*x - fx*z, local_z = fx*x + fz*z (proper rotation).
    def pos_fn(p):
        out = np.empty_like(p)
        dx = p[:, 0] - ox
        dz = p[:, 2] - oz
        out[:, 0] = fz * dx - fx * dz
        out[:, 1] = p[:, 1] - oy
        out[:, 2] = fx * dx + fz * dz
        return out
    def nrm_fn(n):
        out = np.empty_like(n)
        out[:, 0] = fz * n[:, 0] - fx * n[:, 2]
        out[:, 1] = n[:, 1]
        out[:, 2] = fx * n[:, 0] + fz * n[:, 2]
        return out
    return pos_fn, nrm_fn


def wheel_forward_axis(wheel_centers):
    """Estimate the source XZ forward direction of a 4-wheel vehicle.

    Uses the major principal axis of the four wheel centres (the long edge of
    the wheel rectangle, not a diagonal) and orients it toward source -X.
    """
    c = np.asarray(wheel_centers)
    if len(c) < 2:
        return -1.0, 0.0
    pts = c[:, [0, 2]]
    pts = pts - pts.mean(axis=0)
    cov = pts.T @ pts
    vals, vecs = np.linalg.eigh(cov)
    axis = vecs[:, int(np.argmax(vals))]
    fx, fz = float(axis[0]), float(axis[1])
    if fx > 0:
        fx, fz = -fx, -fz
    length = math.hypot(fx, fz)
    return (fx / length, fz / length) if length > 1e-9 else (-1.0, 0.0)


def to_local_part(part, pos_fn, nrm_fn, pivot_src=None):
    pos = pos_fn(part["pos"])
    nrm = nrm_fn(part["normal"])
    if pivot_src is not None:
        pivot_local = pos_fn(np.asarray([pivot_src], dtype=np.float64))[0]
    else:
        pivot_local = np.zeros(3)
    pos = pos - pivot_local
    out = dict(part)
    out["pos"] = pos
    out["normal"] = nrm
    out["pivot_local"] = pivot_local
    return out


def combine_bbox(parts, key="min", max_key="max"):
    lo = np.min([p["min"] for p in parts], axis=0)
    hi = np.max([p["max"] for p in parts], axis=0)
    return lo, hi


def build_part_node(builder, name, parts, src_pos_fn, src_nrm_fn, pivot_src):
    pivot_local = src_pos_fn(np.asarray([pivot_src], dtype=np.float64))[0]
    prims = []
    for part in parts:
        lp = to_local_part(part, src_pos_fn, src_nrm_fn, pivot_src)
        prims.append({"pos": lp["pos"], "normal": lp["normal"], "uv": lp["uv"],
                      "indices": lp["indices"], "material": part["material"]})
    builder.add_node(name, pivot_local, prims)
    return pivot_local


# ---------------------------------------------------------------------------
# F-series (3 variants side by side along source Z)
# ---------------------------------------------------------------------------

def export_f_series():
    src_path = os.path.join(TMP, "f-series_light_vehicles_v1.glb")
    doc, binary = ep.load_glb(src_path)
    parts = read_source_parts(doc, binary)
    attribution = ("F-series light vehicles (V1) by EddyNL, CC BY 4.0, "
                   "https://sketchfab.com/3d-models/f-series-light-vehicles-v1-acc5ab0ec0a946faba7d9cd364302f4e")
    variants = {
        "f_ic": [],
        "f_uc": [],
        "f_at": [],
    }
    for p in parts:
        zc = p["center"][2]
        if zc < -1.5:
            variants["f_uc"].append(p)
        elif zc > 1.8:
            variants["f_at"].append(p)
        else:
            variants["f_ic"].append(p)

    meta = {}
    for vid, vparts in variants.items():
        commander_mg_pivot = None
        commander_mg_muzzle = None
        # Wheel centres come from the ground-touching tread meshes.
        wheel_centers = []
        for p in vparts:
            nt = names_text(p)
            if "tire treads" in nt:
                c = p["center"].copy()
                c[1] = (p["min"][1] + p["max"][1]) * 0.5
                wheel_centers.append(c)
        # Keep exactly the 4 road wheels (deduplicate near-identical centres).
        uniq = []
        for c in wheel_centers:
            if not any(np.linalg.norm(c - u) < 0.25 for u in uniq):
                uniq.append(c)
        wheel_centers = uniq
        lo, hi = combine_bbox(vparts)
        if len(wheel_centers) >= 2:
            wc_mean = np.mean(np.asarray(wheel_centers), axis=0)
            origin = np.array([wc_mean[0], lo[1], wc_mean[2]])
            forward = wheel_forward_axis(wheel_centers)
        else:
            origin = np.array([(lo[0] + hi[0]) * 0.5, lo[1], (lo[2] + hi[2]) * 0.5])
            forward = (-1.0, 0.0)
        src_pos_fn, src_nrm_fn = make_local_fn(origin, forward)

        wheel_of_part = {}
        other_parts = []
        for idx, p in enumerate(vparts):
            nt = names_text(p)
            is_wheelish = ("tire" in nt or "lugnut" in nt) and "tire frame" not in nt
            assigned = None
            if is_wheelish and wheel_centers:
                d = [math.hypot(p["center"][0] - c[0], p["center"][2] - c[2]) for c in wheel_centers]
                bi = int(np.argmin(d))
                if d[bi] < 0.55:
                    assigned = bi
            if assigned is not None:
                wheel_of_part[idx] = assigned
            else:
                other_parts.append(idx)

        builder = GlbBuilder(doc, binary, attribution)
        # Body parts (excluding turret)
        turret_parts = []
        body_parts = []
        for idx in other_parts:
            p = vparts[idx]
            nt = names_text(p)
            if ("turret" in nt or
                    (vid == "f_uc" and "cylinder.056_438" in nt)):
                turret_parts.append(p)
            else:
                body_parts.append(p)

        # Wheels: order front (+local Z) then rear, each left/right sorted by x.
        wheel_pivots_local = []
        wheel_groups = []
        for wi in range(len(wheel_centers)):
            wp = [vparts[idx] for idx, a in wheel_of_part.items() if a == wi]
            if not wp:
                continue
            pivot_local = src_pos_fn(np.asarray([wheel_centers[wi]], dtype=np.float64))[0]
            wheel_pivots_local.append(pivot_local)
            wheel_groups.append(wp)
        order = sorted(range(len(wheel_pivots_local)),
                       key=lambda i: (-round(float(wheel_pivots_local[i][2]), 2),
                                      round(float(wheel_pivots_local[i][0]), 2)))
        wheel_pivots_local = [wheel_pivots_local[i] for i in order]
        wheel_groups = [wheel_groups[i] for i in order]

        # Body node
        body_prims = []
        for p in body_parts:
            lp = to_local_part(p, src_pos_fn, src_nrm_fn, None)
            body_prims.append({"pos": lp["pos"], "normal": lp["normal"], "uv": lp["uv"],
                               "indices": lp["indices"], "material": p["material"]})
        builder.add_node("body", np.zeros(3), body_prims)

        # Wheel nodes
        for wname_idx, (pivot, wparts) in enumerate(zip(wheel_pivots_local, wheel_groups)):
            wprims = []
            # Convert the local pivot back to source coordinates: with forward
            # (fx,fz), local x = fz*dx - fx*dz, local z = fx*dx + fz*dz.
            fx, fz = forward
            dx = fz * pivot[0] + fx * pivot[2]
            dz = -fx * pivot[0] + fz * pivot[2]
            pivot_src = np.array([origin[0] + dx, origin[1] + pivot[1],
                                  origin[2] + dz])
            for p in wparts:
                lp = to_local_part(p, src_pos_fn, src_nrm_fn, pivot_src)
                wprims.append({"pos": lp["pos"], "normal": lp["normal"], "uv": lp["uv"],
                               "indices": lp["indices"], "material": p["material"]})
            builder.add_node("wheel_%d" % wname_idx, pivot, wprims)

        # Turret node.  Use the actual turret-ring mount as the rotation
        # pivot (not the bbox centre of the whole turret + gun, which would
        # make the turret orbit around a point offset from its ring).
        turret_pivot_local = None
        if turret_parts:
            ring_nodes = {"f_ic": 236, "f_uc": 820, "f_at": 795}
            ring = next((p for p in turret_parts
                         if p["node"] == ring_nodes.get(vid)), None)
            if ring is not None:
                rp = src_pos_fn(ring["pos"][np.unique(ring["indices"])])
                tp_local = np.array([(rp[:, 0].min() + rp[:, 0].max()) * 0.5,
                                     0.0,
                                     (rp[:, 2].min() + rp[:, 2].max()) * 0.5])
            else:
                tlo, thi = combine_bbox(turret_parts)
                tp = np.array([(tlo[0] + thi[0]) * 0.5, origin[1],
                               (tlo[2] + thi[2]) * 0.5])
                tp_local = src_pos_fn(tp[None, :])[0]
                tp_local[1] = 0.0
            # Two variants are posed with their turret trained off-centre in
            # the source showcase scene.  Bake that showcase yaw out so that
            # turretYaw=0 genuinely points the barrel along hull +Z.  The
            # barrel's long axis is measured from its mesh with PCA.
            local_parts = [to_local_part(p, src_pos_fn, src_nrm_fn, None)
                           for p in turret_parts]
            barrel_nodes = {"f_uc": 826, "f_at": 800}
            barrel_node = barrel_nodes.get(vid)
            rest_yaw = 0.0
            if barrel_node is not None:
                for p, lp in zip(turret_parts, local_parts):
                    if p["node"] != barrel_node:
                        continue
                    pts = lp["pos"][np.unique(lp["indices"])] - tp_local
                    q = pts[:, [0, 2]] - pts[:, [0, 2]].mean(axis=0)
                    vals, vecs = np.linalg.eigh(q.T @ q)
                    axis = vecs[:, int(np.argmax(vals))]
                    if axis[1] < 0:
                        axis = -axis
                    rest_yaw = math.atan2(float(axis[0]), float(axis[1]))
                    break
            cr, sr = math.cos(-rest_yaw), math.sin(-rest_yaw)
            if rest_yaw != 0.0:
                print(" [%s] baking turret rest yaw %.2f deg" %
                      (vid, math.degrees(rest_yaw)))
            tprims = []
            cmg_local_parts = []
            for part, lp in zip(turret_parts, local_parts):
                pos = lp["pos"] - tp_local
                nrm = lp["normal"]
                if rest_yaw != 0.0:
                    rx = pos[:, 0] * cr + pos[:, 2] * sr
                    rz = -pos[:, 0] * sr + pos[:, 2] * cr
                    pos = np.stack([rx, pos[:, 1], rz], axis=1)
                    nx = nrm[:, 0] * cr + nrm[:, 2] * sr
                    nz = -nrm[:, 0] * sr + nrm[:, 2] * cr
                    nrm = np.stack([nx, nrm[:, 1], nz], axis=1)
                prim = {"pos": pos, "normal": nrm, "uv": lp["uv"],
                        "indices": lp["indices"], "material": part["material"]}
                if vid == "f_at" and part["node"] in (810, 811, 812):
                    cmg_local_parts.append(prim)
                else:
                    tprims.append(prim)
            builder.add_node("turret", tp_local, tprims)
            turret_pivot_local = tp_local
            # F-AT has an extra commander MG42 on the turret roof; expose it
            # as its own pivot-able node so the commander can aim it.
            commander_mg_pivot = None
            commander_mg_muzzle = None
            if cmg_local_parts:
                # Pivot at the pintle mount just behind the receiver.
                mg_pivot = tp_local + np.array([-0.362, 2.65, 0.45])
                mg_prims = []
                all_mg_pts = []
                for prim in cmg_local_parts:
                    model_pos = prim["pos"] + tp_local
                    all_mg_pts.append(model_pos[np.unique(prim["indices"])])
                    mg_prims.append({"pos": model_pos - mg_pivot,
                                     "normal": prim["normal"], "uv": prim["uv"],
                                     "indices": prim["indices"],
                                     "material": prim["material"]})
                pts = np.concatenate(all_mg_pts, axis=0)
                tip = pts[pts[:, 2] >= pts[:, 2].max() - 0.02]
                commander_mg_pivot = mg_pivot
                commander_mg_muzzle = np.array([float(tip[:, 0].mean()),
                                                float(tip[:, 1].mean()),
                                                float(pts[:, 2].max())])
                builder.add_node("commander_mg", commander_mg_pivot, mg_prims)


        out_path = os.path.join(OUT, vid + ".glb")
        builder.write(out_path)
        # local vehicle bounds
        all_local = np.concatenate([src_pos_fn(p["pos"]) for p in vparts])
        local_lo = all_local.min(axis=0)
        local_hi = all_local.max(axis=0)
        meta[vid] = {
            "min": local_lo.tolist(), "max": local_hi.tolist(),
            "wheel_pivots": [p.tolist() for p in wheel_pivots_local],
            "turret_pivot": turret_pivot_local.tolist() if turret_pivot_local is not None else None,
            "parts": len(vparts),
        }
        if 'commander_mg_pivot' in locals() and commander_mg_pivot is not None:
            meta[vid]["commander_mg_pivot"] = commander_mg_pivot.tolist()
            meta[vid]["commander_mg_muzzle"] = commander_mg_muzzle.tolist()
        print(" [%s] wheels=%d turret=%s size=%s" % (
            vid, len(wheel_pivots_local), turret_pivot_local is not None,
            np.round(local_hi - local_lo, 2)))
    return meta


# ---------------------------------------------------------------------------
# Sisu GTP 4x4
# ---------------------------------------------------------------------------

def export_sisu():
    src_path = os.path.join(TMP, "sisu_gtp_4x4_armored_vehicle.glb")
    doc, binary = ep.load_glb(src_path)
    parts = read_source_parts(doc, binary)
    attribution = ("SISU GTP 4x4 Armored Vehicle by tamminen, CC BY 4.0, "
                   "https://sketchfab.com/3d-models/sisu-gtp-4x4-armored-vehicle-ed875358ba4d458d9761ada7821497b7")
    # Drop the huge transparent presentation floor plane.
    parts = [p for p in parts if "floor" not in p["node_name"].lower()
             and "floor" not in names_text(p)]
    lo, hi = combine_bbox(parts)
    wheel_keys = ["wheel_rl", "wheel_rr", "wheel_fr", "wheel_fl"]
    groups = {k: [] for k in wheel_keys}
    body_parts = []
    for p in parts:
        nt = names_text(p)
        assigned = None
        nt_compact = nt.replace(" ", "").replace("_", "")
        for k in wheel_keys:
            if k.replace("_", "") in nt_compact:
                assigned = k
                break
        if assigned:
            groups[assigned].append(p)
        else:
            body_parts.append(p)

    wheel_centers = []
    for k in wheel_keys:
        if groups[k]:
            wlo, whi = combine_bbox(groups[k])
            wheel_centers.append(np.array([(wlo[0] + whi[0]) * 0.5,
                                           (wlo[1] + whi[1]) * 0.5,
                                           (wlo[2] + whi[2]) * 0.5]))
    if wheel_centers:
        wc_mean = np.mean(np.asarray(wheel_centers), axis=0)
        origin = np.array([wc_mean[0], lo[1], wc_mean[2]])
        forward = wheel_forward_axis(wheel_centers)
    else:
        origin = np.array([(lo[0] + hi[0]) * 0.5, lo[1], (lo[2] + hi[2]) * 0.5])
        forward = (-1.0, 0.0)
    src_pos_fn, src_nrm_fn = make_local_fn(origin, forward)

    builder = GlbBuilder(doc, binary, attribution)
    body_prims = []
    for p in body_parts:
        lp = to_local_part(p, src_pos_fn, src_nrm_fn, None)
        body_prims.append({"pos": lp["pos"], "normal": lp["normal"], "uv": lp["uv"],
                           "indices": lp["indices"], "material": p["material"]})
    builder.add_node("body", np.zeros(3), body_prims)

    wheel_pivots = []
    for k in wheel_keys:
        wparts = groups[k]
        if not wparts:
            print(" missing", k)
            continue
        wlo, whi = combine_bbox(wparts)
        centre_src = np.array([(wlo[0] + whi[0]) * 0.5,
                               (wlo[1] + whi[1]) * 0.5,
                               (wlo[2] + whi[2]) * 0.5])
        pivot_local = src_pos_fn(centre_src[None, :])[0]
        wprims = []
        for p in wparts:
            lp = to_local_part(p, src_pos_fn, src_nrm_fn, centre_src)
            wprims.append({"pos": lp["pos"], "normal": lp["normal"], "uv": lp["uv"],
                           "indices": lp["indices"], "material": p["material"]})
        builder.add_node("wheel_%d" % len(wheel_pivots), pivot_local, wprims)
        wheel_pivots.append(pivot_local)

    out_path = os.path.join(OUT, "sisu_gtp.glb")
    builder.write(out_path)
    all_local = np.concatenate([src_pos_fn(p["pos"]) for p in parts])
    local_lo = all_local.min(axis=0)
    local_hi = all_local.max(axis=0)
    meta = {
        "min": local_lo.tolist(), "max": local_hi.tolist(),
        "wheel_pivots": [p.tolist() for p in wheel_pivots],
        "parts": len(parts),
    }
    print(" [sisu_gtp] wheels=%d size=%s" % (len(wheel_pivots), np.round(local_hi - local_lo, 2)))
    return meta


# ---------------------------------------------------------------------------
# Centauro 2 (P)
# ---------------------------------------------------------------------------

def _centauro_turret_flags(raw_parts, origin):
    """Classify each triangle as turret / commander-MG / hull.

    Every triangle belongs to a connected welded mesh component.  Components
    whose lowest vertex is above y=2.0 are the HITFACT turret/bustle/gun;
    everything lower is the 8x8 hull and running gear.  A compact cluster of
    components on the turret roof around the commander cupola is the pintle
    machine gun, which the commander aims separately.
    """
    offsets = []
    total_verts = 0
    for p in raw_parts:
        offsets.append(total_verts)
        total_verts += len(p["pos"])
    all_pos = np.concatenate([p["pos"] for p in raw_parts], axis=0)
    tri_arrays = []
    tri_offsets = []
    tri_total = 0
    for pi, p in enumerate(raw_parts):
        tri_offsets.append(tri_total)
        tris = p["indices"].reshape(-1, 3) + offsets[pi]
        tri_arrays.append(tris)
        tri_total += len(tris)
    all_tris = np.concatenate(tri_arrays, axis=0)

    keys = np.round(all_pos / 0.005).astype(np.int64)
    _, vertex_id = np.unique(keys, axis=0, return_inverse=True)
    vertex_id = vertex_id.reshape(-1)
    node_tris = vertex_id[all_tris]
    n = int(vertex_id.max()) + 1
    parent = list(range(n))

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a

    def union(a, b):
        ra, rb = find(a), find(b)
        if ra != rb:
            parent[rb] = ra

    for a, b, c in node_tris:
        union(a, b)
        union(b, c)

    roots = np.array([find(int(a)) for a in node_tris[:, 0]])
    n_roots = int(vertex_id.max()) + 1
    tri_y = all_pos[all_tris, 1]
    comp_min_y = np.full(n_roots, 1e9, dtype=np.float64)
    np.minimum.at(comp_min_y, roots, tri_y.min(axis=1))
    is_turret_root = comp_min_y >= 2.0
    is_turret = is_turret_root[roots]

    # Local-space bounding box of each welded component (for the roof MG).
    comp_lo = np.full((n_roots, 3), 1e9, dtype=np.float64)
    comp_hi = np.full((n_roots, 3), -1e9, dtype=np.float64)
    tri_pts = all_pos[all_tris] - origin
    tri_lo = tri_pts.min(axis=1)
    tri_hi = tri_pts.max(axis=1)
    np.minimum.at(comp_lo, roots, tri_lo)
    np.maximum.at(comp_hi, roots, tri_hi)
    comp_cen = (comp_lo + comp_hi) * 0.5
    is_cmg_root = (is_turret_root &
                   (comp_lo[:, 1] >= 3.30) &
                   (comp_cen[:, 0] >= -0.54) & (comp_cen[:, 0] <= -0.36) &
                   (comp_cen[:, 1] >= 3.40) &
                   (comp_cen[:, 2] >= -1.62) & (comp_cen[:, 2] <= 0.15))
    is_cmg = is_cmg_root[roots]
    result = []
    cmg_result = []
    for pi, p in enumerate(raw_parts):
        a = tri_offsets[pi]
        b = a + len(p["indices"]) // 3
        result.append(is_turret[a:b])
        cmg_result.append(is_cmg[a:b])
    return result, cmg_result


def export_centauro():
    src_path = os.path.join(TMP, "centauro_2_p_tank_destroyer.glb")
    doc, binary = ep.load_glb(src_path)
    raw_parts = read_source_parts(doc, binary)
    attribution = ("Centauro 2 (P) tank destroyer by Jeyhun1985, CC BY 4.0, "
                   "https://sketchfab.com/3d-models/centauro-2-p-tank-destroyer-857b84ed2efa4287a17f7fac0c83722f")

    lo, hi = combine_bbox(raw_parts)
    origin = np.array([(lo[0] + hi[0]) * 0.5, lo[1], (lo[2] + hi[2]) * 0.5])
    src_pos_fn, src_nrm_fn = make_local_fn(origin, "+Z")

    flags, cmg_flags = _centauro_turret_flags(raw_parts, origin)
    hull_parts = []
    turret_parts = []
    cmg_parts = []
    for part, mask, cmask in zip(raw_parts, flags, cmg_flags):
        hp = subset_part(part, mask, False)
        tp = subset_part(part, mask & ~cmask, True)
        cp = subset_part(part, cmask, True)
        if hp is not None:
            hull_parts.append(hp)
        if tp is not None:
            turret_parts.append(tp)
        if cp is not None:
            cmg_parts.append(cp)

    # The source has individual wheel nodes for 7 of the 8 wheels; the last
    # right-side wheel is merged into Object_28. Split it out spatially.
    wheel_parts = []
    final_hull = []
    for p in hull_parts:
        if p["node"] in range(21, 28):
            wheel_parts.append(p)
        elif p["node"] == 28:
            tris = p["indices"].reshape(-1, 3)
            v = p["pos"]
            pmin = v[tris].min(axis=1)
            pmax = v[tris].max(axis=1)
            in_wheel = ((pmin[:, 0] >= 1.12) & (pmax[:, 0] <= 1.56) &
                        (pmin[:, 2] >= 1.36) & (pmax[:, 2] <= 2.70) &
                        (pmin[:, 1] >= -0.10) & (pmax[:, 1] <= 1.28))
            wpart = subset_part(p, in_wheel, True)
            rest = subset_part(p, in_wheel, False)
            if wpart is not None:
                wpart["node"] = 100
                wpart["node_name"] = "wheel_missing_right"
                wheel_parts.append(wpart)
            if rest is not None:
                final_hull.append(rest)
        else:
            final_hull.append(p)

    builder = GlbBuilder(doc, binary, attribution)
    body_prims = []
    for p in final_hull:
        lp = to_local_part(p, src_pos_fn, src_nrm_fn, None)
        body_prims.append({"pos": lp["pos"], "normal": lp["normal"], "uv": lp["uv"],
                           "indices": lp["indices"], "material": p["material"]})
    builder.add_node("body", np.zeros(3), body_prims)

    # Rotating turret (HITFACT Mk II + 120 mm gun).
    turret_pivot_local = np.array([0.0, 0.0, -0.90])
    turret_prims = []
    for p in turret_parts:
        lp = to_local_part(p, src_pos_fn, src_nrm_fn, None)
        pos = lp["pos"]
        pos = pos - turret_pivot_local
        turret_prims.append({"pos": pos, "normal": lp["normal"], "uv": lp["uv"],
                             "indices": p["indices"], "material": p["material"]})
    builder.add_node("turret", turret_pivot_local, turret_prims)

    # Roof-mounted commander machine gun (separate aim from the 120 mm gun).
    commander_mg_pivot = None
    commander_mg_muzzle = None
    if cmg_parts:
        cmg_local_parts = [to_local_part(p, src_pos_fn, src_nrm_fn, None)
                           for p in cmg_parts]
        all_pts = [lp["pos"] for lp in cmg_local_parts]
        all_points = np.concatenate(
            [lp["pos"][np.unique(p["indices"])]
             for p, lp in zip(cmg_parts, cmg_local_parts)], axis=0)
        commander_mg_pivot = np.array([-0.45, 3.54, -1.10])
        tip = all_points[all_points[:, 2] >= all_points[:, 2].max() - 0.02]
        commander_mg_muzzle = np.array([float(tip[:, 0].mean()),
                                        float(tip[:, 1].mean()),
                                        float(all_points[:, 2].max())])
        cmg_prims = []
        for p, lp in zip(cmg_parts, cmg_local_parts):
            cmg_prims.append({"pos": lp["pos"] - commander_mg_pivot,
                              "normal": lp["normal"], "uv": lp["uv"],
                              "indices": p["indices"],
                              "material": p["material"]})
        builder.add_node("commander_mg", commander_mg_pivot, cmg_prims)

    by_node = {}
    for p in wheel_parts:
        by_node.setdefault(p["node"], []).append(p)
    wheels = []
    for nid, wparts in by_node.items():
        wlo, whi = combine_bbox(wparts)
        centre_src = np.array([(wlo[0] + whi[0]) * 0.5,
                               (wlo[1] + whi[1]) * 0.5,
                               (wlo[2] + whi[2]) * 0.5])
        pivot_local = src_pos_fn(centre_src[None, :])[0]
        wheels.append((pivot_local, wparts, centre_src))
    wheels.sort(key=lambda item: (-round(float(item[0][2]), 2), round(float(item[0][0]), 2)))
    wheel_pivots = []
    for i, (pivot, wparts, centre_src) in enumerate(wheels):
        wprims = []
        for p in wparts:
            lp = to_local_part(p, src_pos_fn, src_nrm_fn, centre_src)
            wprims.append({"pos": lp["pos"], "normal": lp["normal"], "uv": lp["uv"],
                           "indices": lp["indices"], "material": p["material"]})
        builder.add_node("wheel_%d" % i, pivot, wprims)
        wheel_pivots.append(pivot)

    out_path = os.path.join(OUT, "centauro_2.glb")
    builder.write(out_path)
    local_lo = np.array([lo[0] - origin[0], 0.0, lo[2] - origin[2]])
    local_hi = np.array([hi[0] - origin[0], hi[1] - origin[1], hi[2] - origin[2]])
    meta = {
        "min": local_lo.tolist(), "max": local_hi.tolist(),
        "wheel_pivots": [p.tolist() for p in wheel_pivots],
        "turret_pivot": turret_pivot_local.tolist(),
        "parts": len(raw_parts),
    }
    if commander_mg_pivot is not None:
        meta["commander_mg_pivot"] = commander_mg_pivot.tolist()
        meta["commander_mg_muzzle"] = commander_mg_muzzle.tolist()
    print(" [centauro_2] wheels=%d turret=True cmg=%s size=%s" % (
        len(wheel_pivots),
        np.round(commander_mg_pivot, 2).tolist() if commander_mg_pivot is not None else None,
        np.round(local_hi - local_lo, 2)))
    return meta

# ---------------------------------------------------------------------------
# Vespa 150 TAP (scooter with mounted M20 recoilless rifle)
# ---------------------------------------------------------------------------

def export_vespa():
    src_path = os.path.join(TMP, "vespa_150_tap.glb")
    doc, binary = ep.load_glb(src_path)
    parts = read_source_parts(doc, binary)
    attribution = ("Vespa 150 TAP by JackofSpades261, CC BY 4.0, "
                   "https://sketchfab.com/3d-models/vespa-150-tap-fbff6299bcbc4406b1f24a0e6215824a")

    # Wheel centres from the actual tire meshes (lots of fork/fender pieces
    # also carry the FTire prefix, so use the tire/bolt materials by name).
    front_pts = []
    rear_pts = []
    for p in parts:
        nt = names_text(p)
        used = p["pos"][np.unique(p["indices"])]
        if "ftire_tire_lp" in nt or "ftire_tirebolts" in nt:
            front_pts.append(used)
        if "backtire_lp" in nt or "btire_tirebolts" in nt:
            rear_pts.append(used)
    fpts = np.concatenate(front_pts, axis=0)
    rpts = np.concatenate(rear_pts, axis=0)
    fcen = (fpts.min(axis=0) + fpts.max(axis=0)) * 0.5
    rcen = (rpts.min(axis=0) + rpts.max(axis=0)) * 0.5
    all_pts = np.concatenate([p["pos"][np.unique(p["indices"])] for p in parts], axis=0)
    origin = np.array([0.0, float(all_pts[:, 1].min()),
                       float((fcen[2] + rcen[2]) * 0.5)])
    src_pos_fn, src_nrm_fn = make_local_fn(origin, "+Z")

    front_pivot = src_pos_fn(fcen[None, :])[0]
    rear_pivot = src_pos_fn(rcen[None, :])[0]

    builder = GlbBuilder(doc, binary, attribution)
    groups = {"body": [], "front": [], "rear": [], "gun": []}
    for p in parts:
        nt = names_text(p)
        if "m20" in nt:
            groups["gun"].append(p)
        elif "ftire_tire_lp" in nt or "ftire_tirebolts" in nt:
            groups["front"].append(p)
        elif "backtire_lp" in nt or "btire_tirebolts" in nt:
            groups["rear"].append(p)
        else:
            groups["body"].append(p)

    def prims_for(plist, pivot_local):
        prims = []
        for p in plist:
            lp = to_local_part(p, src_pos_fn, src_nrm_fn, None)
            pos = lp["pos"] - pivot_local
            prims.append({"pos": pos, "normal": lp["normal"], "uv": lp["uv"],
                          "indices": lp["indices"], "material": p["material"]})
        return prims

    builder.add_node("body", np.zeros(3), prims_for(groups["body"], np.zeros(3)))
    builder.add_node("wheel_0", front_pivot,
                     prims_for(groups["front"], front_pivot))
    builder.add_node("wheel_1", rear_pivot,
                     prims_for(groups["rear"], rear_pivot))

    # The M20 recoilless rifle is its own node so firing can visibly kick the
    # gun backwards with the vehicle's recoil state.
    gun_prims = prims_for(groups["gun"], np.zeros(3))
    builder.add_node("gun", np.zeros(3), gun_prims)
    gun_pts = np.concatenate(
        [src_pos_fn(p["pos"][np.unique(p["indices"])]) for p in groups["gun"]],
        axis=0)
    zmax = float(gun_pts[:, 2].max())
    tip = gun_pts[gun_pts[:, 2] >= zmax - 0.02]
    gun_muzzle = np.array([float(tip[:, 0].mean()), float(tip[:, 1].mean()), zmax])

    out_path = os.path.join(OUT, "vespa_150_tap.glb")
    builder.write(out_path)
    all_local = np.concatenate(
        [src_pos_fn(p["pos"][np.unique(p["indices"])]) for p in parts], axis=0)
    local_lo = all_local.min(axis=0)
    local_hi = all_local.max(axis=0)
    # Also export the detached rifle as a standalone model.  The M20 sits
    # slightly canted on the scooter, so align its barrel bore with local +Z
    # and put the bore line on x=y=0 before writing the ground model; that
    # makes the rendered rifle point exactly where the crosshair aims.
    z_front = float(gun_pts[:, 2].max())
    front_ring = gun_pts[gun_pts[:, 2] >= z_front - 0.02]
    rear_ring = gun_pts[(gun_pts[:, 2] >= -0.75) & (gun_pts[:, 2] <= -0.55)]
    front_center = (front_ring.min(axis=0) + front_ring.max(axis=0)) * 0.5
    rear_center = (rear_ring.min(axis=0) + rear_ring.max(axis=0)) * 0.5
    bore = front_center - rear_center
    bore = bore / np.linalg.norm(bore)
    left = np.cross(np.array([0.0, 1.0, 0.0]), bore)
    left = left / np.linalg.norm(left)
    up_b = np.cross(bore, left)
    up_b = up_b / np.linalg.norm(up_b)
    x_bore = float(np.dot(front_center, left))
    y_bore = float(np.dot(front_center, up_b))

    # Leave the scooter handlebars/handles on the Vespa; the standalone
    # ground gun should present the barrel and breech cleanly to the gunner.
    rifle_source_parts = [p for p in groups["gun"]
                          if p["node"] not in (82, 84)]
    aligned_parts = []
    for p in rifle_source_parts:
        lp = to_local_part(p, src_pos_fn, src_nrm_fn, None)
        P = lp["pos"]
        N = lp["normal"]
        P2 = np.stack([P @ left - x_bore, P @ up_b - y_bore, P @ bore], axis=1)
        N2 = np.stack([N @ left, N @ up_b, N @ bore], axis=1)
        aligned_parts.append((p, P2, N2))
    all_z = np.concatenate([a[1][:, 2] for a in aligned_parts], axis=0)
    z_mid = float((all_z.min() + all_z.max()) * 0.5)
    rifle_prims = []
    for p, P2, N2 in aligned_parts:
        P2 = P2 - np.array([0.0, 0.0, z_mid])
        rifle_prims.append({"pos": P2, "normal": N2, "uv": p["uv"],
                            "indices": p["indices"], "material": p["material"]})
    rifle_pts = np.concatenate([pr["pos"][np.unique(pr["indices"])]
                                for pr in rifle_prims], axis=0)
    rifle_muzzle = np.array([0.0, 0.0, float(rifle_pts[:, 2].max())])
    rifle_center = np.zeros(3)
    rifle_builder = GlbBuilder(doc, binary, attribution)
    rifle_builder.add_node("rifle", np.zeros(3), rifle_prims)
    rifle_path = os.path.join(OUT, "vespa_m20_rifle.glb")
    rifle_builder.write(rifle_path)
    meta = {
        "min": local_lo.tolist(), "max": local_hi.tolist(),
        "wheel_pivots": [front_pivot.tolist(), rear_pivot.tolist()],
        "turret_pivot": None,
        "gun_muzzle": gun_muzzle.tolist(),
        "rifle_model": "assets/models/vehicles/vespa_m20_rifle.glb",
        "rifle_center": rifle_center.tolist(),
        "rifle_muzzle": rifle_muzzle.tolist(),
        "rifle_min": rifle_pts.min(axis=0).tolist(),
        "rifle_max": rifle_pts.max(axis=0).tolist(),
        "parts": len(parts),
    }
    print(" [vespa_150_tap] wheels=2 gun=True size=%s rifle_muzzle=%s" %
          (np.round(local_hi - local_lo, 2), np.round(rifle_muzzle, 3)))
    return meta


def _box_prim(center, size, material, rot=None):
    c = np.asarray(center, dtype=np.float64)
    half = np.asarray(size, dtype=np.float64) * 0.5
    # Build the box in local coordinates first, then rotate about its centre.
    faces = [
        ((1, 0, 0), (0, 1, 0), (0, 0, 1)),
        ((-1, 0, 0), (0, 1, 0), (0, 0, -1)),
        ((0, 1, 0), (0, 0, 1), (1, 0, 0)),
        ((0, -1, 0), (0, 0, -1), (1, 0, 0)),
        ((0, 0, 1), (1, 0, 0), (0, 1, 0)),
        ((0, 0, -1), (-1, 0, 0), (0, 1, 0)),
    ]
    rot = np.eye(3) if rot is None else np.asarray(rot, dtype=np.float64)
    pos, nrm, uv, idx = [], [], [], []
    for n, u, v in faces:
        n = np.asarray(n, dtype=np.float64)
        u = np.asarray(u, dtype=np.float64)
        v = np.asarray(v, dtype=np.float64)
        uext = abs(float(np.dot(u, half)))
        vext = abs(float(np.dot(v, half)))
        next = abs(float(np.dot(n, half)))
        face_center = n * next
        corners = [face_center - u * uext - v * vext,
                   face_center + u * uext - v * vext,
                   face_center + u * uext + v * vext,
                   face_center - u * uext + v * vext]
        wn = rot @ n
        base = len(pos)
        for q in corners:
            pos.append(c + rot @ q)
            nrm.append(wn)
            uv.append((0.0, 0.0))
        idx.extend([base, base + 1, base + 2, base, base + 2, base + 3])
    return {"pos": np.asarray(pos, dtype=np.float64),
            "normal": np.asarray(nrm, dtype=np.float64),
            "uv": np.asarray(uv, dtype=np.float64),
            "indices": np.asarray(idx, dtype=np.int64),
            "material": material}


def _cylinder_prim(center, radius, length, axis, material, segments=14):
    """Flat-shaded cylinder along X, Y or Z, centered at `center`."""
    c = np.asarray(center, dtype=np.float64)
    if axis == 'y':
        rot = np.eye(3)
    elif axis == 'x':
        rot = np.array([[0.0, 1.0, 0.0], [-1.0, 0.0, 0.0], [0.0, 0.0, 1.0]])
    else:  # z
        rot = np.array([[1.0, 0.0, 0.0], [0.0, 0.0, 1.0], [0.0, -1.0, 0.0]])
    half = length * 0.5
    pos, nrm, uv, idx = [], [], [], []

    def push_tri(a, b, d, n):
        base = len(pos)
        for q in (a, b, d):
            pos.append(c + rot @ q)
            nrm.append(rot @ n)
            uv.append((0.0, 0.0))
        idx.extend([base, base + 1, base + 2])

    ring = []
    for k in range(segments):
        ang = 2.0 * math.pi * k / segments
        ring.append((math.cos(ang) * radius, math.sin(ang) * radius))
    for k in range(segments):
        a0 = 2.0 * math.pi * k / segments
        a1 = 2.0 * math.pi * (k + 1) / segments
        x0, z0 = ring[k]
        x1, z1 = ring[(k + 1) % segments]
        n0 = np.array([math.cos(a0), 0.0, math.sin(a0)])
        n1 = np.array([math.cos(a1), 0.0, math.sin(a1)])
        p00 = (x0, -half, z0)
        p01 = (x0, half, z0)
        p10 = (x1, -half, z1)
        p11 = (x1, half, z1)
        base = len(pos)
        pos.extend([c + rot @ np.array(q) for q in (p00, p01, p11, p10)])
        nrm.extend([rot @ n0, rot @ n0, rot @ n1, rot @ n1])
        uv.extend([(0.0, 0.0)] * 4)
        idx.extend([base, base + 1, base + 2, base, base + 2, base + 3])
        # end caps
        push_tri((0.0, half, 0.0), p01, p11, np.array([0.0, 1.0, 0.0]))
        push_tri((0.0, -half, 0.0), p10, p00, np.array([0.0, -1.0, 0.0]))
    return {"pos": np.asarray(pos, dtype=np.float64),
            "normal": np.asarray(nrm, dtype=np.float64),
            "uv": np.asarray(uv, dtype=np.float64),
            "indices": np.asarray(idx, dtype=np.int64),
            "material": material}


def export_centauro_interior():
    builder = GlbBuilder({"materials": []}, b"",
                         "Interior created for WEXYRON (MIT game asset)")
    olive = builder.add_solid_material("tank_olive_paint", (0.27, 0.31, 0.22, 1.0))
    olive2 = builder.add_solid_material("tank_olive_dark", (0.19, 0.22, 0.16, 1.0))
    steel = builder.add_solid_material("interior_steel", (0.29, 0.31, 0.31, 1.0))
    dark = builder.add_solid_material("interior_dark", (0.10, 0.11, 0.10, 1.0))
    seat = builder.add_solid_material("interior_seat_canvas", (0.24, 0.22, 0.15, 1.0))
    metal = builder.add_solid_material("interior_bare_metal", (0.42, 0.44, 0.43, 1.0))
    brass = builder.add_solid_material("shell_brass", (0.55, 0.42, 0.16, 1.0))
    shell = builder.add_solid_material("shell_casing", (0.28, 0.24, 0.12, 1.0))
    green = builder.add_solid_material("display_green", (0.14, 0.48, 0.24, 1.0))
    amber = builder.add_solid_material("display_amber", (0.62, 0.32, 0.08, 1.0))
    optic = builder.add_solid_material("optic_periscope", (0.03, 0.10, 0.15, 1.0))
    red = builder.add_solid_material("safety_red", (0.48, 0.08, 0.05, 1.0))

    prims = []
    def box(center, size, mat, rot=None):
        prims.append(_box_prim(center, size, mat, rot))
    def cyl(center, radius, length, axis, mat, segments=14):
        prims.append(_cylinder_prim(center, radius, length, axis, mat, segments))

    # ── Hull shell: floor, side armour, rear bulkhead, roof ───────────────
    box((0.0, 0.98, 0.15), (2.20, 0.10, 3.80), steel)
    for sx in (-1.0, 1.0):
        # lower side sponsons and upper armour plates
        box((sx * 1.07, 1.18, 0.15), (0.10, 0.42, 3.60), olive)
        box((sx * 1.10, 1.55, 0.10), (0.08, 0.36, 3.45), olive2)
        box((sx * 1.07, 1.90, 0.05), (0.10, 0.28, 3.20), olive)
        # vertical ribs / bolts along the side armour
        for rz in (-1.25, -0.55, 0.15, 0.85, 1.45):
            box((sx * 0.99, 1.56, rz), (0.05, 0.66, 0.08), steel)
            cyl((sx * 0.96, 1.80, rz), 0.025, 0.04, 'x', metal, 8)
    # rear bulkhead and escape hatch
    box((0.0, 1.50, -1.67), (2.18, 1.16, 0.10), olive2)
    cyl((0.0, 1.50, -1.58), 0.42, 0.06, 'z', olive, 18)
    cyl((0.0, 1.50, -1.53), 0.34, 0.04, 'z', dark, 18)
    box((0.0, 1.50, -1.49), (0.34, 0.05, 0.05), metal)
    # roof plate with hatch rings and front visor
    box((0.0, 2.10, 0.05), (2.16, 0.07, 3.25), olive)
    box((0.0, 2.035, 1.64), (1.88, 0.07, 0.18), steel)
    for sx, hz in ((-0.42, 0.35), (0.42, -0.25)):
        cyl((sx, 2.04, hz), 0.34, 0.06, 'y', olive2, 18)
        cyl((sx, 2.00, hz), 0.28, 0.05, 'y', dark, 18)
        box((sx + 0.14, 1.99, hz), (0.20, 0.05, 0.06), metal)
    # front lower bulkhead / glacis inside
    box((0.0, 1.12, 1.72), (2.10, 0.24, 0.12), olive2)

    # ── Turret basket ring and gun breech / recoil guard ──────────────────
    cyl((0.0, 1.08, 0.15), 0.86, 0.08, 'y', olive2, 24)
    cyl((0.0, 1.30, 0.85), 0.20, 1.15, 'z', steel, 18)
    cyl((0.0, 1.30, 1.47), 0.14, 0.40, 'z', metal, 16)
    box((0.0, 1.30, 0.42), (0.58, 0.42, 0.55), olive2)
    box((0.0, 1.54, 0.60), (0.32, 0.12, 0.72), metal)
    for sx in (-0.18, 0.18):
        box((sx, 1.44, 0.25), (0.06, 0.06, 0.75), steel)
    # Gunner sight housing, eyepiece and optic glass
    box((0.42, 1.48, 1.40), (0.26, 0.24, 0.32), dark)
    box((0.42, 1.48, 1.57), (0.13, 0.09, 0.025), optic)
    box((0.42, 1.43, 1.57), (0.20, 0.20, 0.015), dark)
    for sx in (-0.15, 0.15):
        cyl((0.42 + sx, 1.48, 1.25), 0.02, 0.14, 'z', metal, 8)
    # Commander/gunner cupola vision blocks (blue-green glass) around roof
    for sx in (-0.82, 0.82):
        for sz in (-0.75, 0.15, 1.05):
            box((sx, 1.90, sz), (0.10, 0.13, 0.28), dark)
            box((sx * 0.97, 1.91, sz), (0.025, 0.08, 0.19), optic)
    # Front vision blocks tucked under the roof above the crew stations
    for sx in (-0.42, 0.42):
        box((sx, 1.985, 1.67), (0.24, 0.06, 0.08), dark)
        box((sx, 1.985, 1.725), (0.18, 0.035, 0.02), optic)

    # ── Driver station (left side, local -X) ──────────────────────────────
    box((-0.44, 1.28, 1.66), (0.98, 0.28, 0.20), dark)
    box((-0.44, 1.44, 1.58), (1.06, 0.06, 0.26), olive2)
    for i, (gx, gm) in enumerate(((-0.76, green), (-0.58, green), (-0.40, amber))):
        box((gx, 1.31, 1.53), (0.12, 0.08, 0.03), dark)
        box((gx, 1.31, 1.51), (0.095, 0.055, 0.02), gm)
    for gx in (-0.78, -0.62, -0.46, -0.30):
        cyl((gx, 1.20, 1.52), 0.045, 0.04, 'z', steel, 10)
        box((gx, 1.20, 1.49), (0.015, 0.035, 0.015), metal)
    box((-0.44, 1.20, 1.42), (0.88, 0.06, 0.25), steel)
    # steering column + wheel (tank-style small wheel)
    cyl((-0.42, 1.34, 1.32), 0.065, 0.46, 'z', dark, 12)
    wheel_center = np.array([-0.42, 1.40, 1.07])
    for k in range(10):
        ang = k * math.pi / 5.0
        c = wheel_center + np.array([math.cos(ang) * 0.17, math.sin(ang) * 0.17, 0.0])
        rz = np.array([[math.cos(ang + math.pi / 2), -math.sin(ang + math.pi / 2), 0.0],
                       [math.sin(ang + math.pi / 2),  math.cos(ang + math.pi / 2), 0.0],
                       [0.0, 0.0, 1.0]])
        box(c, (0.12, 0.032, 0.032), dark, rz)
    cyl(wheel_center, 0.055, 0.055, 'z', metal, 12)
    for a in (0.0, 2.094, 4.188):
        box(wheel_center + np.array([math.cos(a) * 0.085, math.sin(a) * 0.085, 0.0]),
            (0.16, 0.022, 0.020), dark,
            np.array([[math.cos(a), -math.sin(a), 0.0],
                      [math.sin(a), math.cos(a), 0.0],
                      [0.0, 0.0, 1.0]]))
    # pedals
    box((-0.26, 1.02, 1.50), (0.10, 0.20, 0.04), metal, np.array([[1,0,0],[0,0.96,-0.28],[0,0.28,0.96]]))
    box((-0.52, 1.02, 1.50), (0.10, 0.20, 0.04), metal, np.array([[1,0,0],[0,0.96,-0.28],[0,0.28,0.96]]))

    # ── Seats: driver and gunner/commander bucket seats ───────────────────
    for sx in (-0.42, 0.42):
        box((sx, 1.16, 0.26), (0.56, 0.14, 0.52), seat)
        box((sx, 1.50, 0.01), (0.56, 0.72, 0.14), seat)
        box((sx, 1.88, 0.03), (0.32, 0.22, 0.12), seat)
        for bx in (-0.20, 0.20):
            box((sx + bx, 1.20, 0.26), (0.06, 0.38, 0.42), steel)
        box((sx, 1.36, -0.08), (0.42, 0.28, 0.05), olive2)

    # ── Ammunition racks (fixed rounds and turret-basket shells) ──────────
    for rz in (-1.34, -1.16, -0.98):
        for sx in (-0.78, 0.78):
            cyl((sx, 1.34, rz), 0.062, 0.66, 'y', shell, 10)
            cyl((sx, 1.68, rz), 0.060, 0.13, 'y', brass, 10)
    box((-0.78, 1.14, -1.15), (0.26, 0.08, 0.64), dark)
    box((0.78, 1.14, -1.15), (0.26, 0.08, 0.64), dark)
    for rz in (-0.85, -0.68):
        cyl((0.92, 1.38, rz), 0.055, 0.62, 'y', shell, 10)
        cyl((0.92, 1.70, rz), 0.053, 0.12, 'y', brass, 10)
    # ready rack on turret basket wall
    for k in range(5):
        ang = -0.5 + k * 0.25
        cyl((math.sin(ang) * 0.82, 1.26, 0.25 + math.cos(ang) * 0.82),
            0.05, 0.55, 'y', brass if k % 2 else shell, 10)

    # ── Interior equipment: radio, extinguishers, first aid, stowage ─────
    box((-0.78, 1.78, -1.55), (0.44, 0.34, 0.18), dark)
    for k in range(3):
        cyl((-0.94 + k * 0.11, 1.82, -1.44), 0.035, 0.05, 'z', metal, 8)
        box((-0.94 + k * 0.11, 1.74, -1.45), (0.045, 0.035, 0.025), amber if k == 1 else green)
    box((0.76, 1.74, -1.55), (0.42, 0.30, 0.18), olive2)
    box((0.76, 1.74, -1.45), (0.30, 0.18, 0.02), dark)
    # red fire extinguisher on left wall
    cyl((-0.98, 1.32, 0.58), 0.075, 0.42, 'y', red, 12)
    cyl((-0.98, 1.57, 0.58), 0.045, 0.12, 'y', metal, 10)
    box((-0.96, 1.62, 0.58), (0.05, 0.04, 0.16), dark)
    # first-aid tin + stowage boxes on right wall
    box((0.98, 1.48, 0.72), (0.10, 0.26, 0.32), olive)
    box((0.93, 1.48, 0.72), (0.025, 0.12, 0.06), red)
    box((0.96, 1.44, -0.42), (0.16, 0.26, 0.46), olive2)
    # loose cable runs along the roof and side
    for sx in (-0.90, 0.90):
        box((sx, 1.93, 0.20), (0.025, 0.025, 2.40), dark)
    box((0.68, 1.92, 1.40), (0.45, 0.025, 0.025), dark)

    builder.add_node("interior", np.zeros(3), prims)
    out_path = os.path.join(OUT, "centauro_interior.glb")
    builder.write(out_path)
    print(" [centauro_interior]")

def main():
    os.makedirs(OUT, exist_ok=True)
    meta = {}
    meta["f_series"] = export_f_series()
    meta["sisu_gtp"] = export_sisu()
    meta["centauro_2"] = export_centauro()
    meta["vespa_150_tap"] = export_vespa()
    export_centauro_interior()
    with open(os.path.join(OUT, "vehicle_meta.json"), "w") as f:
        json.dump(meta, f, indent=2)
    print("wrote", os.path.join(OUT, "vehicle_meta.json"))


if __name__ == "__main__":
    main()
