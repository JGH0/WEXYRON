#!/usr/bin/env python3
"""Generate the barn_in_the_woods, subway and urban_city maps from the prop catalog.

Run after tools/extract_props.py (and optionally tools/decimate_props.py):
    python3 tools/generate_prop_maps.py
"""
import math
import os
import random

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CATALOG = os.path.join(ROOT, "assets", "models", "props", "catalog.txt")
MAPS = os.path.join(ROOT, "assets", "maps")


def load_catalog():
    props = {}
    with open(CATALOG) as f:
        for line in f:
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            t = line.split()
            if t[0] == "box":
                if t[1] in props and len(t) >= 8:
                    props[t[1]].setdefault("boxes", []).append(
                        (tuple(float(x) for x in t[2:5]),
                         tuple(float(x) for x in t[5:8])))
                continue
            if len(t) < 11:
                continue
            props[t[0]] = {
                "file": t[1], "category": t[2],
                "placeable": int(t[3]) != 0, "solid": int(t[4]) != 0,
                "collision": tuple(float(x) for x in t[5:8]),
                "model_size": tuple(float(x) for x in t[8:11]),
            }
    return props


def prop_line(props, pid, x, y, z, yaw=0.0, scale=1.0, solid=None):
    p = props[pid]
    if solid is None:
        solid = p["solid"]
    cw, ch, cd = p["collision"]
    return "prop %s %.3f %.3f %.3f %.1f %.3f %d %.4f %.4f %.4f" % (
        pid, x, y, z, yaw, scale, 1 if solid else 0, cw, ch, cd)


def add_prop(lines, props, pid, x, y, z, yaw=0.0, scale=1.0, solid=None):
    """Append a prop line plus its explicit collision shell boxes."""
    index = sum(1 for line in lines if line.startswith("prop "))
    lines.append(prop_line(props, pid, x, y, z, yaw, scale, solid))
    for center, size in props[pid].get("boxes", []):
        lines.append("prop_box %d %.4f %.4f %.4f %.4f %.4f %.4f" % (
            index, center[0], center[1], center[2],
            size[0], size[1], size[2]))


