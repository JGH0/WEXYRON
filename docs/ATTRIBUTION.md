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
