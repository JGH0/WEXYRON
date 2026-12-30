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
    SHRAPNEL = 7,  ///< fragmentation round: wide cone, light penetration
    FRANGIBLE = 8, ///< anti-personnel round: shatters on armour/cover
    RUBBER = 9,    ///< bean-bag / rubber: low damage, heavy suppression
    APCR = 10,     ///< tungsten core: very high penetration, low soft damage
    SABOT = 11,    ///< flechette: very fast, tight spread, armour-focused
    SUBSONIC = 12, ///< reduced velocity / report, damage falls off at range
    INCENDIARY = 13, ///< burning tracer round, minor damage-over-time
    /// Grenade launcher shell payloads (appended to preserve the protocol).
    GL_STANDARD = 14, ///< standard time-fused HE grenade
    GL_EMP = 15,      ///< EMP pulse grenade (stuns / blinds electronics)
    GL_IMPACT = 16,   ///< impact-fused grenade (detonates on contact)
    GL_SMOKE = 17,    ///< smoke-screen grenade
    GL_GAS = 18,      ///< lingering poison-gas grenade
    COUNT = 19
};

/// One ammo profile.
struct Spec {
    const char* name;          ///< short label used by the HUD and buy menu
    float unarmoredScale;      ///< damage multiplier before armour is applied
    float penetration;         ///< 0..1, fraction of body armour ignored
    float wallPower;           ///< relative ability to punch through cover
    float velocityScale;       ///< projectile speed multiplier (subsonic / sabot)
    float spreadScale;         ///< pellet / gatling spread multiplier
    float suppression;         ///< extra weapon-control loss on hit
    float fragmentation;       ///< 0..1 fraction of a cone hit's damage; 0 = none
    float burnDps;             ///< damage per second applied on hit; 0 = none
    float burnDuration;        ///< seconds the burn lasts
    bool  tracer;              ///< bright tracer: firing reveals the shooter
    float falloffStart;        ///< metres before range falloff begins
    float falloffEnd;          ///< metres where the damage floor is reached
    float falloffFloor;        ///< minimum damage multiplier at/after falloffEnd
};

