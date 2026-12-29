# Third-Party Asset Attribution

## Ghost Lady v2 (Undead wave-10 boss)

- Asset: **Ghost Lady v2**
- Author / creator: **Loves_Art** — https://sketchfab.com/Loves_Art
- Source: https://sketchfab.com/3d-models/ghost-lady-v2-a453a33fb311400d9dda4b113d59b7bc
- License: **Creative Commons Attribution 4.0 International (CC BY 4.0)**
  — http://creativecommons.org/licenses/by/4.0/
- Project file: `assets/models/undead_ghost_lady.glb`
- Modifications: preserved the original cloth and hair skeleton and animation
  clips (so clothing simulations do not clip through the body), split the
  clothing mesh into 23 localized draw parts (each skinned with at most 192
  bones) plus separate body/hair/face parts, filtered animation tracks to the
  runtime-used nodes, removed static tracks and unused morph targets /
  unreferenced data, shared duplicate animation time accessors, removed the
  unused `Pratfall` and `GetUp` clips, and added a synthetic `CrawlAttack` clip
  derived from the Crawl loop with a low forward lunge. Full cloth/hair
  keyframes are preserved so the simulation stays crisp and does not clip
  through the body. Textures, materials, model likeness and the remaining
  original animation names/clips were preserved.
- Optimization script: `tools/optimize_ghost_lady.py`

The original model is also embedded with its Sketchfab attribution metadata
in the glTF `asset.extras` (author, title, source URL and CC-BY-4.0 license).

## Phil the Stick — Stickbug (Animated) PSX Analog Creature

- Asset: **Stickbug (Animated) - PSX Analog Creature**
- Creator: **RunBun Studios** — https://sketchfab.com/RunBunStudios
- Source: https://sketchfab.com/3d-models/stickbug-animated-psx-analog-creature-cb914b8577e14dfcb78fe25ea9168bdf
- License: **Creative Commons Attribution 4.0 International (CC BY 4.0)**
  — http://creativecommons.org/licenses/by/4.0/
- Project file: `assets/models/undead_phil_the_stick.glb`
- Modifications: normalized animation clip names (removed the
  `Creature_Rig|` prefix), set texture filtering to nearest/point for the
  intended PSX look, normalized the root scale to the project's 1.8 m bind
  height, and detached the skinned mesh node to an identity scene root so it
  renders upright in the runtime. Geometry, rig, textures and animation data
  were preserved.
- Optimization script: `tools/optimize_phil_stick.py`

## Placeable prop packs

The extracted props live under `assets/models/props/` and were split from the
source collections in `tmp/` with `tools/extract_props.py`. Models are
normalised (bottom-centre origin, metres), stripped of unused texture channels
and optionally decimated with `tools/decimate_props.py`. Each retains the
original author attribution in its glTF `asset.extras`.

- **Barn Day1 3December2022challenge** — author **buresin.eduard** —
  https://sketchfab.com/3d-models/barn-day1-3december2022challenge-3e5914d846d84d1995e8d73575fbf615
  — CC BY 4.0 — used as `assets/models/props/barn/barn.glb` and in
  `assets/maps/barn_in_the_woods.map`.
- **Various Forest Assets Pack** — author **dariiiii** —
  https://sketchfab.com/3d-models/various-forest-assets-pack-cf138b8eb2d340cda643ed59f824989c
  — CC BY 4.0 — split into `assets/models/props/forest/*.glb`.
- **Medieval Wall of Bricks Assets** — author **nathan.arditti** —
  https://sketchfab.com/3d-models/medieval-wall-of-bricks-assets-3ca0a433138c4c4299da7a2b03eecc28
  — CC BY 4.0 — split into `assets/models/props/medieval/*.glb`.
- **Stylised Rocks Asset Pack** — author **Bl4ckGh0st** —
  https://sketchfab.com/3d-models/stylised-rocks-asset-pack-d17f102674e84593831f80bc4a451d4d
  — CC BY 4.0 — split into `assets/models/props/rocks/*.glb`.
- **Construction School** — author **Stasgunko** —
  https://sketchfab.com/3d-models/construction-school-eb4b7a91e0ad4106a2fe787ac74b0598
  — CC BY 4.0 — used as
  `assets/models/props/construction/construction_school.glb`.
- **Abandoned Metro Station - Backrooms Subway** — author **syedabbas0815** —
  https://sketchfab.com/3d-models/abandoned-metro-station-backrooms-subway-e2967505d53e4fd8b6c8c4b2dd8a0dc3
  — CC BY 4.0 — split into `assets/models/props/subway/*.glb` and composed
  into `assets/maps/subway.map`.
- **F-series light vehicles (V1)** — author **EddyNL** —
  https://sketchfab.com/EddyNL —
  https://sketchfab.com/3d-models/f-series-light-vehicles-v1-acc5ab0ec0a946faba7d9cd364302f4e
  — CC BY 4.0 — split into the three drivable free-play variants
  `assets/models/vehicles/f_ic.glb`, `f_uc.glb` and `f_at.glb`.
- **SISU GTP 4x4 Armored Vehicle** — author **tamminen** —
  https://sketchfab.com/tamminen —
  https://sketchfab.com/3d-models/sisu-gtp-4x4-armored-vehicle-ed875358ba4d458d9761ada7821497b7
  — CC BY 4.0 — used as `assets/models/vehicles/sisu_gtp.glb`.
- **Centauro 2 (P) tank destroyer** — author **Jeyhun1985** —
  https://sketchfab.com/Jeyhun1985 —
  https://sketchfab.com/3d-models/centauro-2-p-tank-destroyer-857b84ed2efa4287a17f7fac0c83722f
  — CC BY 4.0 — used as `assets/models/vehicles/centauro_2.glb`; the
  tank-style cockpit interior `assets/models/vehicles/centauro_interior.glb`
  was created for WEXYRON.
- **Vespa 150 TAP** — author **JackofSpades261** —
  https://sketchfab.com/JackofSpades261 —
  https://sketchfab.com/3d-models/vespa-150-tap-fbff6299bcbc4406b1f24a0e6215824a
  — CC BY 4.0 — used as `assets/models/vehicles/vespa_150_tap.glb`; the
  scooter, wheels and mounted M20 rifle were split into pivot-able nodes for
  WEXYRON.
- **Low_poly City v2** — author **Riyan Afridi** —
  https://sketchfab.com/Riyan.Afridi —
  https://sketchfab.com/3d-models/low-poly-city-v2-9c06dab22dfa4292b5d6390a5148dda4
  — CC BY 4.0 — used as `assets/models/props/urban_city/urban_city.glb` and
  composed into `assets/maps/urban_city.map`. The model was scaled to game
  scale, its stacked road/sidewalk layers were flattened to a near-level
  ground plane, and its texture was taken from the higher-resolution
  `low_poly_city_v2.1.glb` variant.
