/**
 * @file weapon_defs.hpp
 * @brief Small weapon metadata table used by loadout weight and mode rules
 *
 * This is the first slice of a data-driven weapon table. The firing behaviour
 * still lives in the Weapon classes; this table owns the data every system
 * needs to agree on: display name, carried weight, available upgrades, and
 * which modes may use the weapon or ammo.
 *
 * Keeping this in one place means the next weapon only needs a row here plus
 * its firing class, instead of another hardcoded weight/mode check in the
 * movement, buy menu and server code.
 */

#ifndef WEAPON_DEFS_HPP
#define WEAPON_DEFS_HPP

#include <algorithm>
#include <cstdint>
#include "ammo.hpp"
#include "economy.hpp"
#include "flamethrower.hpp"

namespace weapon_defs {

/// One bit per Game::GameMode value.
constexpr uint8_t kDeathmatch = 1u << 0;
constexpr uint8_t kTeamVsTeam = 1u << 1;
constexpr uint8_t kBombDefusal = 1u << 2;
constexpr uint8_t kUndead = 1u << 3;
constexpr uint8_t kAllModes = kDeathmatch | kTeamVsTeam | kBombDefusal | kUndead;
/// Non-bomb / non-competitive-restricted modes (undead has the full arsenal).
constexpr uint8_t kCasualModes = kDeathmatch | kTeamVsTeam | kUndead;

/// Weapon ids match Game::WeaponType / systems/weapon.hpp.
constexpr int kWeaponCount = 17;

/// Buyable weapon upgrades. Stored as a bitmask per carried weapon.
enum Upgrade : uint16_t {
    UPG_NONE = 0,
    UPG_EXTENDED_MAG = 1u << 0, ///< +50% ammunition capacity
    UPG_RECOIL = 1u << 1,       ///< 20% faster follow-up shots
    UPG_LASER = 1u << 2,        ///< tighter spread (shotgun / gatling)
    UPG_SCOPE = 1u << 3,        ///< scope / stock: less visual kick per shot
    UPG_THERMAL_SCOPE = 1u << 4,///< sniper thermal vision while scoped
    UPG_DRUM_MAG = 1u << 5,     ///< +100% capacity (pistols / rifles)
    // ── Riot shield upgrades ────────────────────────────────────────────────
    UPG_SHIELD_WINDOW = 1u << 6,  ///< bullet-resistant viewport (15 hits / 1 AP)
    UPG_SHIELD_FLASH  = 1u << 7,  ///< right-click flashes instead of bashing
    UPG_SHIELD_SIDEARM = 1u << 8, ///< left-click fires the sidearm (bash if empty)
    UPG_SHIELD_SPIKES = 1u << 9   ///< shield bash deals 50 instead of 15
};

/// Shield window durability (normal rounds); an AP-style round breaks it in 1.
constexpr int kShieldWindowMaxHits = 15;

/// True for rounds that punch straight through the shield window.
inline bool breaksShieldWindow(int ammoType) {
    return ammoType == ammo::AP || ammoType == ammo::APHE ||
           ammoType == ammo::APCR || ammoType == ammo::SABOT;
}

struct Def {
    const char* name;
    float weight;      ///< carried weight in kilograms-ish game units
    uint8_t modes;     ///< game-mode bits where the weapon is available
};

/// Weapon table. Keep this in the same order as Game::WeaponType.
inline const Def& def(int weaponId) {
    static constexpr Def kDefs[kWeaponCount] = {
        {"PISTOL",      1.0f, kAllModes},
        {"SHOTGUN",     4.0f, kAllModes},
        {"SNIPER",      5.0f, kAllModes},
        {"GRENADE",     0.5f, kAllModes},
        {"FLASHBANG",   0.3f, kAllModes},
        {"KNIFE",       0.8f, kAllModes},
        {"BATTLE AXE",  2.5f, kAllModes},
        {"MACE",        2.8f, kAllModes},
        {"LUNGE MINE",  1.5f, kAllModes},
        {"PRO PISTOL",  1.0f, kAllModes},
        {"RPG",         6.0f, kCasualModes},   ///< competitive mode restriction
        {"GATLING GUN", 7.0f, kCasualModes},   ///< competitive mode restriction
        {"AP MINE",     0.6f, kAllModes},
        {"SMOKE GRENADE", 0.4f, kAllModes},
        {"FLAMETHROWER", 7.5f, kAllModes},      ///< continuous fuel jet + ground fire
        {"SHIELD",      4.5f, kAllModes},       ///< riot shield (melee slot)
        {"GRENADE LAUNCHER", 5.5f, kAllModes},  ///< primary: impact/timed grenades
    };
    return kDefs[(weaponId >= 0 && weaponId < kWeaponCount) ? weaponId : 0];
}

inline bool allowedInMode(int weaponId, int gameMode) {
    if (gameMode < 0 || gameMode > 3) return true;
    return (def(weaponId).modes & (1u << gameMode)) != 0;
}

/// APHE is the premium competitive round. Other ammo is available everywhere
/// until a mode explicitly restricts it.
inline bool ammoAllowedInMode(int ammoType, int gameMode) {
    if (!ammo::valid(ammoType)) return false;
    if (ammoType == ammo::APHE) return gameMode == 2; // Bomb Defusal only
    return true;
}

/// Magazine size of a firearm. Melee weapons and throwables return 0 and keep
/// the old "one ammo count" behaviour.
inline int magazineSize(int weaponId) {
    switch (weaponId) {
        case 0:  case 9:  return 15;   // pistols
        case 1:           return 8;    // pump shotgun
        case 2:           return 5;    // sniper rifle
        case 10:          return 1;    // RPG
        case 11:          return 100;  // gatling belt
        case 14:          return flamethrower::kFuelPerTank; // fuel tank
        case 16:          return 4;    // grenade launcher cylinder
        default:          return 0;
    }
}

/// Spare rounds carried for a firearm (three magazines).
inline int reserveSize(int weaponId) {
    const int mag = magazineSize(weaponId);
    return mag > 0 ? mag * 3 : 0;
}

/// Seconds a firearm needs to swap magazines.
inline float reloadSeconds(int weaponId) {
    switch (weaponId) {
        case 0:  case 9:  return 1.1f;
        case 1:           return 2.4f;
        case 2:           return 2.8f;
        case 10:          return 2.2f;
        case 11:          return 3.2f;
        case 14:          return 3.2f;  // swap the fuel tank
        case 16:          return 2.6f;  // reload the launcher cylinder
        default:          return 0.0f;
    }
}

/// Weapon slot order matches Weapon::Slot (primary, sidearm, melee, grenade).
inline int slotForWeaponId(int weaponId) {
    switch (weaponId) {
        case 0: case 9:                 return 1; // sidearm
        case 5: case 6: case 7: case 8: case 15: return 2; // melee
        case 3: case 4: case 12: case 13: return 3; // grenade
        default:                        return 0; // primary
    }
}

/// Map a buy-menu item to the weapon id it equips (or -1 for non-weapons).
inline int itemWeaponId(int item) {
    switch (item) {
        case economy::ITEM_PRIMARY_SHOTGUN:      return 1;
        case economy::ITEM_PRIMARY_SNIPER:       return 2;
        case economy::ITEM_PRIMARY_RPG:          return 10;
        case economy::ITEM_PRIMARY_GATLING:      return 11;
        case economy::ITEM_HE_GRENADE:           return 3;
        case economy::ITEM_FLASHBANG:            return 4;
        case economy::ITEM_GRENADE_AP_MINE:      return 12;
        case economy::ITEM_SMOKE_GRENADE:        return 13;
        case economy::ITEM_PRIMARY_FLAMETHROWER: return 14;
        case economy::ITEM_PRIMARY_GRENADE_LAUNCHER: return 16;
        case economy::ITEM_MELEE_KNIFE:          return 5;
        case economy::ITEM_MELEE_AXE:            return 6;
        case economy::ITEM_MELEE_MACE:           return 7;
        case economy::ITEM_MELEE_LUNGE:          return 8;
        case economy::ITEM_MELEE_SHIELD:         return 15;
        case economy::ITEM_SIDEARM_PISTOL:       return 0;
        case economy::ITEM_SIDEARM_PRO_PISTOL:   return 9;
        default:                                 return -1;
    }
}

/// Map a buy-menu item to the ammo type it selects (or -1 for non-ammo).
inline int itemAmmoType(int item) {
    switch (item) {
        case economy::ITEM_AMMO_FMJ:    return ammo::FMJ;
        case economy::ITEM_AMMO_AP:     return ammo::AP;
        case economy::ITEM_AMMO_JHP:    return ammo::JHP;
        case economy::ITEM_AMMO_APHE:   return ammo::APHE;
        case economy::ITEM_AMMO_HE:     return ammo::HE;
        case economy::ITEM_AMMO_HEAT:   return ammo::HEAT;
        case economy::ITEM_AMMO_TANDEM: return ammo::TANDEM;
        case economy::ITEM_AMMO_SHRAPNEL:   return ammo::SHRAPNEL;
        case economy::ITEM_AMMO_FRANGIBLE:  return ammo::FRANGIBLE;
        case economy::ITEM_AMMO_RUBBER:     return ammo::RUBBER;
        case economy::ITEM_AMMO_APCR:       return ammo::APCR;
        case economy::ITEM_AMMO_SABOT:      return ammo::SABOT;
        case economy::ITEM_AMMO_SUBSONIC:   return ammo::SUBSONIC;
        case economy::ITEM_AMMO_INCENDIARY: return ammo::INCENDIARY;
        case economy::ITEM_AMMO_GL_STANDARD: return ammo::GL_STANDARD;
        case economy::ITEM_AMMO_GL_EMP:      return ammo::GL_EMP;
        case economy::ITEM_AMMO_GL_IMPACT:   return ammo::GL_IMPACT;
        case economy::ITEM_AMMO_GL_SMOKE:    return ammo::GL_SMOKE;
        case economy::ITEM_AMMO_GL_GAS:      return ammo::GL_GAS;
        default:                        return -1;
    }
}

/// Buy-menu item that represents an ammo type.
inline int itemForAmmoType(int ammoType) {
    switch (ammoType) {
        case ammo::FMJ:    return economy::ITEM_AMMO_FMJ;
        case ammo::AP:     return economy::ITEM_AMMO_AP;
        case ammo::JHP:    return economy::ITEM_AMMO_JHP;
        case ammo::APHE:   return economy::ITEM_AMMO_APHE;
        case ammo::HE:     return economy::ITEM_AMMO_HE;
        case ammo::HEAT:   return economy::ITEM_AMMO_HEAT;
        case ammo::TANDEM: return economy::ITEM_AMMO_TANDEM;
        case ammo::SHRAPNEL:   return economy::ITEM_AMMO_SHRAPNEL;
        case ammo::FRANGIBLE:  return economy::ITEM_AMMO_FRANGIBLE;
        case ammo::RUBBER:     return economy::ITEM_AMMO_RUBBER;
        case ammo::APCR:       return economy::ITEM_AMMO_APCR;
        case ammo::SABOT:      return economy::ITEM_AMMO_SABOT;
        case ammo::SUBSONIC:   return economy::ITEM_AMMO_SUBSONIC;
        case ammo::INCENDIARY: return economy::ITEM_AMMO_INCENDIARY;
        case ammo::GL_STANDARD: return economy::ITEM_AMMO_GL_STANDARD;
        case ammo::GL_EMP:      return economy::ITEM_AMMO_GL_EMP;
        case ammo::GL_IMPACT:   return economy::ITEM_AMMO_GL_IMPACT;
        case ammo::GL_SMOKE:    return economy::ITEM_AMMO_GL_SMOKE;
        case ammo::GL_GAS:      return economy::ITEM_AMMO_GL_GAS;
        default:           return economy::ITEM_NONE;
    }
}

/// One bit per ammo::Type. Wide enough for all current and future rounds.
inline uint32_t ammoBit(int ammoType) {
    return ammo::valid(ammoType) ? (1u << ammoType) : 0u;
}

/// The ammunition a weapon can load. Sniper rounds and RPG warheads are
/// deliberately different lists, so buying AP for a rifle never arms a rocket.
inline uint32_t ammoMaskForWeapon(int weaponId) {
    switch (weaponId) {
        case 0: case 9:  // pistols
            return ammoBit(ammo::FMJ) | ammoBit(ammo::AP) |
                   ammoBit(ammo::JHP) | ammoBit(ammo::FRANGIBLE) |
                   ammoBit(ammo::RUBBER) | ammoBit(ammo::SUBSONIC) |
                   ammoBit(ammo::INCENDIARY);
        case 1:          // shotgun
            return ammoBit(ammo::FMJ) | ammoBit(ammo::AP) |
                   ammoBit(ammo::JHP) | ammoBit(ammo::SHRAPNEL) |
                   ammoBit(ammo::FRANGIBLE) | ammoBit(ammo::RUBBER) |
                   ammoBit(ammo::SABOT) | ammoBit(ammo::SUBSONIC) |
                   ammoBit(ammo::INCENDIARY);
        case 2:          // sniper (marksman ammunition)
            return ammoBit(ammo::FMJ) | ammoBit(ammo::AP) |
                   ammoBit(ammo::JHP) | ammoBit(ammo::APHE) |
                   ammoBit(ammo::FRANGIBLE) | ammoBit(ammo::APCR) |
                   ammoBit(ammo::SABOT) | ammoBit(ammo::SUBSONIC) |
                   ammoBit(ammo::INCENDIARY);
        case 11:         // gatling
            return ammoBit(ammo::FMJ) | ammoBit(ammo::AP) |
                   ammoBit(ammo::JHP) | ammoBit(ammo::FRANGIBLE) |
                   ammoBit(ammo::APCR) | ammoBit(ammo::INCENDIARY);
        case 10:         // RPG warheads
            return ammoBit(ammo::HE) | ammoBit(ammo::HEAT) |
                   ammoBit(ammo::TANDEM);
        case 16:         // grenade launcher shells
            return ammoBit(ammo::GL_STANDARD) | ammoBit(ammo::GL_EMP) |
                   ammoBit(ammo::GL_IMPACT) | ammoBit(ammo::GL_SMOKE) |
                   ammoBit(ammo::GL_GAS);
        default:
            return 0u;
    }
}

inline bool ammoAllowedForWeapon(int weaponId, int ammoType) {
    return (ammoMaskForWeapon(weaponId) & ammoBit(ammoType)) != 0;
}

/// The round a weapon loads when the match starts / the loadout is reset.
inline int defaultAmmoForWeapon(int weaponId) {
    if (weaponId == 10) return ammo::HE;
    if (weaponId == 16) return ammo::GL_STANDARD;
    return ammo::FMJ;
}

// ── Wall penetration ────────────────────────────────────────────────────────

/// Base cover-punching power by projectile type. RPG rockets and throwables
/// do not penetrate: they detonate on the first surface.
inline float projectileWallPower(int projectileType) {
    switch (projectileType) {
        case 0:  return 1.10f;  // pistol / pro pistol
        case 3:  return 0.55f;  // shotgun pellet
        case 4:  return 3.00f;  // sniper round
        case 6:  return 1.35f;  // gatling round
        default: return 0.0f;   // grenade, flashbang, RPG, AP mine
    }
}

inline float wallPowerForShot(int projectileType, int ammoType) {
    if (!ammo::valid(ammoType)) return projectileWallPower(projectileType);
    return projectileWallPower(projectileType) *
           ammo::spec(static_cast<ammo::Type>(ammoType)).wallPower;
}

/// Penetration cost per world unit of material, keyed by map texture id.
/// The default texture set is grass, stone, brick, metal, wood, sand, ice,
/// dirt (see map_loader.cpp).
inline float wallResistance(int textureId) {
    switch (textureId) {
        case 0: return 0.35f;  // grass
        case 1: return 2.40f;  // stone
        case 2: return 1.50f;  // brick
        case 3: return 5.00f;  // metal
        case 4: return 0.70f;  // wood
        case 5: return 0.35f;  // sand
        case 6: return 0.90f;  // ice
        case 7: return 0.45f;  // dirt
        default: return 1.50f;
    }
}

/// Exponential sliding-friction coefficient for grenades resting on a floor
/// material (1/s). Higher numbers stop a sliding grenade sooner. Ice barely
/// slows it; grass, sand and dirt grab it quickly.
inline float floorSlideFriction(int textureId) {
    switch (textureId) {
        case 0: return 12.0f;  // grass
        case 1: return 6.5f;   // stone
        case 2: return 7.5f;   // brick
        case 3: return 4.5f;   // metal
        case 4: return 8.5f;   // wood
        case 5: return 14.0f;  // sand
        case 6: return 1.2f;   // ice
        case 7: return 11.0f;  // dirt
        default: return 7.0f;
    }
}

/// Initial tangential speed kept on the first floor impact for a material.
inline float floorImpactGrip(int textureId) {
    switch (textureId) {
        case 0: return 0.62f;  // grass
        case 1: return 0.74f;  // stone
        case 2: return 0.70f;  // brick
        case 3: return 0.82f;  // metal
        case 4: return 0.68f;  // wood
        case 5: return 0.55f;  // sand
        case 6: return 0.96f;  // ice
        case 7: return 0.66f;  // dirt
        default: return 0.72f;
    }
}

inline const char* wallMaterialName(int textureId) {
    switch (textureId) {
        case 0: return "GRASS";
        case 1: return "STONE";
        case 2: return "BRICK";
        case 3: return "METAL";
        case 4: return "WOOD";
        case 5: return "SAND";
        case 6: return "ICE";
        case 7: return "DIRT";
        default: return "MATERIAL";
    }
}

/// Damage kept after paying `cost` penetration power.
inline float wallDamageRetention(float cost) {
    return std::max(0.35f, 1.0f - cost * 0.15f);
}

inline bool itemAllowedInMode(int item, int gameMode) {
    const int weapon = itemWeaponId(item);
    if (weapon >= 0 && !allowedInMode(weapon, gameMode)) return false;
    const int ammoType = itemAmmoType(item);
    if (ammoType >= 0 && !ammoAllowedInMode(ammoType, gameMode)) return false;
    return true;
}

// ── Upgrades ────────────────────────────────────────────────────────────────

/// Which upgrades a weapon can take. Most melee weapons and throwables have none.
inline uint16_t upgradeMaskForWeapon(int weaponId) {
    switch (weaponId) {
        case 0: case 9:            // pistols
            return UPG_EXTENDED_MAG | UPG_RECOIL | UPG_DRUM_MAG;
        case 2:                    // sniper rifle
            return UPG_EXTENDED_MAG | UPG_RECOIL | UPG_SCOPE |
                   UPG_THERMAL_SCOPE | UPG_DRUM_MAG;
        case 10:                   // RPG
            return UPG_EXTENDED_MAG | UPG_SCOPE;
        case 16:                   // grenade launcher
            return UPG_EXTENDED_MAG | UPG_RECOIL | UPG_SCOPE;
        case 1:                    // pump shotgun
            return UPG_EXTENDED_MAG | UPG_RECOIL | UPG_LASER;
        case 11:                   // gatling gun
            return UPG_EXTENDED_MAG | UPG_RECOIL | UPG_LASER | UPG_SCOPE;
        case 14:                   // flamethrower: bigger tank, faster flow, stock
            return UPG_EXTENDED_MAG | UPG_RECOIL | UPG_SCOPE;
        case 15:                   // riot shield
            return UPG_SHIELD_WINDOW | UPG_SHIELD_FLASH |
                   UPG_SHIELD_SIDEARM | UPG_SHIELD_SPIKES;
        default:
            return UPG_NONE;
    }
}

/// True when `upgrade` cannot be installed while `owned` is already fitted.
/// A weapon can have either an extended magazine or a drum magazine, not both.
inline bool upgradeConflicts(uint16_t owned, uint16_t upgrade) {
    if (upgrade == UPG_DRUM_MAG)     return (owned & UPG_EXTENDED_MAG) != 0;
    if (upgrade == UPG_EXTENDED_MAG) return (owned & UPG_DRUM_MAG) != 0;
    return false;
}

inline const char* upgradeName(uint16_t upgrade) {
    switch (upgrade) {
        case UPG_EXTENDED_MAG: return "EXTENDED MAG";
        case UPG_RECOIL:       return "RECOIL CONTROL";
        case UPG_LASER:        return "LASER SIGHT";
        case UPG_SCOPE:        return "SCOPE / STOCK";
        case UPG_THERMAL_SCOPE:return "THERMAL SCOPE";
        case UPG_DRUM_MAG:     return "DRUM MAG";
        case UPG_SHIELD_WINDOW:return "BULLETPROOF WINDOW";
        case UPG_SHIELD_FLASH: return "FLASH STRIPES";
        case UPG_SHIELD_SIDEARM:return "SIDEARM CARRIER";
        case UPG_SHIELD_SPIKES:return "SHIELD SPIKES";
        default:               return "UPGRADE";
    }
}

inline int upgradePrice(uint16_t upgrade) {
    switch (upgrade) {
        case UPG_EXTENDED_MAG: return 350;
        case UPG_RECOIL:       return 300;
        case UPG_LASER:        return 250;
        case UPG_SCOPE:        return 450;
        case UPG_THERMAL_SCOPE:return 1200;
        case UPG_DRUM_MAG:     return 700;
        case UPG_SHIELD_WINDOW:return 500;
        case UPG_SHIELD_FLASH: return 650;
        case UPG_SHIELD_SIDEARM:return 700;
        case UPG_SHIELD_SPIKES:return 800;
        default:               return 0;
    }
}

/// Weight of the carried gear. Armour is 2.0 at full kevlar; the melee slot
/// holds exactly one weapon; the primary slot is empty until one is bought.
inline float loadoutWeight(int primaryId, int sidearmId, int meleeId,
                           bool hasHE, bool hasFlash, bool hasAPMine,
                           bool hasSmoke, int armor) {
    float weight = 0.0f;
    if (primaryId >= 0) weight += def(primaryId).weight;
    weight += def(sidearmId).weight;
    weight += def(meleeId).weight;
    if (hasHE) weight += def(3).weight;
    if (hasFlash) weight += def(4).weight;
    if (hasAPMine) weight += def(12).weight;
    if (hasSmoke) weight += def(13).weight;
    weight += static_cast<float>(armor) * 0.02f; // 0..2
    return weight;
}

/// Movement penalty: the default pistol+knife loadout is nearly neutral; a
/// sniper, vest, grenades and a melee weapon costs at most ~30% speed.
inline float movementScale(float weight) {
    const float extra = weight - 2.0f;
    if (extra <= 0.0f) return 1.0f;
    const float penalty = extra * 0.025f;
    return 1.0f - (penalty > 0.30f ? 0.30f : penalty);
}

/// Heavier gear also lowers the jump a little.
inline float jumpScale(float weight) {
    const float extra = weight - 2.0f;
    if (extra <= 0.0f) return 1.0f;
    const float penalty = extra * 0.03f;
    return 1.0f - (penalty > 0.30f ? 0.30f : penalty);
}

} // namespace weapon_defs

#endif // WEAPON_DEFS_HPP
