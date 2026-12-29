#!/usr/bin/env python3
"""Split the Sketchfab prop packs in tmp/ into placeable glTF props.

Each collection GLB is separated into individual, normalised models under
assets/models/props/<category>/.  Models are written bottom-centre at the
origin, in metres, with only the base-colour texture that the runtime
understands.  KHR_materials_pbrSpecularGlossiness materials (forest pack) are
converted to core pbrMetallicRoughness.

A catalog describing every model (dimensions, default collision box and
whether it can be placed from the map editor) is written to
assets/models/props/catalog.txt.

Run from the project root:
    python3 tools/extract_props.py
"""
import json
import math
import io
import os
import re
import struct
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TMP = os.path.join(ROOT, "tmp")
OUT_ROOT = os.path.join(ROOT, "assets", "models", "props")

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
            raise ValueError("not a glTF 2.0 binary: " + path)
        json_len, json_type = struct.unpack("<II", f.read(8))
        doc = json.loads(f.read(json_len).decode("utf-8").rstrip("\x00 \t\r\n"))
        bin_len, bin_type = struct.unpack("<II", f.read(8))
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


def read_accessor(doc, binary, index):
    a = doc["accessors"][index]
    if "bufferView" not in a:
        raise ValueError("sparse/unbacked accessor not supported")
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
    return arr


