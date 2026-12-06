/**
 * @file ammo.hpp
 * @brief Ammunition types and their armour interaction
 *
 * The projectile type says what was fired (bullet, pellet, sniper round,
 * grenade, ...); the ammo type says how that round behaves when it hits body
 * armour. Each weapon carries its own selected round, because a sniper's
 * bullet and an RPG's warhead have completely different ammunition lists.
 *
 * Shared by the client (HUD, buy menu) and the dedicated server (damage
 * validation), so both sides always agree on the id and the penetration.
 */

#ifndef AMMO_HPP
#define AMMO_HPP

#include <cstdint>

namespace ammo {

/// Ammo ids sent in ProjectileSpawnPacket / PlayerDamagePacket / the economy
/// packet. Keep the values stable (network protocol).
enum Type : uint8_t {
    FMJ = 0,  ///< balanced baseline round
    AP = 1,   ///< armour piercing: less unarmoured damage, ignores most armour
    JHP = 2,  ///< hollow point: highest unarmoured damage, almost no penetration
    APHE = 3, ///< premium hybrid: good penetration and good post-penetration damage
    HE = 4,   ///< RPG high-explosive warhead (default)
    HEAT = 5, ///< high-explosive anti-tank: armour-focused warhead
    TANDEM = 6, ///< tandem warhead: best armour penetration and blast
    COUNT = 7
};

/// One ammo profile.
struct Spec {
    const char* name;          ///< short label used by the HUD and buy menu
    float unarmoredScale;      ///< damage multiplier before armour is applied
    float penetration;         ///< 0..1, fraction of body armour ignored
    float wallPower;           ///< relative ability to punch through cover
};

/// Ammo profiles. These are intentionally simple and data-driven; adding HE,
/// shrapnel, subsonic, etc. later only needs a new row and an id.
inline const Spec& spec(Type type) {
    static constexpr Spec kSpecs[COUNT] = {
        {"FMJ",    1.00f, 0.50f, 1.00f},
        {"AP",     0.85f, 0.90f, 1.80f},
        {"JHP",    1.25f, 0.10f, 0.35f},
        {"APHE",   1.15f, 0.75f, 1.45f},
        {"HE",     1.00f, 0.50f, 0.00f},
        {"HEAT",   0.90f, 0.95f, 0.00f},
        {"TANDEM", 1.10f, 0.98f, 0.00f},
    };
    const int index = static_cast<int>(type);
    return kSpecs[(index >= 0 && index < COUNT) ? index : FMJ];
}

inline bool valid(int type) { return type >= 0 && type < COUNT; }

inline const char* name(Type type) { return spec(type).name; }

/// Fraction of a hit that body armour absorbs for this round.
inline float armorAbsorb(Type type) { return 1.0f - spec(type).penetration; }

} // namespace ammo

#endif // AMMO_HPP