/// Ammo profiles. These are intentionally simple and data-driven; adding a
/// round only needs a new row and an id. The enum values are part of the
/// network protocol, so new rounds are appended and never renumbered.
inline const Spec& spec(Type type) {
    static constexpr Spec kSpecs[COUNT] = {
        //  name          soft   pen   wall  speed  spread  suppress  frag  dps   dur   tracer  fallStart fallEnd floor
        {"FMJ",        1.00f, 0.50f, 1.00f, 1.00f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
        {"AP",         0.85f, 0.90f, 1.80f, 1.05f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
        {"JHP",        1.25f, 0.10f, 0.35f, 0.95f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false,  18.0f,  55.0f, 0.55f},
        {"APHE",       1.15f, 0.75f, 1.45f, 1.05f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
        {"HE",         1.00f, 0.50f, 0.00f, 1.00f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
        {"HEAT",       0.90f, 0.95f, 0.00f, 1.00f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
        {"TANDEM",     1.10f, 0.98f, 0.00f, 1.00f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
        {"SHRAPNEL",   1.10f, 0.25f, 0.60f, 0.95f, 1.35f, 0.00f, 0.60f, 0.0f, 0.0f, false,  25.0f,  70.0f, 0.60f},
        {"FRANGIBLE",  1.20f, 0.02f, 0.10f, 1.00f, 1.00f, 0.00f, 0.35f, 0.0f, 0.0f, false,  15.0f,  40.0f, 0.50f},
        {"RUBBER",     0.30f, 0.00f, 0.10f, 0.85f, 0.80f, 0.30f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
        {"APCR",       0.75f, 0.98f, 2.20f, 1.15f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, true,  999.0f, 999.0f, 1.00f},
        {"SABOT",      0.80f, 0.92f, 2.60f, 1.40f, 0.35f, 0.00f, 0.00f, 0.0f, 0.0f, true,  999.0f, 999.0f, 1.00f},
        {"SUBSONIC",   0.90f, 0.35f, 0.70f, 0.65f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false,  8.0f,  42.0f, 0.35f},
        {"INCENDIARY", 1.05f, 0.40f, 0.80f, 1.00f, 1.00f, 0.05f, 0.00f, 4.0f, 4.0f, true,  20.0f,  55.0f, 0.60f},
        {"STANDARD",   1.00f, 0.50f, 0.00f, 1.00f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
        {"EMP",        1.00f, 0.50f, 0.00f, 1.00f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
        {"IMPACT",     1.00f, 0.50f, 0.00f, 1.00f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
        {"SMOKE",      1.00f, 0.50f, 0.00f, 1.00f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
        {"GAS",        1.00f, 0.50f, 0.00f, 1.00f, 1.00f, 0.00f, 0.00f, 0.0f, 0.0f, false, 999.0f, 999.0f, 1.00f},
    };
    const int index = static_cast<int>(type);
    return kSpecs[(index >= 0 && index < COUNT) ? index : FMJ];
}

inline bool valid(int type) { return type >= 0 && type < COUNT; }

inline const char* name(Type type) { return spec(type).name; }

/// Plain RGB for the coloured stripe painted on a loaded magazine. Kept
/// dependency-free (no glm) so the dedicated server can include ammo.hpp too.
struct Color {
    float r, g, b;
};

/// Magazine stripe colour per round. The colours are deliberately distinct so
/// the loaded round is readable from the weapon viewmodel alone.
inline Color stripeColor(Type type) {
    switch (type) {
        case AP:         return {0.25f, 0.45f, 0.95f}; // blue
        case JHP:        return {0.90f, 0.18f, 0.18f}; // red
        case APHE:       return {0.95f, 0.55f, 0.10f}; // orange
        case HE:         return {0.95f, 0.85f, 0.25f}; // yellow
        case HEAT:       return {0.62f, 0.28f, 0.90f}; // purple
        case TANDEM:     return {0.25f, 0.85f, 0.85f}; // cyan
        case SHRAPNEL:   return {0.40f, 0.80f, 0.25f}; // green
        case FRANGIBLE:  return {0.75f, 0.90f, 0.45f}; // pale green
        case RUBBER:     return {0.55f, 0.60f, 0.65f}; // grey
        case APCR:       return {0.90f, 0.92f, 0.96f}; // silver
        case SABOT:      return {0.15f, 0.65f, 0.70f}; // teal
        case SUBSONIC:   return {0.42f, 0.47f, 0.56f}; // slate
        case INCENDIARY: return {1.00f, 0.35f, 0.05f}; // red-orange
        case GL_STANDARD: return {0.30f, 0.78f, 0.30f}; // green HE grenade
        case GL_EMP:      return {0.25f, 0.55f, 1.00f}; // electric blue
        case GL_IMPACT:   return {1.00f, 0.35f, 0.12f}; // orange impact
        case GL_SMOKE:    return {0.62f, 0.64f, 0.68f}; // smoke grey
        case GL_GAS:      return {0.45f, 0.85f, 0.20f}; // toxic green
        case FMJ:
        default:         return {0.85f, 0.68f, 0.25f}; // brass
    }
}

/// Fraction of a hit that body armour absorbs for this round.
inline float armorAbsorb(Type type) { return 1.0f - spec(type).penetration; }

/// Projectile-speed multiplier for this round.
inline float velocityScale(Type type) { return spec(type).velocityScale; }
/// Spread multiplier (shotgun pellets / gatling rounds).
inline float spreadScale(Type type) { return spec(type).spreadScale; }
/// Extra suppression applied to a player hit by this round.
inline float suppression(Type type) { return spec(type).suppression; }

/// Fraction of the hit damage that sprays into a forward cone around the
/// impact (SHRAPNEL / FRANGIBLE). 0 disables fragmentation.
inline float fragmentation(Type type) { return spec(type).fragmentation; }

/// Burning damage per second applied to a target hit by this round.
inline float burnDps(Type type) { return spec(type).burnDps; }
/// Seconds the burn lasts (0 when the round does not burn).
inline float burnDuration(Type type) { return spec(type).burnDuration; }

/// True for tracer rounds, whose bright trace reveals where the shot came
/// from to the other team.
inline bool tracer(Type type) { return spec(type).tracer; }

/// Damage multiplier for a round that has travelled `distance` metres.
/// Rounds keep full damage up to falloffStart, then lose energy linearly
/// until falloffEnd, where the damage floor applies.
inline float rangeScale(Type type, float distance) {
    const Spec& s = spec(type);
    if (s.falloffEnd <= s.falloffStart || distance <= s.falloffStart) return 1.0f;
    if (distance >= s.falloffEnd) return s.falloffFloor;
    const float t = (distance - s.falloffStart) / (s.falloffEnd - s.falloffStart);
    return 1.0f + (s.falloffFloor - 1.0f) * t;
}

} // namespace ammo

#endif // AMMO_HPP
