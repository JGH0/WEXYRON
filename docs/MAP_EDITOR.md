# Map Editor

The map editor is a self-contained level builder: open it from the main menu
(`MAP EDITOR`), build with the mouse, and save as many `.map` files as you like.
Saved maps appear in `MAP SELECTION` immediately (the folder is rescanned after
a save).

## Screen layout

```
+---------------------------------------------------------------+
| MAP EDITOR   TEST  NEW  OPEN  SAVE  HELP  EXIT                 |
+----------+----------------------------------------+-----------+
| TOOLS    |                                        | BRUSH     |
| BUILD    |            3D view (mouse aims)        | size/rot  |
| PAINT    |                                        | TEXTURE   |
| ERASE    |                                        | VIEW      |
| PICK     |                                        | MAP STATS |
| SPAWN    |                                        |           |
| UNDO REDO|                                        |           |
+----------+----------------------------------------+-----------+
| controls and hotkeys                                          |
+---------------------------------------------------------------+
```

Every button is clickable. The right-hand inspector changes with the active
tool, so it only shows settings that matter.

## Controls

| Input | Action |
| --- | --- |
| `W A S D` | Fly the camera |
| `Q` / `E` | Down / up |
| `Shift` | Fast camera |
| Right mouse drag | Look around |
| Left mouse | Apply the active tool at the cursor |
| Wheel | Placement distance (when nothing is under the cursor) |
| `Ctrl` + wheel | Cycle textures |
| `B`, `P`, `X`, `I`, `M`, `O` | Build / Paint / Erase / Pick / Spawn / Prop tool |
| `1` - `8` | Choose texture |
| `[` / `]` | Shrink / grow the brush uniformly (0.1 steps under 1 unit) |
| `R` | Reset brush rotation |
| `F5` | Playtest the map from the aimed spot (or the camera) |
| `Up` / `Down` | Placement distance |
| `Ctrl+Z` / `Ctrl+Y` | Undo / redo |
| `Ctrl+S` | Save (current name) |
| `Ctrl+N` / `Ctrl+O` | New map / open an existing map |
| `F1` | Controls reference |
| `Esc` | Leave the editor (asks first if there are unsaved changes) |

While playtesting, `F5` or `Esc` returns to the editor. The camera view is
restored, so you can drop back into the same spot after testing jumps,
movement or field of view.

## Tools

- **Build** — places the current brush on the face under the cursor. The brush
  size (`SIZE X/Y/Z`), yaw and pitch are shown in green while aiming. Pitched
  and rotated blocks are hit on their real faces, so the brush sits on the
  actual surface/tip instead of the larger box around it. Dimensions go down
  to 0.1 units for thin walls and slabs.
- **Paint** — replaces the texture of the aimed block.
- **Erase** — removes the aimed block, or a spawn point / bomb site when no
  block is under the cursor. Each click removes exactly one thing.
- **Pick** — copies the aimed block's size, rotation and texture into the brush.
- **Spawn** — places deathmatch, team A/B spawns or bomb sites A/B.
  Spawn markers are drawn in the world with their colours; `SHOW SPAWNS` (or
  the `SPAWNS` view toggle) hides them without changing the map.
- **Prop** — places a glTF prop model from the catalog
  (`assets/models/props/catalog.txt`). Choose a main type first (`BARN`,
  `CONSTRUCTION`, `FOREST`, `MEDIEVAL`, `ROCKS`). For `ROCKS`, pick the material
  variation (`PLAIN`, `MOSSY`, `SNOWY`, `DESERT`) and then the size/type
  (`SMALL` individual rock or `LARGE` boulder). The list below shows the
  matching models (`PREV` / `NEXT` or `Ctrl` + wheel cycles them); click a row
  to select one. Props use the current yaw rotation, snap to the grid on X/Z,
  and are saved with their collision box. The barn, forest, medieval ruins,
  rocks and construction school packs are placeable; the subway station pieces
  are used by the built-in `subway.map` instead. Static prop collision is used
  by the player, bots, bullets and the editor's erase tool.

## Building maps faster

- Start from **NEW** and keep *STARTER ROOM* on: you get a floor, four walls,
  cover, four deathmatch spawns, two team spawns and two bomb sites.
- Use a large brush (`SIZE` up to 32) for floors and walls, then switch to a
  small one for detail.
- **PICK** copies an existing block, so repeated structures match exactly.
- **UNDO** covers every edit, including new/open map actions; the history keeps
  the last 40 changes.
- The map is only written to disk by **SAVE** (or `Ctrl+S`). The title bar shows
  `*UNSAVED` until then. Saving an existing name asks for nothing extra but the
  Save dialog warns when it will overwrite a file.

## File format

Maps live in `assets/maps/*.map`. The editor writes this text format:

```
name <map_name>
dimensions <width> <height> <depth>

block <x> <y> <z> <sx> <sy> <sz> <texture> <type> <solid> \
      <r> <g> <b> <yaw> <pitch>

prop <model> <x> <y> <z> <yaw> <scale> <solid> <colW> <colH> <colD>
prop_box <propIndex> <cx> <cy> <cz> <sx> <sy> <sz>

spawn <x> <y> <z> <yaw> <pitch>
team_spawn <x> <y> <z> <team> <yaw> <pitch>
bomb_site <x> <y> <z> <A|B>
```

A `prop`'s origin is its bottom-centre in metres (the model files are
normalised that way). `colW`/`colH`/`colD` describe a local collision box
centred on X/Z and resting on Y=0; it is rotated by `yaw` and scaled by
`scale`. `solid 0` creates a decorative prop with no collision (used for some
station shells). Optional `prop_box` lines after a prop replace the default
box with an explicit list of local collision boxes (walls, floor, roof);
enterable models such as the barn and subway cars use this so their doorways
stay open.

The eight stock textures (0-7) are grass, stone, brick, metal, wood, sand, ice
and dirt. They are loaded automatically for every map.