def write_barn_map(props):
    rng = random.Random(20261228)
    lines = []
    lines.append("# Barn in the Woods")
    lines.append("name barn_in_the_woods")
    lines.append("dimensions 110.0 20.0 110.0")
    lines.append("")
    lines.append("# Grassy ground and a dirt apron around the barn")
    lines.append("block 0.0 -1.0 0.0 110.0 2.0 110.0 0 1 1 0.34 0.58 0.30")
    lines.append("block 0.0 0.01 0.0 14.0 0.02 26.0 7 1 0 0.42 0.33 0.24")
    lines.append("")
    lines.append("# Forest boundary banks")
    lines.append("block 0.0 2.5 54.5 110.0 7.0 1.0 7 1 1 0.28 0.24 0.18")
    lines.append("block 0.0 2.5 -54.5 110.0 7.0 1.0 7 1 1 0.28 0.24 0.18")
    lines.append("block 54.5 2.5 0.0 1.0 7.0 110.0 7 1 1 0.28 0.24 0.18")
    lines.append("block -54.5 2.5 0.0 1.0 7.0 110.0 7 1 1 0.28 0.24 0.18")
    lines.append("")
    lines.append("# The barn (enter through the open doors on either gable end)")
    add_prop(lines, props, "barn", 0.0, 0.0, 0.0, 0.0)
    lines.append("")

    lines.append("# Trees surrounding the clearing")
    trees = [
        "apple_tree", "ash_tree", "cherry_tree", "plum_tree",
        "fir_tree", "noble_fir_tree", "pine_tree",
        "birch1", "birch2", "birch_orange1", "birch_orange2", "birch3",
        "maple", "oak", "coniferous_dead_tree", "coniferous_dead_tree_2",
    ]
    placed = []
    attempts = 0
    count = 0
    while count < 76 and attempts < 4000:
        attempts += 1
        ang = rng.uniform(0.0, math.tau)
        # Keep a clear ring around the barn; trees start at the clearing edge.
        radius = rng.uniform(19.0, 47.0)
        x = math.cos(ang) * radius
        z = math.sin(ang) * radius
        if abs(x) < 8.5 and abs(z) < 14.5:
            continue
        # Keep the spawn lanes and the approach to the barn doors open.
        if abs(z) < 7.0 and abs(x) < 23.0:
            continue
        if abs(x) < 6.0 and abs(z) < 27.0:
            continue
        if any((x - px) ** 2 + (z - pz) ** 2 < 3.4 ** 2 for px, pz in placed):
            continue
        placed.append((x, z))
        tid = rng.choice(trees)
        add_prop(lines, props, tid, x, 0.0, z, rng.uniform(0.0, 360.0))
        count += 1
    lines.append("")

    lines.append("# Rocks and fallen logs around the clearing and woods")
    rocks = [
        ("rock_plain_08", 12.0), ("rock_mossy_07", 13.5),
        ("rock_plain_group_01", 15.0), ("rock_mossy_group_02", 17.0),
        ("rock_plain_group_04", 19.0), ("rock_mossy_group_07", 22.0),
        ("rock_desert_12", 24.0), ("rock_snowy_05", 26.0),
        ("rock_mossy_15", 28.0), ("rock_plain_group_03", 32.0),
        ("rock_mossy_group_05", 36.0), ("rock_desert_group_07", 41.0),
        ("rock_snowy_group_02", 44.0),
    ]
    for rid, radius in rocks:
        for _ in range(20):
            ang = rng.uniform(0.0, math.tau)
            x = math.cos(ang) * radius
            z = math.sin(ang) * radius
            if abs(x) < 8.5 and abs(z) < 14.5:
                continue
            if abs(z) < 7.0 and abs(x) < 22.0:
                continue
            break
        add_prop(lines, props, rid, x, 0.0, z, rng.uniform(0.0, 360.0))
    for _ in range(7):
        ang = rng.uniform(0.0, math.tau)
        radius = rng.uniform(11.0, 29.0)
        x = math.cos(ang) * radius
        z = math.sin(ang) * radius
        if abs(x) < 8.5 and abs(z) < 14.0:
            continue
        add_prop(lines, props, rng.choice(["deciduous_log", "coniferous_dead_log"]),
                 x, 0.0, z, rng.uniform(0.0, 360.0))
    lines.append("")

    lines.append("# Grass, shrubs, saplings and dead undergrowth")
    low = ["holly_shrub", "raspberry_shrub", "coniferous_shrub", "deciduous_shrub",
           "deciduous_shrub2", "deciduous_sapling", "deciduous_sapling2",
           "coniferous_sapling", "deciduous_dead2"]
    for _ in range(44):
        ang = rng.uniform(0.0, math.tau)
        radius = rng.uniform(9.5, 40.0)
        x = math.cos(ang) * radius
        z = math.sin(ang) * radius
        if abs(x) < 8.5 and abs(z) < 13.5:
            continue
        if abs(z) < 6.0 and abs(x) < 19.0:
            continue
        add_prop(lines, props, rng.choice(low), x, 0.0, z,
                 rng.uniform(0.0, 360.0))
    lines.append("")

    lines.append("# Spawn points")
    lines.append("spawn 0.0 0.05 -15.0 90.0 0.0")
    lines.append("spawn 0.0 0.05 15.0 -90.0 0.0")
    lines.append("spawn -14.0 0.05 0.0 0.0 0.0")
    lines.append("spawn 14.0 0.05 0.0 180.0 0.0")
    lines.append("spawn -12.0 0.05 -12.0 45.0 0.0")
    lines.append("spawn 12.0 0.05 12.0 -135.0 0.0")
    lines.append("spawn -12.0 0.05 12.0 -45.0 0.0")
    lines.append("spawn 12.0 0.05 -12.0 135.0 0.0")
    lines.append("team_spawn -20.0 0.05 -5.0 0 0.0 0.0")
    lines.append("team_spawn -20.0 0.05 0.0 0 0.0 0.0")
    lines.append("team_spawn -20.0 0.05 5.0 0 0.0 0.0")
    lines.append("team_spawn -21.0 0.05 9.0 0 25.0 0.0")
    lines.append("team_spawn 20.0 0.05 -5.0 1 180.0 0.0")
    lines.append("team_spawn 20.0 0.05 0.0 1 180.0 0.0")
    lines.append("team_spawn 20.0 0.05 5.0 1 180.0 0.0")
    lines.append("team_spawn 21.0 0.05 -9.0 1 155.0 0.0")
    lines.append("bomb_site -12.0 0.03 8.0 A")
    lines.append("bomb_site 12.0 0.03 -8.0 B")
    lines.append("cover 0.0 12.0 32.0 -90.0 -15.0")
    path = os.path.join(MAPS, "barn_in_the_woods.map")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    print("wrote", path, "with", count, "trees")


