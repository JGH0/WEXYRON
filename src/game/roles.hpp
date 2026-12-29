/**
 * @file roles.hpp
 * @brief PvP class ("role") definitions and their data-driven passives
 *
 * A role is chosen before a round starts (when the ROLE SELECT setting is on).
 * No two players on the same team may hold the same role, so a team is a set
 * of complementary classes rather than a stack of the strongest one.
 *
 * The enum values are part of the network protocol: append new roles at the
 * end and never renumber the existing ones. The table is shared by the client
 * (selection UI, HUD, loadout) and the dedicated server (pick validation), so
 * both sides always agree on what a role does.
 */

#ifndef ROLES_HPP
#define ROLES_HPP

#include <cstdint>
#include "ammo.hpp"
#include "economy.hpp"
#include "weapon_defs.hpp"

namespace roles {

/// Stable role ids (network protocol).
enum Role : uint8_t {
    NONE = 0,          ///< no role chosen yet
    RADIO_OPERATOR = 1,
    SNIPER = 2,
    ASSAULTER = 3,
    JUGGERNAUT = 4,
    ENGINEER = 5,
    MEDIC = 6,
    RECON = 7,
    BREACHER = 8,
    DRONE_OPERATOR = 9,
    GRENADIER = 10,
    SABOTEUR = 11,
    MARKSMAN = 12,
    COUNT = 13
};

/// One role profile. Only fields with a concrete gameplay effect are kept
/// here; descriptions are data too so the HUD and the selection screen never
/// need their own copy of the role text.
struct Def {
    const char* name;        ///< short label ("RADIO OPERATOR")
    const char* tagline;     ///< one-line pitch for the selection card
    const char* passive;     ///< what the role actually does in play
    const char* ability;     ///< signature ability name (rebindable, per class)
    int moneyBonus;          ///< extra starting money each round (economy)
    int armorBonus;          ///< free armour granted at spawn (0..100)
    int maxHealthBonus;      ///< extra maximum health
    int freeItem;            ///< economy::Item granted free at spawn (0 = none)
    int defaultAmmo;         ///< ammo::Type every firearm spawns with (-1 = keep)
    float movementScale;     ///< movement multiplier (<1 slower, >1 faster)
    float tracerRevealScale; ///< tracer reveal lifetime multiplier
    int extraGrenadeSlots;   ///< extra different grenade types this role may carry
};

/// Role table. Append-only, like the enum.
inline const Def& def(Role role) {
    static constexpr Def kDefs[COUNT] = {
        // name, tagline, passive, ability, money, armor, hp, freeItem, ammo, move, reveal, grenadeSlots
        {"NONE", "No role", "Pick a class before the round", "No ability",
         0, 0, 0, economy::ITEM_NONE, -1, 1.00f, 1.0f, 0},
        {"RADIO OPERATOR", "Tactical uplink",
         "Starts every round with $300 extra for team support", "AIRSTRIKE",
         300, 0, 0, economy::ITEM_NONE, -1, 1.00f, 1.0f, 0},
        {"SNIPER", "Long-range executioner",
         "Spawns with a sniper rifle; slower on foot", "PERISCOPE",
         0, 0, 0, economy::ITEM_PRIMARY_SNIPER, -1, 0.95f, 1.0f, 0},
        {"ASSAULTER", "Front-line rifleman",
         "Free kevlar and faster movement into the fight", "BREACH RUSH",
         0, 50, 0, economy::ITEM_NONE, -1, 1.03f, 1.0f, 0},
        {"JUGGERNAUT", "Heavy weapons platform",
         "Heavy armour, +25 health, but noticeably slower", "BULWARK",
         0, 50, 25, economy::ITEM_NONE, -1, 0.90f, 1.0f, 0},
        {"ENGINEER", "Defence specialist",
         "Always carries a defuse kit and some extra armour", "BUILD WALL",
         0, 25, 0, economy::ITEM_DEFUSE_KIT, -1, 1.00f, 1.0f, 0},
        {"MEDIC", "Squad sustainer",
         "+40 maximum health to survive and keep teammates alive", "HEAL STATION",
         0, 0, 40, economy::ITEM_NONE, -1, 1.00f, 1.0f, 0},
        {"RECON", "Eyes of the team",
         "Enemy tracer reveals last twice as long; slightly faster", "MOTION SENSOR",
         0, 0, 0, economy::ITEM_NONE, -1, 1.02f, 2.0f, 0},
        {"BREACHER", "Close-quarters entry",
         "Spawns with an HE grenade and may carry one extra type", "BREACH CHARGE",
         0, 0, 0, economy::ITEM_HE_GRENADE, -1, 1.02f, 1.0f, 1},
        {"DRONE OPERATOR", "Recon by remote",
         "Spawns with a smoke grenade and moves a little faster", "SCOUT DRONE",
         0, 0, 0, economy::ITEM_SMOKE_GRENADE, -1, 1.03f, 1.0f, 0},
        {"GRENADIER", "Explosives expert",
         "Free HE grenade, +$150 and one extra grenade type", "AIM ARC",
         150, 0, 0, economy::ITEM_HE_GRENADE, -1, 1.00f, 1.0f, 1},
        {"SABOTEUR", "Area denial",
         "Spawns with an anti-personnel mine", "TRIP MINE",
         0, 0, 0, economy::ITEM_GRENADE_AP_MINE, -1, 1.00f, 1.0f, 0},
        {"MARKSMAN", "Precision rifleman",
         "All firearms spawn with AP rounds; precise and steady", "STEADY AIM",
         0, 0, 0, economy::ITEM_NONE, ammo::AP, 0.98f, 1.0f, 0},
    };
    const int index = static_cast<int>(role);
    return kDefs[(index > 0 && index < COUNT) ? index : NONE];
}

inline const char* name(Role role) { return def(role).name; }
inline bool valid(int role) { return role > 0 && role < COUNT; }

/// Maximum different grenade types a role may carry.
inline int grenadeTypeLimit(Role role) {
    return economy::kMaxGrenadeTypes + def(role).extraGrenadeSlots;
}

/// Role chosen for a player on `team` is available only when nobody else on
/// that team holds it. `taken` is indexed by role id.
inline bool canPick(Role role, const bool taken[COUNT]) {
    return valid(static_cast<int>(role)) && !taken[static_cast<int>(role)];
}

// ── Role-specific shop options ─────────────────────────────────────────────

/// One row of the class shop. The item belongs to exactly one role, so the
/// client buy menu and the dedicated server validate from the same table.
struct ShopEntry {
    int role;
    economy::Item item;
};

inline constexpr ShopEntry kRoleShop[] = {
    {RADIO_OPERATOR,  economy::ITEM_ROLE_STRONG_AIRSTRIKE},
    {SNIPER,          economy::ITEM_ROLE_THERMAL_SCOPE},
    {ASSAULTER,       economy::ITEM_ROLE_DRUM_MAGS},
    {JUGGERNAUT,      economy::ITEM_ROLE_JUGGERNAUT_ARMOR},
    {ENGINEER,        economy::ITEM_ROLE_MOUNTED_50CAL},
    {MEDIC,           economy::ITEM_ROLE_MEDKIT_UPGRADE},
    {MEDIC,           economy::ITEM_ROLE_REVIVE_STIM},
    {RECON,           economy::ITEM_ROLE_TARGET_DESIGNATOR},
    {BREACHER,        economy::ITEM_ROLE_BREACH_CHARGES},
    {BREACHER,        economy::ITEM_ROLE_SHAPED_CHARGE},
    {DRONE_OPERATOR,  economy::ITEM_ROLE_KAMIKAZE_DRONE},
    {DRONE_OPERATOR,  economy::ITEM_ROLE_EMP_DRONE},
    {GRENADIER,       economy::ITEM_ROLE_GRENADE_LAUNCHER},
    {SABOTEUR,        economy::ITEM_ROLE_EXTRA_TRAPS},
    {SABOTEUR,        economy::ITEM_ROLE_DECOY},
    {MARKSMAN,        economy::ITEM_ROLE_APHE_ROUNDS},
};

inline constexpr int kRoleShopCount =
    static_cast<int>(sizeof(kRoleShop) / sizeof(kRoleShop[0]));

/// True when `item` is a role-specific shop item (regardless of role).
inline bool isRoleItem(economy::Item item) {
    for (const ShopEntry& entry : kRoleShop) {
        if (entry.item == item) return true;
    }
    return false;
}

/// True when `item` is sold in `role`'s class column.
inline bool isRoleShopItem(int role, economy::Item item) {
    for (const ShopEntry& entry : kRoleShop) {
        if (entry.role == role && entry.item == item) return true;
    }
    return false;
}

/// Stable bit position for the per-player owned-role-items mask (server +
/// client). Returns -1 for a non-role item.
inline int roleItemBit(economy::Item item) {
    int bit = 0;
    for (const ShopEntry& entry : kRoleShop) {
        if (entry.item == item) return bit;
        ++bit;
    }
    return -1;
}

inline uint16_t roleItemMask(economy::Item item) {
    const int bit = roleItemBit(item);
    return bit >= 0 ? static_cast<uint16_t>(1u << bit) : 0u;
}

/// Role-specific price adjustments. Shared by client and server so a
/// discounted class item can never be bought for the wrong price online.
inline int priceFor(int role, economy::Item item) {
    if (role == JUGGERNAUT) {
        if (item == economy::ITEM_KEVLAR) return 350;
        if (item == economy::ITEM_PRIMARY_GATLING) return 4500;
    }
    if (role == GRENADIER) {
        if (item == economy::ITEM_SMOKE_GRENADE) return 150;
        if (item == economy::ITEM_FLASHBANG) return 100;
    }
    if (role == MARKSMAN && item == economy::ITEM_AMMO_APHE) return 600;
    return economy::price(item);
}

/// Role-specific attachment prices (Assaulter magazine discount).
inline int upgradePriceFor(int role, uint16_t upgrade) {
    if (role == ASSAULTER) {
        if (upgrade == weapon_defs::UPG_EXTENDED_MAG) return 200;
        if (upgrade == weapon_defs::UPG_DRUM_MAG) return 400;
    }
    if (role == SNIPER && upgrade == weapon_defs::UPG_THERMAL_SCOPE) {
        return 800;
    }
    return weapon_defs::upgradePrice(upgrade);
}

/// Marksman is the only class allowed to load APHE outside Bomb Defusal.
inline bool allowsAmmoInMode(int role, int ammoType, int gameMode) {
    if (ammoType == ammo::APHE && role == MARKSMAN) return true;
    return weapon_defs::ammoAllowedInMode(ammoType, gameMode);
}

} // namespace roles

#endif // ROLES_HPP