def local_matrix(node):
    if "matrix" in node:
        return np.array(node["matrix"], dtype=np.float64).reshape(4, 4).T
    m = np.eye(4)
    if "translation" in node:
        m[:3, 3] = node["translation"]
    r = np.eye(4)
    if "rotation" in node:
        x, y, z, w = node["rotation"]
        r[:3, :3] = [
            [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
            [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
            [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
        ]
    s = np.eye(4)
    if "scale" in node:
        s[0, 0], s[1, 1], s[2, 2] = node["scale"]
    return m @ r @ s


def global_matrices(doc):
    nodes = doc.get("nodes", [])
    result = [np.eye(4)] * len(nodes)
    roots = doc.get("scenes", [{}])[doc.get("scene", 0)].get("nodes", [])
    stack = [(r, np.eye(4)) for r in roots]
    while stack:
        idx, parent = stack.pop()
        m = parent @ local_matrix(nodes[idx])
        result[idx] = m
        for c in nodes[idx].get("children", []):
            stack.append((c, m))
    return result


def snake(name):
    name = re.sub(r"_\d+$", "", name)
    name = re.sub(r"[^0-9A-Za-z]+", "_", name)
    name = re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", name)
    name = re.sub(r"_+", "_", name).strip("_").lower()
    return name


def collect_item(doc, binary, node_indices, globals_):
    """Return list of transformed primitive dicts for the selected subtree."""
    nodes = doc["nodes"]
    meshes = doc["meshes"]
    out = []
    visited = set()

    def rec(i):
        if i in visited:
            return
        visited.add(i)
        n = nodes[i]
        if "mesh" in n:
            g = globals_[i]
            det = np.linalg.det(g[:3, :3])
            for prim in meshes[n["mesh"]]["primitives"]:
                if prim.get("mode", 4) != 4:
                    continue
                pos = read_accessor(doc, binary, prim["attributes"]["POSITION"]).astype(np.float64)
                p4 = np.concatenate([pos, np.ones((len(pos), 1))], axis=1)
                wpos = (g @ p4.T).T[:, :3]
                nrm = None
                if "NORMAL" in prim["attributes"]:
                    nrm = read_accessor(doc, binary, prim["attributes"]["NORMAL"]).astype(np.float64)
                    try:
                        nm = np.linalg.inv(g[:3, :3]).T[:3, :3]
                    except np.linalg.LinAlgError:
                        nm = g[:3, :3]
                    nrm = (nm @ nrm.T).T
                    lens = np.linalg.norm(nrm, axis=1, keepdims=True)
                    nrm = nrm / np.maximum(lens, 1e-9)
                uv = None
                if "TEXCOORD_0" in prim["attributes"]:
                    uv = read_accessor(doc, binary, prim["attributes"]["TEXCOORD_0"]).astype(np.float64)
                if "indices" in prim:
                    idx = read_accessor(doc, binary, prim["indices"]).astype(np.uint32).reshape(-1)
                else:
                    idx = np.arange(len(pos), dtype=np.uint32)
                if det < 0:
                    idx = idx.reshape(-1, 3)[:, ::-1].reshape(-1)
                out.append({
                    "pos": wpos, "normal": nrm, "uv": uv, "indices": idx,
                    "material": prim.get("material", -1),
                })
        for c in n.get("children", []):
            rec(c)

    for ni in node_indices:
        rec(ni)
    return out


def material_info(doc, mat_index):
    """Extract the fields the runtime understands from a source material."""
    mats = doc.get("materials", [])
    if mat_index < 0 or mat_index >= len(mats):
        return {"factor": [1.0, 1.0, 1.0, 1.0], "texture": None,
                "alphaMode": "OPAQUE", "doubleSided": True}
    m = mats[mat_index]
    pbr = m.get("pbrMetallicRoughness", {})
    factor = list(pbr.get("baseColorFactor", [1.0, 1.0, 1.0, 1.0]))
    tex = pbr.get("baseColorTexture", {}).get("index")
    if "KHR_materials_pbrSpecularGlossiness" in m.get("extensions", {}):
        sg = m["extensions"]["KHR_materials_pbrSpecularGlossiness"]
        factor = list(sg.get("diffuseFactor", factor))
        if "diffuseTexture" in sg:
            tex = sg["diffuseTexture"].get("index", tex)
    return {
        "factor": factor,
        "texture": tex,
        "alphaMode": m.get("alphaMode", "OPAQUE"),
        "doubleSided": bool(m.get("doubleSided", True)),
        "name": m.get("name", ""),
    }


def build_prop(doc, binary, prims, scale, dest_path, attribution, texture_size=None, cutout_alpha=False):
    # Compute bounds in source space, then normalise bottom-centre -> origin.
    lo = np.array([1e30, 1e30, 1e30])
    hi = np.array([-1e30, -1e30, -1e30])
    for p in prims:
        lo = np.minimum(lo, p["pos"].min(axis=0))
        hi = np.maximum(hi, p["pos"].max(axis=0))
    center = np.array([(lo[0] + hi[0]) * 0.5, lo[1], (lo[2] + hi[2]) * 0.5])

    out = {
        "asset": {"version": "2.0", "generator": "wexyron extract_props.py",
                  "extras": {"attribution": attribution}},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "prop", "mesh": 0}],
        "meshes": [], "materials": [], "textures": [], "images": [],
        "samplers": [], "accessors": [], "bufferViews": [], "buffers": [],
    }
    out_bin = bytearray()

    def append_view(data, target=None, stride=None):
        while len(out_bin) % 4:
            out_bin.append(0)
        off = len(out_bin)
        out_bin.extend(data)
        bv = {"buffer": 0, "byteOffset": off, "byteLength": len(data)}
        if target is not None:
            bv["target"] = target
        if stride is not None:
            bv["byteStride"] = stride
        out["bufferViews"].append(bv)
        return len(out["bufferViews"]) - 1

    def add_accessor(data, component_type, type_name, count, target=None,
                     minmax=None):
        bv = append_view(data, target)
        acc = {"bufferView": bv, "componentType": component_type,
               "count": int(count), "type": type_name}
        if minmax is not None:
            acc["min"], acc["max"] = minmax
        out["accessors"].append(acc)
        return len(out["accessors"]) - 1

    # Map only the materials / images actually used by this item.
    src_images = doc.get("images", [])
    src_textures = doc.get("textures", [])
    src_samplers = doc.get("samplers", [])
    mat_map = {}
    tex_map = {}
    img_map = {}

    def get_image(src_img_index, sampler_index):
        if src_img_index in img_map:
            tex_index = None
            for ti, t in enumerate(out["textures"]):
                if t.get("source") == img_map[src_img_index] and t.get("sampler") == sampler_index:
                    tex_index = ti
                    break
            if tex_index is not None:
                return tex_index
        if src_img_index not in img_map:
            im = src_images[src_img_index]
            if "bufferView" not in im:
                raise ValueError("external image not supported")
            sbv = doc["bufferViews"][im["bufferView"]]
            off = sbv.get("byteOffset", 0)
            data = binary[off:off + sbv["byteLength"]]
            mime = im.get("mimeType", "image/png")
            if texture_size:
                try:
                    from PIL import Image
                    img = Image.open(io.BytesIO(data)).convert("RGB")
                    img.thumbnail((texture_size, texture_size), Image.LANCZOS)
                    buf = io.BytesIO()
                    img.save(buf, format="JPEG", quality=86)
                    data = buf.getvalue()
                    mime = "image/jpeg"
                except Exception as exc:
                    print("  texture resize failed:", exc)
            bv = append_view(data)
            new_img = {"bufferView": bv, "mimeType": mime}
            out["images"].append(new_img)
            img_map[src_img_index] = len(out["images"]) - 1
        image = img_map[src_img_index]
        if sampler_index is None and src_textures:
            sampler_index = src_textures[0].get("sampler")
        # Copy the source sampler if it exists.
        new_sampler = None
        if sampler_index is not None and sampler_index < len(src_samplers):
            s = src_samplers[sampler_index]
            new_sampler = {k: s[k] for k in
                           ("magFilter", "minFilter", "wrapS", "wrapT") if k in s}
        sampler_out = None
        if new_sampler is not None:
            if new_sampler not in out["samplers"]:
                out["samplers"].append(new_sampler)
            sampler_out = out["samplers"].index(new_sampler)
        tex = {"source": image}
        if sampler_out is not None:
            tex["sampler"] = sampler_out
        out["textures"].append(tex)
        return len(out["textures"]) - 1

    def get_material(src_mat_index):
        if src_mat_index in mat_map:
            return mat_map[src_mat_index]
        info = material_info(doc, src_mat_index)
        new_mat = {
            "name": info["name"] or "material",
            "doubleSided": info["doubleSided"],
            "pbrMetallicRoughness": {
                "baseColorFactor": info["factor"],
                "metallicFactor": 0.0,
                "roughnessFactor": 0.85,
            },
        }
        if info["alphaMode"] in ("BLEND", "MASK"):
            if info["alphaMode"] == "BLEND" and cutout_alpha:
                # Foliage cards: cutout alpha writes depth and avoids sorting
                # artifacts between overlapping trees/bushes.
                new_mat["alphaMode"] = "MASK"
                new_mat["alphaCutoff"] = 0.35
            else:
                new_mat["alphaMode"] = info["alphaMode"]
                if info["alphaMode"] == "MASK":
                    new_mat["alphaCutoff"] = 0.5
        if info["texture"] is not None and 0 <= info["texture"] < len(src_textures):
            src_tex = src_textures[info["texture"]]
            source_img = src_tex.get("source")
            if source_img is not None:
                tex_index = get_image(source_img, src_tex.get("sampler"))
                new_mat["pbrMetallicRoughness"]["baseColorTexture"] = {"index": tex_index}
        out["materials"].append(new_mat)
        mat_map[src_mat_index] = len(out["materials"]) - 1
        return mat_map[src_mat_index]

    primitives = []
    for p in prims:
        pos = ((p["pos"] - center) * scale).astype("<f4")
        attrs = {}
        pos_acc = add_accessor(
            pos.tobytes(), 5126, "VEC3", len(pos), target=34962,
            minmax=([float(x) for x in pos.min(axis=0)],
                    [float(x) for x in pos.max(axis=0)]))
        attrs["POSITION"] = pos_acc
        if p["normal"] is not None:
            nrm = p["normal"].astype("<f4")
            attrs["NORMAL"] = add_accessor(nrm.tobytes(), 5126, "VEC3", len(nrm), target=34962)
        if p["uv"] is not None:
            uv = p["uv"].astype("<f4")
            attrs["TEXCOORD_0"] = add_accessor(uv.tobytes(), 5126, "VEC2", len(uv), target=34962)
        idx = p["indices"].astype("<u4")
        idx_acc = add_accessor(idx.tobytes(), 5125, "SCALAR", len(idx), target=34963)
        prim = {"attributes": attrs, "indices": idx_acc, "mode": 4}
        if p["material"] >= 0:
            prim["material"] = get_material(p["material"])
        primitives.append(prim)

    out["meshes"].append({"name": "prop", "primitives": primitives})
    # Drop empty arrays that glTF validators dislike.
    for key in ("materials", "textures", "images", "samplers"):
        if not out[key]:
            del out[key]
    out["buffers"] = [{"byteLength": len(out_bin)}]
    write_glb(dest_path, out, bytes(out_bin))

    # Dimensions after normalisation.
    w, h, d = (hi - lo) * scale
    return float(w), float(h), float(d), float(scale)


def process_pack(path, category, specs, attribution):
    doc, binary = load_glb(path)
    globals_ = global_matrices(doc)
    nodes = doc["nodes"]

    # Locate the container node whose children are the collection items.
    container = None
    for i, n in enumerate(nodes):
        if n.get("name") in ("GLTF_SceneRootNode", "RootNode"):
            container = i
            break
    if container is None:
        raise ValueError("collection container not found in " + path)

    child_by_name = {nodes[c].get("name", ""): c for c in nodes[container].get("children", [])}
    entries = []
    for spec in specs:
        if "nodes" in spec:
            node_indices = [spec["nodes"][0]]  # unused
        names = spec.get("source_names", [])
        children = []
        if spec.get("source_all"):
            children = list(nodes[container].get("children", []))
            names = [nodes[c].get("name", "") for c in children]
        elif spec.get("parent_node"):
            parent = child_by_name.get(spec["parent_node"])
            if parent is None:
                for cname, cidx in child_by_name.items():
                    if snake(cname) == snake(spec["parent_node"]):
                        parent = cidx
                        break
            if parent is None:
                raise ValueError("parent %r not found in %s" % (spec["parent_node"], path))
            kids = nodes[parent].get("children", [])
            idx = int(spec.get("child_index", 0))
            if idx < 0 or idx >= len(kids):
                raise ValueError("child index %d out of range for %s" % (idx, spec["parent_node"]))
            children = [kids[idx]]
            names = [nodes[children[0]].get("name", "")]
        else:
            for name in names:
                match = None
                for cname, cidx in child_by_name.items():
                    if cname == name or snake(cname) == snake(name):
                        match = cidx
                        break
                if match is None:
                    raise ValueError("item %r not found in %s" % (name, path))
                children.append(match)
        prims = collect_item(doc, binary, children, globals_)
        if not prims:
            print("  skip empty item", names)
            continue
        dest = os.path.join(OUT_ROOT, category, spec["id"] + ".glb")
        w, h, d, _ = build_prop(doc, binary, prims, spec.get("scale", spec["scale_default"]),
                                dest, attribution, spec.get("texture_size"),
                                cutout_alpha=(category == "forest"))
        entries.append({
            "id": spec["id"], "category": category,
            "scale": spec.get("scale", spec["scale_default"]),
            "file": category + "/" + spec["id"] + ".glb",
            "placeable": spec.get("placeable", True),
            "solid": spec.get("solid", True),
            "collision": spec.get("collision", (w, h, d)),
            "model_size": (w, h, d),
            "source_names": names,
            "variation": spec.get("variation", "-"),
            "kind": spec.get("kind", "-"),
            "dest": dest,
            "prims": prims,
        })
        print("  %-32s %6.2f x %6.2f x %6.2f m  (%d prims)" % (spec["id"], w, h, d, len(prims)))
    return entries


def forest_specs():
    names = [
        "AppleTree_0", "AshTree_1", "CherryTree_2", "PlumTree_3", "HollyShrub_4",
        "RaspberryShrub_5", "BoulderMossyLarge_6", "BoulderOutcropMossyLarge_7",
        "BoulderOutcropMossyMedium_8", "BoulderOutcropPlainLarge_9",
        "BoulderOutcropPlainMedium_10", "BoulderPlainLarge_11",
        "Coniferous Dead Log_12", "Coniferous Dead Tree_13", "Coniferous Dead Tree 2_14",
        "Coniferous Sapling_15", "ConiferousShrub_16", "FirTree_17", "NobleFirTree_18",
        "PineTree_19", "Birch1_20", "Birch2_21", "BirchOrange1_22", "BirchOrange2_23",
        "Maple_24", "Oak_25", "Birch3_26", "DeciduousShrub_27", "DeciduousDead2_28",
        "DeciduousDead1_29", "DeciduousLog_30", "DeciduousShrub2_31",
        "DeciduousSapling_32", "DeciduousSapling2_33",
    ]
    specs = []
    for raw in names:
        sid = snake(raw)
        spec = {"id": sid, "source_names": [raw], "scale_default": 0.7,
                "placeable": True, "solid": True}
        # Trees get a narrow trunk collider so players can walk under the canopy.
        tree_like = ("tree" in sid or sid.startswith("birch") or
                     sid in ("maple", "oak", "deciduous_dead1", "deciduous_dead2"))
        if tree_like:
            spec["collision"] = (0.80, None, 0.80)  # height filled later
        elif "sapling" in sid:
            spec["collision"] = (0.50, None, 0.50)
        elif "shrub" in sid:
            spec["collision"] = (0.85, None, 0.85)
        specs.append(spec)
    return specs


def fill_collision(entries):
    for e in entries:
        c = e.get("collision")
        w, h, d = e["model_size"]
        if c is None:
            e["collision"] = (w, h, d)
        else:
            cw, ch, cd = c
            if ch is None:
                ch = h
            e["collision"] = (float(cw), float(ch), float(cd))


URBAN_CITY_SCALE = 15.0


def flatten_urban_ground(prims):
    """Collapse the miniature's stacked ground layers to one near-flat plane.

    The source city is a tabletop-scale model whose road/sidewalk layers sit
    only a few centimetres apart in source units.  Scaled up for gameplay
    those offsets become metre-high platforms, so compress everything below
    the building base line (y=0.05) into a few centimetres above the ground
    plane while leaving upper building geometry untouched.
    """
    for p in prims:
        pos = p["pos"].copy()
        low = pos[:, 1] < 0.09
        pos[low, 1] = 0.05 + (pos[low, 1] - 0.05) * 0.1
        p["pos"] = pos


def urban_collision_boxes(prims, scale):
    """Build collision boxes from the city mesh footprint at body height.

    Horizontal slices through the walls/fences are flood-filled from the map
    border: enclosed interiors (houses) become solid footprints while thin
    garden walls remain thin obstacles and open yards/streets stay walkable.
    The footprint is decomposed into rectangles and each box gets the local
    roof/wall top height.
    """
    from PIL import Image, ImageDraw

    positions = np.concatenate([p["pos"] for p in prims]).astype(np.float64)
    tris_list = []
    offset = 0
    for p in prims:
        idx = p["indices"].reshape(-1, 3).astype(np.int64) + offset
        tris_list.append(idx)
        offset += len(p["pos"])
    tris = np.concatenate(tris_list)

    src_lo = positions.min(axis=0)
    src_hi = positions.max(axis=0)
    src_cx = (src_lo[0] + src_hi[0]) * 0.5
    src_cz = (src_lo[2] + src_hi[2]) * 0.5
    src_y0 = src_lo[1]

    res = 0.01
    width_px = int(math.ceil((src_hi[0] - src_lo[0]) / res)) + 2
    height_px = int(math.ceil((src_hi[2] - src_lo[2]) / res)) + 2
    slice_y = 0.09

    walls_img = Image.new("L", (width_px, height_px), 0)
    draw_walls = ImageDraw.Draw(walls_img)
    for tri in tris:
        v = positions[tri]
        ymin, ymax = float(v[:, 1].min()), float(v[:, 1].max())
        if not (ymin <= slice_y <= ymax) or ymax - ymin < 1e-5:
            continue
        pts = []
        for a, b in ((0, 1), (1, 2), (2, 0)):
            ya, yb = v[a, 1], v[b, 1]
            if (ya - slice_y) * (yb - slice_y) < 0 or abs(ya - slice_y) < 1e-9 or abs(yb - slice_y) < 1e-9:
                den = yb - ya
                if abs(den) < 1e-9:
                    continue
                t = (slice_y - ya) / den
                pts.append((v[a, 0] + t * (v[b, 0] - v[a, 0]),
                            v[a, 2] + t * (v[b, 2] - v[a, 2])))
        unique = []
        for p in pts:
            if not any(abs(p[0] - q[0]) < 1e-6 and abs(p[1] - q[1]) < 1e-6 for q in unique):
                unique.append(p)
        if len(unique) >= 2:
            a, b = unique[0], unique[1]
            draw_walls.line([
                ((a[0] - src_lo[0]) / res + 1, (a[1] - src_lo[2]) / res + 1),
                ((b[0] - src_lo[0]) / res + 1, (b[1] - src_lo[2]) / res + 1)
            ], fill=1, width=1)

    # Flood the outside from the border; everything else is enclosed footprint.
    ImageDraw.floodfill(walls_img, (0, 0), 2)
    wall_pixels = np.array(walls_img, dtype=np.uint8)
    footprint = wall_pixels != 2

    # Height map: top surface over the footprint, drawn lowest to highest.
    height_img = Image.new("F", (width_px, height_px), 0.0)
    draw_height = ImageDraw.Draw(height_img)
    tri_order = []
    for tri in tris:
        ymax = float(positions[tri, 1].max())
        if ymax > 0.055:
            tri_order.append((ymax, tri))
    tri_order.sort(key=lambda item: item[0])
    for ymax, tri in tri_order:
        v = positions[tri]
        poly = [((q[0] - src_lo[0]) / res + 1, (q[2] - src_lo[2]) / res + 1) for q in v]
        area = abs((poly[1][0] - poly[0][0]) * (poly[2][1] - poly[0][1]) -
                   (poly[2][0] - poly[0][0]) * (poly[1][1] - poly[0][1]))
        if area > 0.5:
            draw_height.polygon(poly, fill=ymax)
        else:
            draw_height.line([poly[0], poly[1], poly[2], poly[0]], fill=ymax, width=2)
    heights = np.array(height_img, dtype=np.float32)

    # Majority-free cell occupancy keeps thin garden walls, then greedy merge.
    cell = 0.05
    nx = int(math.ceil((src_hi[0] - src_lo[0]) / cell))
    nz = int(math.ceil((src_hi[2] - src_lo[2]) / cell))
    mask = np.zeros((nz, nx), dtype=bool)
    for iz in range(nz):
        pz0 = int(math.floor(iz * cell / res)) + 1
        pz1 = int(math.ceil((iz + 1) * cell / res))
        row = footprint[pz0:pz1 + 1]
        for ix in range(nx):
            px0 = int(math.floor(ix * cell / res)) + 1
            px1 = int(math.ceil((ix + 1) * cell / res))
            if row[:, px0:px1 + 1].any():
                mask[iz, ix] = True

    active = {}
    rects = []
    for y in range(nz):
        runs = []
        x = 0
        while x < nx:
            if mask[y, x]:
                x0 = x
                while x < nx and mask[y, x]:
                    x += 1
                runs.append((x0, x))
            else:
                x += 1
        new_active = {}
        for run in runs:
            if run in active:
                y0, h = active.pop(run)
                new_active[run] = (y0, h + 1)
            else:
                new_active[run] = (y, 1)
        for run, (y0, h) in active.items():
            rects.append((run[0], y0, run[1], y0 + h))
        active = new_active
    for run, (y0, h) in active.items():
        rects.append((run[0], y0, run[1], y0 + h))

    raw = []
    for ix0, iz0, ix1, iz1 in rects:
        px0 = int(math.floor(ix0 * cell / res)) + 1
        px1 = int(math.ceil(ix1 * cell / res))
        pz0 = int(math.floor(iz0 * cell / res)) + 1
        pz1 = int(math.ceil(iz1 * cell / res))
        sub = footprint[pz0:pz1 + 1, px0:px1 + 1]
        zs, xs = np.nonzero(sub)
        if len(xs) == 0:
            continue
        xmin = src_lo[0] + (px0 + xs.min() - 1) * res
        xmax = src_lo[0] + (px0 + xs.max()) * res
        zmin = src_lo[2] + (pz0 + zs.min() - 1) * res
        zmax = src_lo[2] + (pz0 + zs.max()) * res
        hmax = float(heights[pz0:pz1 + 1, px0:px1 + 1].max())
        if hmax < src_lo[1] + 0.05:
            hmax = float(src_hi[1])
        width = (xmax - xmin) * scale
        depth = (zmax - zmin) * scale
        top = (hmax - src_y0) * scale
        if width <= 0.05 or depth <= 0.05 or top <= 0.05:
            continue
        cx = ((xmin + xmax) * 0.5 - src_cx) * scale
        cz = ((zmin + zmax) * 0.5 - src_cz) * scale
        raw.append(((cx, top * 0.5, cz), (width, top, depth)))
    raw.sort(key=lambda item: (round(item[0][2], 3), round(item[0][0], 3)))
    return raw

def collision_shell(pid, w, h, d, scale=1.0):
    """Explicit wall/floor/roof collision boxes for enterable structures."""
    boxes = []
    if pid == "barn":
        hw, hd = w * 0.5, d * 0.5
        t = 0.35
        wall_h = min(h * 0.53, 3.6)
        door_half = 1.05
        door_top = 2.55
        # Floor and roof shell
        boxes.append(((0.0, 0.02, 0.0), (w, 0.04, d)))
        boxes.append(((0.0, (wall_h + h) * 0.5, 0.0), (w, h - wall_h, d)))
        # Long side walls
        boxes.append(((-(hw - t * 0.5), wall_h * 0.5, 0.0), (t, wall_h, d)))
        boxes.append(((hw - t * 0.5, wall_h * 0.5, 0.0), (t, wall_h, d)))
        # Gable end walls with a doorway in the middle
        side_w = hw - door_half
        side_cx = (hw + door_half) * 0.5
        for sign in (1.0, -1.0):
            z = sign * (hd - t * 0.5)
            boxes.append(((-side_cx, wall_h * 0.5, z), (side_w, wall_h, t)))
            boxes.append(((side_cx, wall_h * 0.5, z), (side_w, wall_h, t)))
            boxes.append(((0.0, (door_top + wall_h) * 0.5, z),
                          (door_half * 2.0, wall_h - door_top, t)))
        return boxes
    if pid.startswith("subway_metro_car_"):
        hw, hd = w * 0.5, d * 0.5
        t = 0.18
        floor_top = 0.865 * (h / 3.67961)
        wall_top = 3.03 * (h / 3.67961)
        # Floor and roof shell
        boxes.append(((0.0, floor_top - 0.08, 0.0), (w, 0.16, d - 0.20)))
        boxes.append(((0.0, (wall_top + h) * 0.5, 0.0), (w, h - wall_top, d)))
        # Track-side wall is solid; platform-side wall has the two open doors.
        boxes.append(((-(hw - t * 0.5), wall_top * 0.5, 0.0), (t, wall_top, d)))
        door_gaps = {
            "subway_metro_car_01": [(-3.03, -1.45), (6.01, 7.59)],
            "subway_metro_car_02": [(1.45, 3.03)],
            "subway_metro_car_03": [],
            "subway_metro_car_04": [(1.45, 3.03)],
            "subway_metro_car_05": [(1.45, 3.03)],
        }.get(pid, [])
        cuts = [-hd] + [v for gap in door_gaps for v in gap] + [hd]
        for i in range(0, len(cuts), 2):
            a, b = cuts[i], cuts[i + 1]
            if b - a <= 0.01:
                continue
            boxes.append(((hw - t * 0.5, wall_top * 0.5, (a + b) * 0.5),
                          (t, wall_top, b - a)))
        # End walls
        for sign in (1.0, -1.0):
            boxes.append(((0.0, wall_top * 0.5, sign * (hd - t * 0.5)),
                          (w, wall_top, t)))
        return boxes
    return boxes


def main():
    os.makedirs(OUT_ROOT, exist_ok=True)
    all_entries = []

    barn_attr = ("Barn Day1 3December2022challenge by buresin.eduard, "
                 "CC BY 4.0, https://sketchfab.com/3d-models/barn-day1-3december2022challenge-3e5914d846d84d1995e8d73575fbf615")
    construction_attr = ("Construction School by Stasgunko, CC BY 4.0, "
                         "https://sketchfab.com/3d-models/construction-school-eb4b7a91e0ad4106a2fe787ac74b0598")
    forest_attr = ("Various Forest Assets Pack by dariiiii, CC BY 4.0, "
                   "https://sketchfab.com/3d-models/various-forest-assets-pack-cf138b8eb2d340cda643ed59f824989c")
    ruins_attr = ("Medieval Wall of Bricks Assets by nathan.arditti, CC BY 4.0, "
                  "https://sketchfab.com/3d-models/medieval-wall-of-bricks-assets-3ca0a433138c4c4299da7a2b03eecc28")
    rocks_attr = ("Stylised Rocks Asset Pack by Bl4ckGh0st, CC BY 4.0, "
                  "https://sketchfab.com/3d-models/stylised-rocks-asset-pack-d17f102674e84593831f80bc4a451d4d")
    subway_attr = ("Abandoned Metro Station - Backrooms Subway by syedabbas0815, "
                   "CC BY 4.0, https://sketchfab.com/3d-models/abandoned-metro-station-backrooms-subway-e2967505d53e4fd8b6c8c4b2dd8a0dc3")
    urban_attr = ("Low_poly City v2 by Riyan Afridi, CC BY 4.0, "
                  "https://sketchfab.com/3d-models/low-poly-city-v2-9c06dab22dfa4292b5d6390a5148dda4")

    print("[barn]")
    entries = process_pack(
        os.path.join(TMP, "barn", "barn_day1_3december2022challenge.glb"), "barn",
        [{"id": "barn", "source_names": [
            "Cube", "Cube.001", "Cube.009", "Window", "Cube.013"],
          "scale_default": 1.0, "placeable": True, "solid": True}],
        barn_attr)
    fill_collision(entries)
    all_entries += entries

    print("[construction]")
    entries = process_pack(
        os.path.join(TMP, "construction side", "construction_school.glb"), "construction",
        [{"id": "construction_school", "source_all": True,
          "scale_default": 0.9, "placeable": True, "solid": True}],
        construction_attr)
    # The garbled source names depend on how the file was decoded; fall back to
    # selecting every child of the RootNode if the exact match fails.
    fill_collision(entries)
    all_entries += entries

    # The construction source has mojibake node names; regenerate it by index.
    # (Handled before forest so failures are obvious.)

    print("[forest]")
    entries = process_pack(
        os.path.join(TMP, "forest", "various_forest_assets_pack.glb"), "forest",
        forest_specs(), forest_attr)
    fill_collision(entries)
    all_entries += entries

    print("[medieval]")
    ruin_names = [
        ("medieval_wall_large", "Assets 1"),
        ("medieval_wall_broken", "Asstes 2"),
        ("medieval_rubble_small", "Assets 3"),
        ("medieval_wall_thin", "Assets 7"),
        ("medieval_arch_ruin", "Assets 4"),
        ("medieval_ruin_a", "Assets 5"),
        ("medieval_floor_slab", "Assets 8"),
        ("medieval_rubble_pile", "Assets 6"),
        ("medieval_column_tall", "Assets 12"),
        ("medieval_wall_tall", "Assets 10"),
        ("medieval_column_wide", "Assets 11"),
        ("medieval_wall_short", "Base wall"),
        ("medieval_tower_ruin", "Assets 9"),
    ]
    entries = process_pack(
        os.path.join(TMP, "medival ruins", "medieval_wall_of_bricks_assets.glb"), "medieval",
        [{"id": sid, "source_names": [raw], "scale_default": 1.0,
          "placeable": True, "solid": True} for sid, raw in ruin_names],
        ruins_attr)
    fill_collision(entries)
    all_entries += entries

    print("[rocks]")
    rock_specs = []
    for vkey, vname in [("plain", "Plain"), ("mossy", "Mossy"),
                        ("snowy", "Snowy"), ("desert", "Desert")]:
        for i in range(32):
            rock_specs.append({
                "id": "rock_%s_%02d" % (vkey, i + 1),
                "parent_node": vname + "_Rock1", "child_index": i,
                "scale_default": 1.0, "placeable": True, "solid": True,
                "variation": vkey, "kind": "small", "texture_size": 256,
            })
        for i in range(14):
            rock_specs.append({
                "id": "rock_%s_group_%02d" % (vkey, i + 1),
                "parent_node": vname + "_Rock_Group1", "child_index": i,
                "scale_default": 1.0, "placeable": True, "solid": True,
                "variation": vkey, "kind": "large", "texture_size": 256,
            })
    entries = process_pack(
        os.path.join(TMP, "rocks", "stylised_rocks_asset_pack.glb"), "rocks",
        rock_specs, rocks_attr)
    fill_collision(entries)
    all_entries += entries

    print("[subway]")
    subway_doc, subway_bin = load_glb(
        os.path.join(TMP, "subway", "abandoned_metro_station_-_backrooms_subway.glb"))
    subway_children = []
    for i, n in enumerate(subway_doc["nodes"]):
        if n.get("name") == "GLTF_SceneRootNode":
            subway_children = n.get("children", [])
            break
    by_name = {subway_doc["nodes"][c].get("name", ""): c for c in subway_children}
    subway_specs = [
        ("subway_concourse", ["Concourse_0"], True, (0, 0, 0)),
        ("subway_metro_car_01", ["Metro car 01_1"], True, (0, 0, 0)),
        ("subway_metro_car_02", ["Metro car 02_2"], True, (0, 0, 0)),
        ("subway_metro_car_03", ["Metro car 03_3"], True, (0, 0, 0)),
        ("subway_metro_car_04", ["Metro car 04_4"], True, (0, 0, 0)),
        ("subway_metro_car_05", ["Metro car 05_5"], True, (0, 0, 0)),
        ("subway_platform_floor", ["Platform floor_6"], True, (0, 0, 0)),
        ("subway_platform_structure", ["Platform structure_7"], False, (0, 0, 0)),
        ("subway_station_furniture", ["Station furniture_8"], False, (0, 0, 0)),
        ("subway_track_tunnel", ["Track and tunnel_9"], False, (0, 0, 0)),
    ]
    # Train door windows + tinted glazing are separate top-level nodes; merge
    # them into one trim prop so the cars look complete.
    trim_names = [n.get("name", "") for n in subway_doc["nodes"]
                  if n.get("name", "").startswith("Train_")]
    subway_specs.append(("subway_train_trim", trim_names, False, (0, 0, 0)))

    globals_s = global_matrices(subway_doc)
    subway_entries = []
    for sid, names, solid, col in subway_specs:
        kids = [by_name[n] for n in names if n in by_name]
        if not kids:
            print("  missing subway item", names[:2])
            continue
        prims = collect_item(subway_doc, subway_bin, kids, globals_s)
        dest = os.path.join(OUT_ROOT, "subway", sid + ".glb")
        w, h, d, _ = build_prop(subway_doc, subway_bin, prims, 1.0, dest, subway_attr)
        subway_entries.append({
            "id": sid, "category": "subway", "file": "subway/" + sid + ".glb",
            "scale": 1.0,
            "placeable": False, "solid": solid,
            "collision": (w, h, d), "model_size": (w, h, d),
            "source_names": names, "dest": dest,
        })
        print("  %-32s %6.2f x %6.2f x %6.2f m  (%d prims)" % (sid, w, h, d, len(prims)))
    all_entries += subway_entries

    print("[urban_city]")
    urban_doc, urban_bin = load_glb(
        os.path.join(TMP, "urban_city", "low_poly_city_v2.1.glb"))
    urban_globals = global_matrices(urban_doc)
    urban_prims = collect_item(urban_doc, urban_bin, [0], urban_globals)
    flatten_urban_ground(urban_prims)
    urban_dest = os.path.join(OUT_ROOT, "urban_city", "urban_city.glb")
    w, h, d, _ = build_prop(urban_doc, urban_bin, urban_prims,
                            URBAN_CITY_SCALE, urban_dest, urban_attr)
    urban_boxes = urban_collision_boxes(urban_prims, URBAN_CITY_SCALE)
    urban_entries = [{
        "id": "urban_city", "category": "urban_city",
        "file": "urban_city/urban_city.glb",
        "scale": URBAN_CITY_SCALE,
        "placeable": True, "solid": True,
        "collision": (w, h, d), "model_size": (w, h, d),
        "boxes": urban_boxes,
        "source_names": ["city_merged"], "dest": urban_dest,
    }]
    print("  %-32s %6.2f x %6.2f x %6.2f m  (%d prims)" % (
        "urban_city", w, h, d, len(urban_prims)))
    all_entries += urban_entries

    # Write the catalog.  Collision size is local width/height/depth with the
    # box resting on the prop origin; optional box lines replace it with an
    # explicit multi-box shell (used by enterable buildings and train cars).
    catalog_path = os.path.join(OUT_ROOT, "catalog.txt")
    with open(catalog_path, "w", encoding="utf-8") as f:
        f.write("# id file category placeable solid colW colH colD modelW modelH modelD\n")
        for e in all_entries:
            cw, ch, cd = e["collision"]
            mw, mh, md = e["model_size"]
            if "boxes" not in e:
                e["boxes"] = collision_shell(e["id"], mw, mh, md, e.get("scale", 1.0))
            f.write("%s %s %s %d %d %.4f %.4f %.4f %.4f %.4f %.4f %s %s\n" % (
                e["id"], e["file"], e["category"],
                1 if e["placeable"] else 0, 1 if e["solid"] else 0,
                cw, ch, cd, mw, mh, md,
                e.get("variation", "-"), e.get("kind", "-")))
            for c, sz in e["boxes"]:
                f.write("box %s %.4f %.4f %.4f %.4f %.4f %.4f\n" % (
                    e["id"], c[0], c[1], c[2], sz[0], sz[1], sz[2]))
    print("wrote %d props and %s" % (len(all_entries), catalog_path))

    # Save placement metadata for the map generator (source bounds, too).
    meta = []
    for e in all_entries:
        meta.append({
            "id": e["id"], "category": e["category"],
            "model_size": e["model_size"], "collision": e["collision"],
            "solid": e["solid"], "boxes": e.get("boxes", []),
        })
    with open("/tmp/wexyron_props_meta.json", "w", encoding="utf-8") as f:
        json.dump(meta, f, indent=2)
    print("wrote /tmp/wexyron_props_meta.json")


if __name__ == "__main__":
    main()
