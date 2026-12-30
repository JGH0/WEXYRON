# Weapon Controls Guide

## Controls
- **Left Mouse Button** - Shoot / slash / throw the current weapon
- **Right Mouse Button** - Scope in with the sniper rifle (hold); heavy attack with melee
- **Mouse Wheel** - Previous / next weapon (zooming with the wheel is gone)
- **1 Key** - Primary slot (shotgun, sniper, RPG, gatling, flamethrower or grenade launcher — only one at a time)
- **2 Key** - Sidearm (pistol / pro pistol; press again to toggle)
- **3 Key** - Melee (equips the carried melee weapon: knife, axe, mace or lunge mine)
- **4 Key** - Grenade slot (cycles through the grenade types you carry: HE, flashbang, AP mine, smoke)
- **5 Key** - Second carried grenade type (same cycling list)
- **R Key** - Reload the held firearm (it also reloads automatically when the magazine is empty). The pump shotgun loads shell by shell; firing interrupts the reload and keeps the shells already inserted. Switching weapons cancels a reload instead of resuming it later.
- **B Key** - Buy menu (buy phase in Bomb Defusal; free items in other modes)
- **G Key** - Toggle between Grenade and Flashbang
- **I Key** - Inspect the held weapon (animation; cancelled by firing)
- **Left Shift** - Sprint (hold, standing only)
- **Left Ctrl** - Sneak / crouch (hold)
- **C** - Lie down / get up (crawl while prone; toggle or hold via settings)
- **E** - Plant / defuse the bomb

Every shooting, scoping, weapon-slot, buy-menu, movement and stance binding above
can be changed in **Settings → Controls**.

## Bomb Defusal Economy
- A round starts with a **freeze period** (server `gameplay.freezeTime`, default
  **10 s**; single-player also uses 10 s). Movement, jumping and shooting are
  blocked.
- After the freeze, the buy menu stays available for **20 more seconds** as
  long as the player has not moved. Moving ends the buy window for that round,
  and the window also expires after the 20 seconds.
- Shooting stays disabled while the buy window is open; move to leave the buy
  phase and enable your weapons.
- **Survive and keep your gear.** If you are alive when the round ends, the
  primary, sidearm, grenades, armor, defuse kit, ammo type and attachments all
  come back next round with full magazines.
- **Die and lose the loadout.** A player who dies during the round starts the
  next one with only the pistol and knife. Money and the loss bonus are kept,
  so the loss penalty is the gear, not the bank. Purchased ammo and upgrades are
  lost with the gear.
- The very first round of a match hands out one HE grenade and one flashbang.
- A round win keeps the money you have; kills pay **$100**. Winning a round pays
  **$1500**; losing pays an escalating loss bonus (**$700**, then **+$250** per
  consecutive loss, up to **$1700**).
- Prices: kevlar **$650**, defuse kit **$400**, pump shotgun **$1500**, sniper
  **$4750**, pro pistol **$800**, HE grenade **$300**, flashbang **$200**, battle
  axe **$600**, mace **$800**, lunge mine **$1000**, RPG **$5000**, gatling gun
  **$8000**, AP mine **$4000**, smoke grenade **$300**. The starter pistol and
  knife are free.
- Ammunition is purchased **per weapon** in its right-click upgrade panel, in a
  separate AMMUNITION block. Pistols and the sniper share FMJ (free), AP
  **$300**, JHP **$350**, Frangible **$250**, Rubber **$150**, Subsonic
  **$300** and Incendiary **$450**; the sniper also loads APHE **$900** (Bomb
  Defusal only), APCR **$800** and Sabot **$500**. Shotguns share those rounds
  plus Shrapnel **$400** and Sabot. The gatling uses AP/APCR and the
  anti-personnel rounds. The RPG uses warheads: HE (free, default), HEAT
  **$600** and Tandem **$900**.
- **Drum magazines** double a pistol or rifle magazine (**$700**) and are
  mutually exclusive with the extended magazine. A bigger magazine is slower to
  swap: extended magazines take a little longer and drums the longest.
