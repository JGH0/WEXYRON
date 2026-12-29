## Todos and plans for stuff to create

### New weapon concepts:
Flamethrower — implemented as a buyable primary: continuous pressurized fuel
jet with drag (linear + quadratic), thermal buoyancy, turbulence and expansion;
swept body/cover collision; direct flame damage + burn DoT; burning fuel pools
on floors as lingering ground fire; procedural glTF viewmodel/buy thumbnail and
jet sound. Tuning lives in src/game/flamethrower.hpp.
More ammo types to buy for the weapons such as: 
  | Type                                     | Penetration              | Damage vs. Unarmored | Damage vs. Armored | Notes                                                                                                                       |
  | ---------------------------------------- | ------------------------ | -------------------- | ------------------ | --------------------------------------------------------------------------------------------------------------------------- |
  | **FMJ** (Full Metal Jacket)              | Medium                   | Medium               | Medium             | Default/balanced round. Baseline ammunition for all classes.                                                                |
  | **AP** (Armor Piercing)                  | High                     | Low                  | High               | Clean through-hole, minimal spalling. Passes straight through soft targets, dealing reduced damage.                         |
  | **HE** (High Explosive)                  | None                     | Very High            | Very Low           | AoE splash damage, no penetration.                                                                                          |
  | **Shrapnel**                             | Low                      | High                 | Low                | Fragmentation cone, light penetration.                                                                                      |
  | **APHE** (Armor Piercing High Explosive) | High                     | High                 | High               | Marksman-exclusive. Combines good penetration with strong post-penetration damage.                                          |
  | **JHP** (Jacketed Hollow Point)          | None                     | Very High            | Very Low           | Expands on impact — devastating against unarmored targets, useless against armor. Excellent against light classes.          |
  | **Frangible**                            | None (shatters on armor) | High                 | Near Zero          | Anti-personnel round. Shatters on impact with armor. Useless against Juggernaut.                                            |
  | **Bean-Bag / Rubber**                    | None                     | None (non-lethal)    | None               | Heavy stagger/suppression. Ties into the weapon-control accuracy-loss system — knocks enemy weapon control without killing. |
  | **APCR** / Tungsten Core                 | Very High                | Very Low             | Very High          | Premium shop round. Overpenetrates soft targets, shreds Juggernaut armor. Expensive/limited count.                          |
  | **Sabot** / Flechette                    | Very High                | Low                  | High               | Very high velocity, high penetration, low mass damage. Shotgun/special variant. Tight spread, armor-focused.                |
  | **Subsonic**                             | Low                      | Medium               | Low                | Reduced report, no tracer, lower velocity and range. Stealth rounds for Recon. Damage falloff at range.                     |
  | **Incendiary** / Tracer                  | Medium                   | Medium + Minor DoT   | Low + Minor DoT    | Damage-over-time effect. Tracer variant reveals shooter position. Good for suppression.                                     |

Implemented rounds: FMJ, AP, JHP, APHE, HE/HEAT/Tandem (RPG), Shrapnel,
Frangible, Rubber, APCR, Sabot, Subsonic and Incendiary, all buyable per weapon.
Their damage/penetration/wall/speed/spread/suppression profiles are live, and
the fragmentation cone (on body and cover impacts), incendiary damage-over-time,
tracer reveal markers and range damage falloff are simulated in gameplay.


Based on you loadout, how much armor how big your weapons are will restirict your movement: you will jump lower and run slower
Certain gamemodes can regist certain weapons (e.g. RPG will be restricted in some compadative mode for balancing)

### New gamemodes:
Undead mode,
  single player and co-op you start with a pistol and a knife only with limited ammo and you try to survive rounds.
  Undead elementations give you money and you can buy/order stuff which gets delivered via a Plane cargo drop with drag shoot.
  New gamemechanics:
    New models for different types of Undead (also bosses)
    Weapons are pickupable and dropable as well as ammonition
    Preetier shop menu
  Status: implemented — selectable UNDEAD mode with wave survival, starter
  pistol + knife loadout, paid eliminations and wave clear rewards, 19 undead
  types including bosses (scaled by wave), geometry-aware chase + special AI,
  and a cargo-plane supply shop where purchases land as parachute crates with
  linear-drag physics and must be opened on the ground with E before granting
  the item. The inventory holds one primary, one sidearm, one melee weapon and
  at most two distinct grenade types; replacing a full slot drops the previous
  weapon as a pickup instead of duplicating it. Co-op / network sync is live
  (the lowest-id human hosts waves/enemies and streams snapshots through the
  server; peers send hits back and resolve shared enemy projectiles/hazards).
  Every undead archetype has a bespoke baked glTF model, dedicated synthesized
  undead voices / boss roars / specials / cargo-plane and pickup audio, dropped
  ammo pickups from kills and weapon drops (E to collect), and a full supply
  shop UI with dispatch manifest, inbound crate progress, selected-order detail
  card and pending-order states.
