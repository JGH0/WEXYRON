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

} // namespace roles

#endif // ROLES_HPP
