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
  `CONSTRUCTION`, `FOREST`, `MEDIEVAL`, `ROCKS`, `URBAN`). For `ROCKS`, pick the
  material variation (`PLAIN`, `MOSSY`, `SNOWY`, `DESERT`) and then the
  size/type (`SMALL` individual rock or `LARGE` boulder). The list below shows
  the matching models (`PREV` / `NEXT` or `Ctrl` + wheel cycles them); click a
  row to select one. Props use the current yaw rotation, snap to the grid on
  X/Z, and are saved with their collision box. The barn, forest, medieval
  ruins, rocks, construction school and urban city packs are placeable; the
  subway station pieces are used by the built-in `subway.map` instead. Static
  prop collision is used by the player, bots, bullets and the editor's erase
  tool.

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
vehicle <f_ic|f_uc|f_at|sisu_gtp|centauro_2|vespa_150_tap> <x> <y> <z> <yaw>
```

A `prop`'s origin is its bottom-centre in metres (the model files are
normalised that way). `colW`/`colH`/`colD` describe a local collision box
centred on X/Z and resting on Y=0; it is rotated by `yaw` and scaled by
`scale`. `solid 0` creates a decorative prop with no collision (used for some
station shells). Optional `prop_box` lines after a prop replace the default
box with an explicit list of local collision boxes (walls, floor, roof);
enterable models such as the barn and subway cars use this so their doorways
stay open; the urban city model uses footprints derived from its walls so its
streets, open yards and the gaps between buildings stay walkable.

The eight stock textures (0-7) are grass, stone, brick, metal, wood, sand, ice
and dirt. They are loaded automatically for every map.

`vehicle` lines spawn drivable vehicles in **free play** matches (offline).
They use the models in `assets/models/vehicles/`. On foot, press `E` near a
vehicle to enter it; `Q` cycles through every seat in the vehicle and `E`
exits. The driver uses `WASD` + `Space`; the gunner aims with the mouse and
fires with left mouse button. The F-series vehicle has three variations
(`F-IC` → `F-UC` → `F-AT`); press `F` near or inside it in free play to
upgrade to the next variant. `assets/maps/urban_city.map` places one example
of each base vehicle.

Seat layouts:
- `F-IC`/`F-UC`: driver, gunner and two passengers.
- `F-AT`: driver, gunner, commander and two passengers.
- `Sisu GTP`: driver and three passengers; it is an unarmed armoured
  transport with no gunner or vehicle weapon.
- `Centauro 2 (P)`: driver, gunner and commander.
- `Vespa 150 TAP`: driver only; the driver can steer and fire the mounted
  anti-tank rifle at the same time. The rifle is fixed forward, so the driver
  aims by steering the scooter rather than turning the view. It kicks the
  camera up, shoves the scooter backwards and visibly recoils when fired.
  On foot near the Vespa press `F` to detach the M20 rifle and place it on the
  ground as a stationary weapon; press `E` near the deployed rifle to use it
  (mouse aim, LMB fire, `1`/`2` or mouse wheel for AP/HEAT, `E` to leave).

The `F-AT` and `Centauro` have an extra commander machine gun in front of the
cupola. In the commander seat press `C` to open or close the cupola: while
closed the commander stays buttoned up; while open the commander can aim and
fire the MG with the mouse and left mouse button. The commander MG is tied to
the turret orientation and can only traverse 60 degrees to either side of the
turret's forward direction; the HUD shows when the target is outside its
swivel. Passengers in the F-series and Sisu can shoot their sidearm or throw
grenades out of the side of the vehicle (`2` sidearm, `4`/`5` grenades, or
mouse wheel; `R` reloads). In single-player free play you can also use
`/vehicle spawn <f_ic|f_uc|f_at|sisu_gtp|centauro_2|vespa_150_tap>` to place a vehicle in front
of the player and `/vehicle despawn [name]` (omit `name` to remove all) to
remove them.

The F-series and Centauro gunner seats use a sniper-style gunner sight. Aim
with the mouse, fire with the left mouse button, and switch the loaded gun
round with `1`-`4` or the mouse wheel; the selected round and its penetration
class are shown on the HUD and inside the sight. Shells fire from the physical
barrel muzzle (which turns with the turret), so the shot origin has barrel
parallax relative to the gunner's optics.

Vehicles use armour zones (front/side/rear/top) and destructible modules:
engine, transmission, left/right tracks, driver, gun breech, turret ring,
ammo rack, fuel tank and optics. Their state is shown in the vehicle HUD.
Ordinary FMJ rounds bounce off vehicle armour; armour-piercing rounds (AP,
APHE, APCR, SABOT, HEAT, TANDEM) are required to penetrate. Enemy bots load
AP rounds when engaging a vehicle. Vehicle gun rounds also behave according to
the loaded ammunition: kinetic penetrators (`APFSDS`, `APCR`, `SABOT`) fly as
solid shot and do not explode on impact, while explosive rounds (`HE`, `HEAT`,
`APHE`) detonate on impact. Destroying an ammo rack starts a short cook-off
countdown, a burning fuel tank damages the crew, and destroyed modules disable
the corresponding vehicle systems. The driver can look around relative to the
hull with the mouse.

Vehicle hulls are solid for the on-foot player (you cannot walk through a
parked or moving vehicle). Driving a moving vehicle over an enemy or bot
crushes it for speed-scaled damage.

In multiplayer the dedicated server relays vehicle snapshots between clients
on the same map: movement/steering, turret and commander-MG aim, cupola/rifle
state, ammunition selection, module/crew damage, destroyed wrecks and vehicle
occupancy all synchronize. Other clients see a vehicle move and cannot enter
it while another player is using it; the latest state is cached for late
joiners. Vehicle shots use the normal relayed projectile system, and hits on
vehicles are broadcast so every client applies the same armour/module damage.
