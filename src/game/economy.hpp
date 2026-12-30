/**
 * @file economy.hpp
 * @brief Buy-menu items, prices and the round-money rules
 *
 * Shared by the client (buy menu, HUD) and the dedicated server (validation),
 * so both sides always agree on an item's id and price. Only the bomb-defusal
 * mode is economic; every other mode shows the same menu with free items.
 */

#ifndef ECONOMY_HPP
#define ECONOMY_HPP

#include <cstdint>

namespace economy {

/// Ids sent in BuyActionPacket. Keep the values stable (network protocol).
enum Item : uint8_t {
    ITEM_NONE = 0,
    ITEM_KEVLAR = 1,          ///< full kevlar vest (armor 100)
    ITEM_DEFUSE_KIT = 2,      ///< halves the defuse time
    ITEM_PRIMARY_SHOTGUN = 3, ///< pump shotgun in the primary slot
    ITEM_PRIMARY_SNIPER = 4,  ///< sniper rifle in the primary slot
    ITEM_HE_GRENADE = 5,      ///< one HE grenade in slot 4
    ITEM_FLASHBANG = 6,       ///< one flashbang in slot 5
    ITEM_MELEE_AXE = 7,       ///< battle axe in the melee slot (3)
    ITEM_MELEE_MACE = 8,      ///< mace in the melee slot (3)
    ITEM_MELEE_LUNGE = 9,     ///< one-use lunge mine in the melee slot (3)
    ITEM_MELEE_KNIFE = 10,    ///< equip the default knife again (free)
    ITEM_SIDEARM_PISTOL = 11, ///< equip the always-owned starter pistol (free)
    ITEM_SIDEARM_PRO_PISTOL = 12, ///< pro pistol in the sidearm slot (semi-auto)
    ITEM_PRIMARY_RPG = 13,      ///< rocket launcher in the primary slot
    ITEM_PRIMARY_GATLING = 14,  ///< rapid-fire minigun in the primary slot
    ITEM_GRENADE_AP_MINE = 15,  ///< anti-personnel mine in the grenade slot
    ITEM_AMMO_FMJ = 16,         ///< revert to the balanced baseline round (free)
    ITEM_AMMO_AP = 17,          ///< armour-piercing rounds
    ITEM_AMMO_JHP = 18,         ///< hollow-point rounds
    ITEM_AMMO_APHE = 19,        ///< premium APHE rounds (Bomb Defusal only)
    ITEM_AMMO_HE = 20,          ///< RPG default high-explosive warhead (free)
    ITEM_AMMO_HEAT = 21,        ///< RPG armour-focused warhead
    ITEM_AMMO_TANDEM = 22,      ///< RPG tandem warhead (best penetration)
    ITEM_AMMO_SHRAPNEL = 23,    ///< fragmentation round (shotguns)
    ITEM_AMMO_FRANGIBLE = 24,   ///< anti-personnel round that shatters on armour
    ITEM_AMMO_RUBBER = 25,      ///< bean-bag / rubber, low damage + suppression
    ITEM_AMMO_APCR = 26,        ///< tungsten-core premium armour round
    ITEM_AMMO_SABOT = 27,       ///< flechette / sabot, very fast armour round
    ITEM_AMMO_SUBSONIC = 28,    ///< reduced velocity and report
    ITEM_AMMO_INCENDIARY = 29,  ///< incendiary tracer round
    ITEM_SMOKE_GRENADE = 30,    ///< smoke grenade in the grenade slot
    /// Buy-menu item id appended for the flamethrower (network protocol).
    ITEM_PRIMARY_FLAMETHROWER = 31, ///< fuel-stream flamethrower in the primary slot
    /// Riot shield in the melee slot (network protocol).
    ITEM_MELEE_SHIELD = 32,
    // ── Role-specific shop options (network protocol: append-only) ─────────
    ITEM_ROLE_STRONG_AIRSTRIKE = 33, ///< Radio Operator: stronger next airstrike
    ITEM_ROLE_THERMAL_SCOPE = 34,    ///< Sniper: thermal scope for the sniper rifle
    ITEM_ROLE_DRUM_MAGS = 35,        ///< Assaulter: drum magazines for pistols/rifles
    ITEM_ROLE_MOUNTED_50CAL = 36,    ///< Engineer: one deployable mounted gun per round
    ITEM_ROLE_MEDKIT_UPGRADE = 37,   ///< Medic: stronger healing station / medkit
    ITEM_ROLE_REVIVE_STIM = 38,      ///< Medic: one self-revive per round
    ITEM_ROLE_TARGET_DESIGNATOR = 39,///< Recon: precision strike charges
    ITEM_ROLE_BREACH_CHARGES = 40,   ///< Breacher: extra breach charges
    ITEM_ROLE_SHAPED_CHARGE = 41,    ///< Breacher: larger, wall-breaking charge
    ITEM_ROLE_KAMIKAZE_DRONE = 42,   ///< Drone Operator: one explosive drone per round
    ITEM_ROLE_EMP_DRONE = 43,        ///< Drone Operator: one EMP drone per round
    ITEM_ROLE_GRENADE_LAUNCHER = 44, ///< Grenadier: under-barrel grenade launcher ability
    ITEM_ROLE_EXTRA_TRAPS = 45,      ///< Saboteur: extra trip mines
    ITEM_ROLE_DECOY = 46,            ///< Saboteur: distraction decoys
    ITEM_ROLE_APHE_ROUNDS = 47,      ///< Marksman: load premium APHE rounds
    ITEM_ROLE_JUGGERNAUT_ARMOR = 48, ///< Juggernaut: unique heavy armour
    ITEM_ROLE_COUNT = 49,
    /// Standalone primary-slot grenade launcher (appended after the role range
    /// so existing network item ids stay stable).
    ITEM_PRIMARY_GRENADE_LAUNCHER = 49,
    // ── Grenade launcher ammunition (append-only) ──────────────────────────
    ITEM_AMMO_GL_STANDARD = 50, ///< standard time-fused grenade
    ITEM_AMMO_GL_EMP = 51,      ///< EMP grenade
    ITEM_AMMO_GL_IMPACT = 52,   ///< impact-fused grenade
    ITEM_AMMO_GL_SMOKE = 53,    ///< smoke grenade
    ITEM_AMMO_GL_GAS = 54       ///< gas grenade
};

/// Equipped melee weapon ids, matching the Game / Weapon WeaponType values.
/// Only one melee weapon is carried at a time; the knife is the fallback.
enum MeleeWeapon : uint8_t {
    MELEE_KNIFE = 5,
    MELEE_AXE = 6,
    MELEE_MACE = 7,
    MELEE_LUNGE = 8,
    MELEE_SHIELD = 15
};

/// Starting money for a fresh match.
constexpr int kStartingMoney = 800;
/// Money is clamped to this after every reward.
constexpr int kMaxMoney = 16000;
/// Reward for a kill in an economic mode.
constexpr int kKillReward = 100;
/// Reward for winning a round.
constexpr int kRoundWinReward = 1500;
/// First loss bonus; it grows by 250 per consecutive loss, capped at five.
constexpr int kLossBonusBase = 700;
constexpr int kLossBonusStep = 250;
constexpr int kLossBonusMaxStreak = 5;
/// Extra time after the freeze period in which the buy menu stays available
/// while the player has not moved (seconds).
constexpr float kBuyGraceSeconds = 20.0f;
/// Single-player default freeze time before a round starts (seconds). The
/// dedicated server overrides this from gameplay.freezeTime.
constexpr float kSinglePlayerFreezeTime = 10.0f;
/// At most this many different grenade types can be carried at once.
constexpr int kMaxGrenadeTypes = 2;
/// At most this many pieces of each grenade type can be carried.
constexpr int kMaxGrenadePieces = 2;

/// Cost of one buy-menu item (0 for the free modes).
inline int price(Item item) {
    switch (item) {
        case ITEM_KEVLAR:          return 650;
        case ITEM_DEFUSE_KIT:      return 400;
        case ITEM_PRIMARY_SHOTGUN: return 1500;
        case ITEM_PRIMARY_SNIPER:  return 4750;
        case ITEM_HE_GRENADE:      return 300;
        case ITEM_FLASHBANG:       return 200;
        case ITEM_PRIMARY_RPG:     return 5000;
        case ITEM_PRIMARY_GATLING: return 8000;
        case ITEM_GRENADE_AP_MINE: return 4000;
        case ITEM_MELEE_AXE:       return 600;
        case ITEM_MELEE_MACE:      return 800;
        case ITEM_MELEE_LUNGE:     return 1000;
        case ITEM_MELEE_KNIFE:     return 0;      // always free to re-equip
        case ITEM_SIDEARM_PISTOL:  return 0;      // always owned
        case ITEM_SIDEARM_PRO_PISTOL: return 800;
        case ITEM_AMMO_FMJ:        return 0;      // baseline is always available
        case ITEM_AMMO_AP:         return 300;
        case ITEM_AMMO_JHP:        return 350;
        case ITEM_AMMO_APHE:       return 900;
        case ITEM_AMMO_HE:         return 0;      // default RPG warhead
        case ITEM_AMMO_HEAT:       return 600;
        case ITEM_AMMO_TANDEM:     return 900;
        case ITEM_AMMO_SHRAPNEL:   return 400;
        case ITEM_AMMO_FRANGIBLE:  return 250;
        case ITEM_AMMO_RUBBER:     return 150;
        case ITEM_AMMO_APCR:       return 800;
        case ITEM_AMMO_SABOT:      return 500;
        case ITEM_AMMO_SUBSONIC:   return 300;
        case ITEM_AMMO_INCENDIARY: return 450;
        case ITEM_AMMO_GL_STANDARD: return 0;    // included default shell
        case ITEM_AMMO_GL_EMP:      return 650;
        case ITEM_AMMO_GL_IMPACT:   return 350;
        case ITEM_AMMO_GL_SMOKE:    return 300;
        case ITEM_AMMO_GL_GAS:      return 450;
        case ITEM_SMOKE_GRENADE:   return 300;
        case ITEM_PRIMARY_FLAMETHROWER: return 3500;
        case ITEM_PRIMARY_GRENADE_LAUNCHER: return 3000;
        case ITEM_MELEE_SHIELD:    return 1200;
        // Role-specific shop options (before role-specific discounts).
        case ITEM_ROLE_STRONG_AIRSTRIKE: return 700;
        case ITEM_ROLE_THERMAL_SCOPE:    return 800;
        case ITEM_ROLE_DRUM_MAGS:        return 600;
        case ITEM_ROLE_MOUNTED_50CAL:    return 1200;
        case ITEM_ROLE_MEDKIT_UPGRADE:   return 500;
        case ITEM_ROLE_REVIVE_STIM:      return 800;
        case ITEM_ROLE_TARGET_DESIGNATOR:return 700;
        case ITEM_ROLE_BREACH_CHARGES:   return 400;
        case ITEM_ROLE_SHAPED_CHARGE:    return 700;
        case ITEM_ROLE_KAMIKAZE_DRONE:   return 500;
        case ITEM_ROLE_EMP_DRONE:        return 600;
        case ITEM_ROLE_GRENADE_LAUNCHER: return 1400;
        case ITEM_ROLE_EXTRA_TRAPS:      return 400;
        case ITEM_ROLE_DECOY:            return 300;
        case ITEM_ROLE_APHE_ROUNDS:      return 600;
        case ITEM_ROLE_JUGGERNAUT_ARMOR: return 450;
        default:                   return 0;
    }
}

/// Loss bonus for the n-th consecutive loss (1-based).
inline int lossBonus(int lossStreak) {
    if (lossStreak < 1) lossStreak = 1;
    if (lossStreak > kLossBonusMaxStreak) lossStreak = kLossBonusMaxStreak;
    return kLossBonusBase + (lossStreak - 1) * kLossBonusStep;
}

/// True for the modes that use money, the buy phase and round loadouts.
inline bool isEconomicMode(int gameMode) { return gameMode == 2; }

} // namespace economy

#endif // ECONOMY_HPP