- The viewmodel shows the fitted magazine (standard box, extended box or drum,
  a shotgun tube, or the gatling's ammo box) with a coloured band that matches
  the loaded round, the same colour swatch shown in the HUD. Pressing **R** (or
  firing the magazine empty) tilts the gun, drops the old magazine and seats a
  fresh one; the HUD bar tracks the swap.
- The buy screen uses a Counter-Strike-style grid: GEAR, PRIMARY, SIDEARM, MELEE
  and GRENADES columns are visible over the live 3D scene, so teammates stay
  visible during the buy phase. Weapon tiles show a 3D model preview. Only one
  primary and one melee weapon are carried at a time — buying another replaces
  the current one, and key 1 / key 3 equip what you carry. Both sidearms are
  kept: key 2 toggles between the starter pistol and the bought pro pistol. The
  knife row re-equips the default knife for free.
- Ammo is refilled at the start of every round, and the infinite-ammo setting
  is disabled in the economic mode.
- **Right-click** a weapon row to open its upgrade panel (extended magazine,
  drum magazine, recoil control, laser sight, scope/stock or the sniper's
  thermal scope), with the weapon's ammunition list below it. **Delete** sells
  the hovered item for a full refund. Upgrades and ammo are bought from the same
  money pool and are kept while the weapon is kept.
- **Wall bangs:** bullets can penetrate cover. Penetration depends on the wall
  material (wood/sand/dirt are easy, brick/stone are hard, metal is nearly
  impenetrable), the impact angle (thickness along the ray and a grazing
  penalty) and the ammunition (AP/APHE punch through, JHP is poor; sniper
  rounds carry the most power, shotgun pellets the least). Each wall costs
  penetration power and reduces the damage of the round that comes out.
- Deathmatch, Team Deathmatch and every other mode show the same menu with every
  item free.

## Weapon Types
1. **Pistol** - Fast firing, accurate, 150 u/s bullets, 15-round magazine
2. **Pro Pistol** - Bought sidearm (**$800**) with the same bullets, damage and
   150 u/s speed as the pistol. Semi-automatic: holding the trigger fires
   nothing, each click fires one shot, and rapid clicking fires as fast as you
   can click.
3. **Pump Shotgun** - 5 pellets per shot, 110 u/s, wide spread, 8-shell tube
4. **Sniper Rifle** - Bolt action, 400 u/s, 100 body damage, 5-round magazine;
   hold right mouse to look through the scope (mouse sensitivity is reduced
   while scoped). Switching to it racks the bolt first, and every shot must be
   cycled before the next round can fire. The **Thermal Scope** upgrade renders
   the map in true luminance-only grayscale. Bodies keep their normal shape and
   animation but glow white; the glow fades with the wall thickness in front of
   them and is completely blocked after about 0.5 m of cover.
5. **Knife** - Plain melee starter weapon. Left mouse slashes (55 damage,
   short reach); right mouse performs a slower stab (90 damage, slightly longer
   reach). Bots and remote bodies use the same hit box.
6. **Battle Axe** - Bought melee weapon. A stick with an axe blade; light swing
   70 damage, heavy overhead 100 damage, slower than the knife.
7. **Mace** - Bought melee weapon. Light swing 65 damage, heavy 95 damage.
8. **Lunge Mine** - Bought melee weapon, **one use**. Detonates forwards in a
   short cone for 110 damage, hurts the user a little (20) and then the player
   falls back to the knife.
9. **Grenade** - Time-fused thrown explosive (4.5 s fuse). It bounces off
   walls and slides along the floor before detonating; how far it slides
   depends on the floor material (sand/grass stop it, ice is slippery).
10. **Flashbang** - Tactical flash (4 second lifetime)
11. **RPG** - Rocket launcher; one rocket per magazine, three spare rockets.
    Loads HE (default), HEAT (armour-focused) or Tandem (best penetration)
    warheads. Restricted to Deathmatch / Team Deathmatch.
12. **Gatling Gun** - Spins up before firing and then streams rounds from a
    100-round belt. Restricted to Deathmatch / Team Deathmatch.
13. **AP Mine** - Anti-personnel mine thrown in the grenade slot; arms after a
    short delay and detonates when an enemy steps close.
14. **Smoke Grenade** - Thrown in the grenade slot; pops into a large volumetric
    smoke screen that blocks vision for about 18 seconds. Bullets fired through
    the cloud punch temporary tunnels that close again after a moment, and an
    explosion next to a cloud shoves the smoke outward.
15. **Grenade Launcher** - Bought primary weapon (**$3000**) with a 4-shell
    cylinder. Its selectable shells are **STANDARD** (time-fused HE), **EMP**
    (stuns/disables in a pulse), **IMPACT** (detonates on contact), **SMOKE**
    (vision-blocking cloud) and **GAS** (lingering toxic cloud). Timed shells
    bounce off walls and slide on the floor (with material-based friction)
    before detonating. Its firing sound is a hollow "plum" thump.

## How to Test
1. Run `./run.sh`
2. Select "Play Game" from the menu
3. Use the mouse wheel or number keys 1-5 to switch weapons (1 primary,
   2 sidearm, 3 knife, 4 grenade, 5 flashbang)
4. Use LEFT MOUSE to shoot / swing / throw
5. Hold RIGHT MOUSE while holding the sniper (in the primary slot) to scope,
   or to stab while holding the knife
6. Press G to toggle between Grenade/Flashbang
7. Press B to open the buy menu (during the freeze and the 20 s post-freeze
   grace in Bomb Defusal; free items in the other modes). Right-click a weapon
   for its upgrade panel and per-weapon ammunition list; DELETE sells the
   hovered item.
8. Press R to reload; an empty magazine reloads automatically.
9. Hold LEFT SHIFT to sprint, LEFT CTRL to sneak, and press C to lie down

## Notes
- Bullet hits are detected with swept (continuous) collision, so the high
  velocities do not make shots tunnel through players.
- Smoke screens are purely visual: bullets pass through them but leave a short
  lived hole along their path, and explosions push the cloud away.
- The sniper's headshot multiplier is 2x (200 damage, accepted by the server
  up to 160); a body shot deals 100 and is already lethal.