def write_subway_map(props):
    lines = []
    lines.append("# Subway - abandoned metro station")
    lines.append("name subway")
    lines.append("dimensions 20.0 12.0 130.0")
    lines.append("")
    lines.append("# Ground slab below the track and structural boundary walls")
    lines.append("block 0.0 -1.55 0.0 24.0 0.20 130.0 1 1 1 0.22 0.24 0.26")
    lines.append("block 3.72 1.20 10.0 0.50 5.40 100.0 3 1 1 0.28 0.30 0.33")
    lines.append("block -6.50 1.20 5.0 0.50 5.40 118.0 3 1 1 0.28 0.30 0.33")
    lines.append("block 0.0 1.20 59.0 11.5 5.40 0.50 3 1 1 0.28 0.30 0.33")
    lines.append("")

    # Source station coordinates are shifted by (-2, +50) so the long station
    # is centred on the map origin.
    dx, dz = -2.0, 50.0
    subway = [
        # id, source centre (x, minY, z)
        ("subway_concourse", 1.935, -0.435, -99.4475),
        ("subway_metro_car_01", -1.58, -0.829611, -4.4),
        ("subway_metro_car_02", -1.58, -0.829611, -22.6),
        ("subway_metro_car_03", -1.58, -0.829611, -40.8),
        ("subway_metro_car_04", -1.58, -0.829611, -59.0),
        ("subway_metro_car_05", -1.58, -0.829611, -77.2),
        ("subway_platform_floor", 2.7325, -1.16, -39.95),
        ("subway_platform_structure", 1.9675, -0.08, -39.745),
        ("subway_station_furniture", 3.68375, 0.001, -40.76875),
        ("subway_track_tunnel", -1.7325, -1.34, -43.3025),
        ("subway_train_trim", -1.58, 1.136, -40.4),
    ]
    for sid, x, y, z in subway:
        add_prop(lines, props, sid, x + dx, y, z + dz, 0.0)
    lines.append("")

    lines.append("# Deathmatch spawns along the platform")
    for z in (-32.0, -23.0, -14.0, -5.0, 8.0, 20.0, 34.0, 48.0):
        x = -0.4 if (int(z) // 3) % 2 == 0 else 1.8
        yaw = 0.0 if z < 10 else 180.0
        lines.append("spawn %.2f 0.05 %.2f %.1f 0.0" % (x, z, yaw))
    lines.append("")
    lines.append("# Team spawns at opposite ends of the platform")
    for x, z, yaw in [(-0.6, -34.0, 0.0), (0.6, -35.0, 0.0),
                      (1.8, -34.0, 0.0), (2.6, -35.0, 0.0)]:
        lines.append("team_spawn %.2f 0.05 %.2f 0 %.1f 0.0" % (x, z, yaw))
    for x, z, yaw in [(-0.6, 54.0, 180.0), (0.6, 55.0, 180.0),
                      (1.8, 54.0, 180.0), (2.6, 55.0, 180.0)]:
        lines.append("team_spawn %.2f 0.05 %.2f 1 %.1f 0.0" % (x, z, yaw))
    lines.append("")
    lines.append("# Bomb sites A (north end) and B (south end)")
    lines.append("bomb_site 0.4 0.03 36.0 A")
    lines.append("bomb_site 1.2 0.03 -16.0 B")
    lines.append("cover 1.0 2.2 57.0 -90.0 -2.0")
    path = os.path.join(MAPS, "subway.map")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    print("wrote", path)


def write_urban_city_map(props):
    lines = []
    lines.append("# Urban City - low-poly downtown street grid")
    lines.append("name urban_city")
    lines.append("dimensions 270.0 18.0 270.0")
    lines.append("")
    lines.append("# Asphalt ground slab and perimeter walls")
    lines.append("block 0.0 -0.75 0.0 270.0 1.5 270.0 1 1 1 0.18 0.19 0.21")
    lines.append("block 0.0 6.0 134.25 270.0 12.0 1.5 1 1 1 0.22 0.24 0.27")
    lines.append("block 0.0 6.0 -134.25 270.0 12.0 1.5 1 1 1 0.22 0.24 0.27")
    lines.append("block 134.25 6.0 0.0 1.5 12.0 270.0 1 1 1 0.22 0.24 0.27")
    lines.append("block -134.25 6.0 0.0 1.5 12.0 270.0 1 1 1 0.22 0.24 0.27")
    lines.append("")
    lines.append("# Low_poly City v2 - 4x4 grid of city blocks with walkable streets")
    add_prop(lines, props, "urban_city", 0.0, 0.02, 0.0, 0.0)
    lines.append("")
    lines.append("# Free-play vehicles (F-series can be upgraded with F)")
    lines.append("vehicle f_ic -5.25 0.02 55.0 90.0")
    lines.append("vehicle sisu_gtp -50.25 0.02 55.0 90.0")
    lines.append("vehicle centauro_2 39.75 0.02 55.0 90.0")
    lines.append("vehicle vespa_150_tap -5.25 0.02 70.0 90.0")
    lines.append("")
    lines.append("# Deathmatch spawns at street intersections and outer roads")
    for x, z, yaw in [
        (-5.25, -5.25, 45.0),
        (-50.25, 39.0, 90.0),
        (39.75, -49.5, 180.0),
        (-50.25, -49.5, 45.0),
        (39.75, -5.25, 90.0),
        (-95.0, -5.25, 0.0),
        (95.0, -5.25, 180.0),
        (-5.25, -95.0, 90.0),
        (-5.25, 88.0, 270.0),
        (-5.25, 39.0, 90.0),
    ]:
        lines.append("spawn %.2f 0.05 %.2f %.1f 0.0" % (x, z, yaw))
    lines.append("")
    lines.append("# Team spawns on the outer roads at opposite ends of the city")
    for z in (-9.0, -7.0, -5.0, -3.0):
        lines.append("team_spawn -95.0 0.05 %.2f 0 0.0 0.0" % z)
    for z in (-9.0, -7.0, -5.0, -3.0):
        lines.append("team_spawn 95.0 0.05 %.2f 1 180.0 0.0" % z)
    lines.append("")
    lines.append("# Bomb sites at diagonal street intersections")
    lines.append("bomb_site 39.75 0.03 39.0 A")
    lines.append("bomb_site -50.25 0.03 -49.5 B")
    lines.append("cover 0.0 33.0 123.0 -90.0 -16.0")
    path = os.path.join(MAPS, "urban_city.map")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    print("wrote", path)

def main():
    props = load_catalog()
    write_barn_map(props)
    write_subway_map(props)
    write_urban_city_map(props)


if __name__ == "__main__":
    main()