Role based modes:
  All pvp modes will have the option so that the player can chose a role they want to have (simular to valorant with there agents but very different)
  Status: the baseline is implemented — a timed pre-round class board, one unique
  class per player per team, bots filling after the humans, and simple passives
  (money / armour / health / free gear / default ammo) driven by the data table in
  src/game/roles.hpp. Toggle it with the "CLASS SELECT" gameplay setting; individual
  classes can be switched on/off in SETTINGS > ROLES. In non-round modes (deathmatch /
  team deathmatch) the class can be changed mid-match with the CHANGE ROLE key; in
  bomb defusal the switch is allowed during the buy phase. Each class has a
  signature-ability entry on its own SETTINGS > CONTROLS > AGENT ABILITIES tab
  (scout drone, airstrike, ...), ready for the abilities below.
  Status: the signature abilities and role-shop baseline are implemented —
  every class has a rebindable primary ability key in SETTINGS > CONTROLS >
  AGENT ABILITIES plus a global rebindable SECONDARY ABILITY key (Q default)
  for classes with a second active ability, and a CLASS column in the buy menu
  with role-specific shop items and discounts (server-validated and synced in
  EconomyStatePacket). The Drone Operator's primary key (E default) opens a
  handheld drone remote selector for Scout / Kamikaze / EMP FPV drones; the
  standard vehicle/pickup/use interact key is now F default.
  Implemented: airstrike + heavy airstrike, periscope, breach rush, bulwark,
  buildable walls + mounted emplacement, heal station / medkit upgrade /
  revive stim, motion sensor + recon marking + target designator, breach and
  shaped charges, steered FPV scout / kamikaze / EMP drones (network-synced,
  destructible by gunfire, audible rotor hum), grenade aim arc + launcher,
  trip mines + decoys + extra traps, steady aim + APHE rounds, and the
  Assaulter magazine / reserve, Engineer defuse kit, Juggernaut discounts
  and Marksman reload passives. Remaining polish: richer gadget visuals,
  enemy-team trap interaction (EMP/disarm), downed-teammate revive flow and
  co-op network replication of local gadgets.
  Potencial Roles:
    Radio operator:
      Has a radio and can call a air strike and call for supply grates
      Can buy in the shop a stronge air strike in the next round
    Sniper:
      has a periscope with wich he can scout from behind cover
      can mount his rifle to have less recoil and stabler waepon control (we will inplement simular weapon control as in enlisted where when you are hit or a explosion happend near you that you are not accurate and while/after sprinting)
      Can buy a thermal scope upgrade in the shop for all sniper class weapons
    Assaulter:
      Has a extended magazine on all non oneshot weapons (magazine capacity, reload times, viewmodel mags implemented globally; role-specific pricing still todo)
      Can buy a drumb mag magazine for all pistols and rifels (drum mag exists for pistols/rifles; role-specific pricing still todo)
      Carries More ammo that other classes
    Jugernaut:
      Spawns with default armor
      Can buy the class unique Jugernaut armor heavaly discounted
      Can buy the Gatling gun heavaly discounted
      Is larger and has more stamina (in therory more but he has more weight so overall he will be slower/faster exausted)
      Losses less weapon control when shoot at or explosion next to it
    Enginier:
      Can build walls
      Can place mounted 50cal maschine guns on a swivel (need to buy in the shop first)
      Allways has a defuse kit (in bomb mode)
    Medic
      Passive: Carries a medkit that can heal teammates (or self at reduced rate). Nearby downed allies bleed out slower.
      Unique ability: Can throw a healing grenade / deploy a small AoE heal station with limited charges.
      Shop: Buy a "Revive Stim" — instantly revives one downed teammate per round. Upgrade medkit to heal more / faster.
      rade-off: Weaker primary weapons or smaller ammo pool so they rely on teamplay.
    Recon
      Passive: Enemies he damages are "marked" (outlined through walls for the team) for a few seconds.
      Unique ability: Throwable motion sensor / drone that pings enemies in a small radius.
      Shop: Buy a "Target Designator" — marks a position, and the next airstrike (radio operator) or teammate artillery gets increased accuracy/radius there.
      Trade-off: Low damage output, utility-focused.
    Breacher
      Passive: Takes reduced damage from own explosives. Can place breaching charges on walls (opens holes in buildable walls / destructible cover).
      Unique ability: Throwable satchel / C4 with remote detonation.
       Shop: Buy extra charges, or a "Shaped Charge" that destroys Engineer walls instantly.
      Trade-off: Slow, no long-range options.
    Drone Operator
      Passive: Deploys a small recon drone (short range, easily shot down) — similar to Sniper periscope but mobile.
      Unique ability: Can spot for airstrikes more accurately than Radio Operator (reduces friendly-fire risk / tightens strike radius).
      Shop: Buy a one-way "kamikaze drone" or an EMP drone that disables enemy gadgets (mounted 50cal, sensors, drones) for a few seconds.
      Trade-off: Very vulnerable while operating the drone (character is stationary/defenseless).
    Grenadier
      Passive: Carries extra grenades; reduced self-damage from explosives.
      Unique ability: Lobbed grenades have a trajectory indicator (arcing aim line).
      Shop: Buy a grenade launcher attachment or smoke/flash variants.
    Saboteur
      Passive: Places traps (tripwire, bear trap, proximity mine) — limited count.
      Unique ability: Can disarm enemy traps faster; sees enemy traps highlighted at close range.
      Shop: Buy extra traps or a "decoy" that mimics footsteps/gunfire to bait enemies.
      Trade-off: Poor direct engagement, relies on setup.
    Marksman:
      Faster reload
      default bullets type is Armor piercing
      Can buy APHE rounds

### Graphics/Physics changes
the physics engine will be improved and will in a later state support following features:
Light calculation/shining objects
transperancy of menus and walls (glass)
granades will no longer be requiret to be inpact fuse but we also can make time fuse granades that bounce of walls
armor penetration through walls and body armor (based on element of wall angle velocity of round) they can ricochet
  with that a ffa gamemode can be added with armored wehicles and light tanks
granades (and explosions in general) have realistic fragmentation, no longer just a cube that symbolises the demage but randmo sharpnel that fly with the
