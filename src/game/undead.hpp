/**
 * @file undead.hpp
 * @brief Data table and wave rules for the single-player Undead mode.
 *
 * Undead is a survival mode: the player starts with only the pistol and knife,
 * earns money from eliminations, and orders gear through the paid shop. Gear
 * is delivered by a cargo plane drop instead of being equipped instantly.
 *
 * The table is deliberately header-only and free of engine dependencies so
 * tests can validate the tuning without creating a window or a map.
 */

#ifndef UNDEAD_HPP
#define UNDEAD_HPP

#include <algorithm>
#include <cstdint>

namespace undead {

enum Kind : uint8_t {
    WALKER = 0,  ///< standard shambler
    RUNNER = 1,  ///< fast and fragile
    BRUTE  = 2,  ///< slow, tanky, heavy melee hit
    BOSS   = 3,  ///< huge elite, appears every fifth wave
    KIND_COUNT = 4
};

struct Def {
    const char* name;
    float health;
    float speed;
    float damage;
    float attackRange;
    float attackCooldown;
    float scale;
    int reward;        ///< money granted to the player on elimination
    float r, g, b;     ///< body tint
    bool boss;
};

inline const Def& def(Kind kind) {
    static constexpr Def kDefs[KIND_COUNT] = {
        // name    health speed dmg  range cd    scale reward   tint
        {"WALKER",  80.0f, 1.85f, 12.0f, 1.45f, 1.10f, 1.00f,  45, 0.36f, 0.52f, 0.22f, false},
        {"RUNNER",  50.0f, 3.70f,  8.0f, 1.30f, 0.70f, 0.88f,  60, 0.62f, 0.62f, 0.24f, false},
        {"BRUTE",  260.0f, 1.25f, 24.0f, 1.85f, 1.75f, 1.26f, 130, 0.50f, 0.24f, 0.18f, false},
        {"OVERLORD", 1100.0f, 1.55f, 34.0f, 2.30f, 1.45f, 1.65f, 650, 0.40f, 0.14f, 0.52f, true},
    };
    const int index = static_cast<int>(kind);
    return kDefs[(index >= 0 && index < KIND_COUNT) ? index : WALKER];
}

inline const char* name(Kind kind) { return def(kind).name; }
inline bool validKind(int kind) { return kind >= 0 && kind < KIND_COUNT; }

/// Health scaling per wave: steady growth so late waves stay threatening.
inline float healthScale(int wave) {
    const int w = std::max(1, wave);
    return 1.0f + static_cast<float>(w - 1) * 0.10f;
}

/// Melee damage scaling per wave (gentler than health).
inline float damageScale(int wave) {
    const int w = std::max(1, wave);
    return 1.0f + static_cast<float>(w - 1) * 0.04f;
}

/// What kinds make up a wave. Counts are total spawns (not simultaneous
/// actors; the director keeps at most MAX_ENEMIES bodies alive at once).
struct WaveComposition {
    int walkers = 0;
    int runners = 0;
    int brutes = 0;
    int bosses = 0;
    int total() const { return walkers + runners + brutes + bosses; }
};

inline WaveComposition composition(int wave) {
    const int w = std::max(1, wave);
    WaveComposition c;
    const int budget = std::min(30, 4 + w * 2);

    if (w % 5 == 0) c.bosses = 1 + w / 15;
    if (w >= 3) c.brutes = std::min(4, 1 + (w - 3) / 3);
    if (w >= 2) c.runners = std::min(6, 1 + (w - 2) / 2);

    c.walkers = std::max(1, budget - c.bosses * 3 - c.brutes * 2 - c.runners);
    return c;
}

/// Money paid for clearing a whole wave (on top of per-kill rewards).
inline int waveClearReward(int wave) {
    return 100 + std::max(1, wave) * 40;
}

/// Seconds between clearing a wave and the next wave arriving.
inline float intermissionSeconds() { return 5.5f; }
/// Initial countdown before wave 1.
inline float firstWaveDelaySeconds() { return 3.5f; }

// Stationary-enemy reveal (through-wall telemetry blip).
/// Time an enemy must stay near one spot before it is revealed.
inline constexpr float kRevealStationarySeconds = 5.0f;
/// Duration of one visible blink and the gap between blinks.
inline constexpr float kRevealBlinkOnSeconds  = 0.22f;
inline constexpr float kRevealBlinkOffSeconds = 0.18f;
inline constexpr int   kRevealBlinkCount      = 3;
inline constexpr float kRevealBlinkCycle =
    kRevealBlinkOnSeconds + kRevealBlinkOffSeconds;
inline constexpr float kRevealBlinkDuration =
    kRevealBlinkCycle * static_cast<float>(kRevealBlinkCount);
/// True while the reveal silhouette is in one of its "on" phases.
inline bool revealVisible(float blinkTime) {
    if (blinkTime < 0.0f || blinkTime >= kRevealBlinkDuration) return false;
    const int cycle = static_cast<int>(blinkTime / kRevealBlinkCycle);
    if (cycle < 0 || cycle >= kRevealBlinkCount) return false;
    const float phase = blinkTime - static_cast<float>(cycle) * kRevealBlinkCycle;
    return phase < kRevealBlinkOnSeconds;
}

} // namespace undead

#endif // UNDEAD_HPP
