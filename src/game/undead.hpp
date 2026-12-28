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
#include "character_look.hpp"

namespace undead {

enum Kind : uint8_t {
    WALKER = 0,      ///< standard shambler
    RUNNER = 1,      ///< fast and fragile
    BRUTE  = 2,      ///< slow, tanky, heavy melee hit
    BOSS   = 3,      ///< huge elite, appears every fifth wave
    CRAWLER = 4,     ///< low crawler that periodically leaps at the player
    SPITTER = 5,     ///< stops at mid-range and lobs acid
    BLOATER = 6,     ///< slow exploder, bursts on contact or death
    STALKER = 7,     ///< fast flanker, briefly reveals when sprinting/attacking
    SHIELDER = 8,    ///< front shield plate; top/bottom hittable, breakable window
    HOWLER = 9,      ///< screams to enrage nearby undead
    WRAITH = 10,     ///< resists bullets unless revealed or burning
    SCREAMER = 11,   ///< runs in and explodes after a short fuse
    JUGGERNAUT = 12, ///< heavy mini-boss
    NECROMANCER = 13,///< raises dead walkers / runners
    HOUND = 14,      ///< very fast pack hunter
    GAS_GHOUL = 15,  ///< leaves poison gas on death / attack
    BANSHEE = 16,    ///< ranged scream, reveals and disorients
    BEHEMOTH = 17,   ///< mid-tier boss with a charge attack
    THROWER = 18,    ///< grabs small undead and throws them at the player
    GHOST_LADY = 19, ///< wave-10 boss: crawling, lunging spectral lady
    PHIL_THE_STICK = 20, ///< wave-5 boss / wave-10+ normal stick-insect enemy
    KIND_COUNT = 21
};

/// Animation clips used by the Ghost Lady boss (names match the glTF asset).
enum class BossAnim : uint8_t {
    Idle = 0,
    Catwalk,
    Turn,
    Beckon,
    Cackle,
    Lunge,
    CrawlAttack,
    Run,
    Crawl,
    Rise,
    IdleToCrawl,
    Count
};

inline const char* bossAnimName(BossAnim anim) {
    switch (anim) {
        case BossAnim::Idle:        return "Idle";
        case BossAnim::Catwalk:     return "Catwalk";
        case BossAnim::Turn:        return "Turn";
        case BossAnim::Beckon:      return "Beckon";
        case BossAnim::Cackle:      return "Cackle";
        case BossAnim::Lunge:       return "Lunge";
        case BossAnim::CrawlAttack: return "CrawlAttack";
        case BossAnim::Run:         return "Run";
        case BossAnim::Crawl:       return "Crawl";
        case BossAnim::Rise:        return "Rise";
        case BossAnim::IdleToCrawl: return "IdleToCrawl";
        default:                    return "Idle";
    }
}

/// PSX horror stick-insect animations (clip names in phil_the_stick.glb).
enum class StickAnim : uint8_t {
    Idle = 0,
    Walk,
    Run,
    Attack,
    Damage,
    Count
};

inline const char* stickAnimName(StickAnim anim) {
    switch (anim) {
        case StickAnim::Idle:   return "Idle";
        case StickAnim::Walk:   return "Walk";
        case StickAnim::Run:    return "Run";
        case StickAnim::Attack: return "Attack";
        case StickAnim::Damage: return "Damage";
        default:                return "Idle";
    }
}

/// Phil the Stick size variation: 1.0x (base size) up to 1.5x taller.
inline constexpr float kPhilMinSizeScale = 1.0f;
inline constexpr float kPhilMaxSizeScale = 1.5f;

inline float philSizeFactor(float sizeScale) {
    return std::clamp((sizeScale - kPhilMinSizeScale) /
                          (kPhilMaxSizeScale - kPhilMinSizeScale),
                      0.0f, 1.0f);
}

/// Larger Phil variants are tankier, faster and hit harder.
inline float philSizeHealthMult(float sizeScale) {
    return 1.0f + 0.80f * philSizeFactor(sizeScale);
}
inline float philSizeSpeedMult(float sizeScale) {
    return 1.0f + 0.50f * philSizeFactor(sizeScale);
}
inline float philSizeDamageMult(float sizeScale) {
    return 1.0f + 0.60f * philSizeFactor(sizeScale);
}

inline bool isBossBarKind(Kind kind) {
    return kind == GHOST_LADY || kind == PHIL_THE_STICK;
}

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
        // name         health speed dmg  range cd    scale reward   tint                      boss
        {"WALKER",      80.0f, 1.85f, 12.0f, 1.45f, 1.10f, 1.00f,  45, 0.36f, 0.52f, 0.22f, false},
        {"RUNNER",      50.0f, 3.70f,  8.0f, 1.30f, 0.70f, 0.88f,  60, 0.62f, 0.62f, 0.24f, false},
        {"BRUTE",      260.0f, 1.25f, 24.0f, 1.85f, 1.75f, 1.26f, 130, 0.50f, 0.24f, 0.18f, false},
        {"OVERLORD",  1100.0f, 1.55f, 34.0f, 2.30f, 1.45f, 1.65f, 650, 0.40f, 0.14f, 0.52f, true},
        {"CRAWLER",     40.0f, 2.40f,  6.0f, 1.20f, 0.60f, 0.55f,  35, 0.50f, 0.42f, 0.34f, false},
        {"SPITTER",     70.0f, 1.60f, 10.0f, 5.00f, 2.20f, 0.95f,  90, 0.42f, 0.68f, 0.25f, false},
        {"BLOATER",    140.0f, 1.00f, 35.0f, 1.60f, 1.50f, 1.15f, 110, 0.52f, 0.50f, 0.25f, false},
        {"STALKER",     65.0f, 2.90f, 16.0f, 1.40f, 0.90f, 0.90f,  85, 0.28f, 0.26f, 0.34f, false},
        {"SHIELDER",   180.0f, 1.40f, 14.0f, 1.50f, 1.40f, 1.05f, 120, 0.34f, 0.42f, 0.55f, false},
        {"HOWLER",      90.0f, 2.00f,  4.0f, 1.30f, 1.20f, 0.95f,  75, 0.55f, 0.36f, 0.62f, false},
        {"WRAITH",      55.0f, 2.20f, 15.0f, 1.35f, 0.90f, 0.95f, 100, 0.55f, 0.72f, 0.82f, false},
        {"SCREAMER",    60.0f, 1.90f, 22.0f, 1.50f, 1.30f, 0.90f,  95, 0.72f, 0.34f, 0.20f, false},
        {"JUGGERNAUT", 420.0f, 0.95f, 30.0f, 1.90f, 2.00f, 1.40f, 220, 0.28f, 0.24f, 0.22f, true},
        {"NECROMANCER",120.0f, 1.20f,  8.0f, 1.40f, 1.60f, 1.00f, 160, 0.30f, 0.22f, 0.48f, false},
        {"HOUND",       75.0f, 4.20f, 12.0f, 1.35f, 0.80f, 0.80f,  80, 0.48f, 0.30f, 0.20f, false},
        {"GAS GHOUL",  110.0f, 1.50f,  5.0f, 1.50f, 1.20f, 1.00f,  95, 0.40f, 0.58f, 0.20f, false},
        {"BANSHEE",    100.0f, 1.80f, 18.0f, 4.50f, 3.00f, 0.95f, 140, 0.68f, 0.68f, 0.82f, false},
        {"BEHEMOTH",   700.0f, 1.10f, 40.0f, 2.10f, 1.80f, 1.55f, 350, 0.32f, 0.18f, 0.16f, true},
        {"THROWER",    120.0f, 1.90f, 10.0f, 1.50f, 1.80f, 1.05f, 150, 0.48f, 0.38f, 0.28f, false},
        {"GHOST LADY", 1600.0f, 2.10f, 32.0f, 2.40f, 2.40f, 1.45f, 500, 0.68f, 0.80f, 0.98f, true},
        {"PHIL THE STICK", 430.0f, 1.60f, 24.0f, 2.35f, 1.90f, 1.45f, 280, 0.50f, 0.62f, 0.28f, false},
    };
    const int index = static_cast<int>(kind);
    return kDefs[(index >= 0 && index < KIND_COUNT) ? index : WALKER];
}

inline const char* name(Kind kind) { return def(kind).name; }
inline bool validKind(int kind) { return kind >= 0 && kind < KIND_COUNT; }

/// File stem of the bespoke glTF model for a kind, e.g. "boss" ->
/// "assets/models/undead_boss.glb". Stems are stable and match
/// tools/gen_gltf_models.py.
inline const char* modelStem(Kind kind) {
    static constexpr const char* kStems[KIND_COUNT] = {
        "walker", "runner", "brute", "boss", "crawler", "spitter",
        "bloater", "stalker", "shielder", "howler", "wraith", "screamer",
        "juggernaut", "necromancer", "hound", "gas_ghoul", "banshee",
        "behemoth", "thrower", "ghost_lady", "phil_the_stick"
    };
    const int index = static_cast<int>(kind);
    return kStems[(index >= 0 && index < KIND_COUNT) ? index : 0];
}

/// Layered look profile for each undead kind. Everything is expressed as
/// modifiers/layers on the shared humanoid base model in humanoid.hpp.
inline character::Look look(Kind kind) {
    using namespace character;
    Look l;
    auto layers = [&](uint32_t mask) { l.layers = mask; };
    auto accent = [&](float r, float g, float b) {
        l.accentR = r; l.accentG = g; l.accentB = b;
    };
    switch (kind) {
        case WALKER:
            layers(ClothWrap | WaistRags);
            l.hunchDeg = 8.0f;
            accent(0.85f, 0.25f, 0.18f);
            break;
        case RUNNER:
            layers(ClothWrap | Scarf);
            l.hunchDeg = 17.0f;
            l.torsoScaleX = 0.90f;
            l.torsoScaleZ = 0.92f;
            l.armScale = 0.96f;
            accent(1.0f, 0.58f, 0.20f);
            break;
        case BRUTE:
            layers(Pauldrons | Tusks | Spikes | ClothWrap);
            l.hunchDeg = 14.0f;
            l.torsoScaleX = 1.14f;
            l.torsoScaleZ = 1.08f;
            l.armScale = 1.08f;
            accent(0.95f, 0.22f, 0.15f);
            break;
        case BOSS:
            layers(Crown | Horns | Pauldrons | ChestPlate | CoreGlow | Cloak);
            l.hunchDeg = 10.0f;
            l.torsoScaleX = 1.16f;
            l.torsoScaleZ = 1.10f;
            l.armScale = 1.06f;
            accent(0.95f, 0.25f, 1.0f);
            break;
        case CRAWLER:
            layers(Claws | Spikes | GlowEyes);
            l.crawl = 1.0f;
            l.armScale = 1.08f;
            l.torsoScaleX = 0.94f;
            accent(0.95f, 0.28f, 0.18f);
            break;
        case SPITTER:
            layers(ClothWrap | AcidSac | GlowEyes);
            l.hunchDeg = 18.0f;
            l.torsoScaleX = 0.95f;
            l.torsoScaleZ = 0.96f;
            accent(0.55f, 1.0f, 0.22f);
            break;
        case BLOATER:
            layers(Belly | Blisters | ClothWrap);
            l.hunchDeg = 11.0f;
            l.torsoScaleX = 1.24f;
            l.torsoScaleZ = 1.32f;
            l.armScale = 0.94f;
            accent(0.86f, 0.82f, 0.25f);
            break;
        case STALKER:
            layers(Claws | Spikes | GlowEyes | WaistRags);
            l.hunchDeg = 21.0f;
            l.armScale = 1.34f;
            l.torsoScaleX = 0.86f;
            l.torsoScaleZ = 0.88f;
            accent(0.74f, 0.34f, 1.0f);
            break;
        case SHIELDER:
            layers(Shield | Pauldrons | ChestPlate | ClothWrap);
            l.hunchDeg = 6.0f;
            l.torsoScaleX = 1.06f;
            l.torsoScaleZ = 1.02f;
            accent(0.48f, 0.70f, 1.0f);
            break;
        case HOWLER:
            layers(HowlMaw | GlowEyes | ClothWrap | WaistRags);
            l.hunchDeg = 15.0f;
            l.torsoScaleX = 0.98f;
            l.armScale = 1.02f;
            accent(0.88f, 0.42f, 1.0f);
            break;
        case WRAITH:
            layers(Wisp | Shroud | GlowEyes);
            l.hunchDeg = 5.0f;
            l.torsoScaleX = 0.90f;
            l.torsoScaleZ = 0.86f;
            l.armScale = 1.04f;
            accent(0.62f, 0.92f, 1.0f);
            break;
        case SCREAMER:
            layers(FuseGlow | Blisters | WaistRags);
            l.hunchDeg = 13.0f;
            l.torsoScaleX = 1.05f;
            l.torsoScaleZ = 1.04f;
            l.armScale = 0.98f;
            accent(1.0f, 0.42f, 0.12f);
            break;
        case JUGGERNAUT:
            layers(Horns | Pauldrons | ChestPlate | Spikes | Chains);
            l.hunchDeg = 12.0f;
            l.torsoScaleX = 1.18f;
            l.torsoScaleZ = 1.12f;
            l.armScale = 1.08f;
            accent(1.0f, 0.55f, 0.16f);
            break;
        case NECROMANCER:
            layers(Hood | Robe | Staff | GlowEyes);
            l.hunchDeg = 8.0f;
            l.torsoScaleX = 0.95f;
            l.torsoScaleZ = 0.94f;
            l.armScale = 0.98f;
            accent(0.55f, 1.0f, 0.58f);
            break;
        case HOUND:
            layers(Ears | Jaws | Tail | Spikes | GlowEyes);
            l.crawl = 1.0f;
            l.armScale = 1.05f;
            l.torsoScaleX = 0.92f;
            l.torsoScaleZ = 1.08f;
            accent(1.0f, 0.48f, 0.16f);
            break;
        case GAS_GHOUL:
            layers(GasPuffs | AcidSac | Blisters | GlowEyes);
            l.hunchDeg = 18.0f;
            l.torsoScaleX = 1.08f;
            l.torsoScaleZ = 1.08f;
            accent(0.55f, 1.0f, 0.28f);
            break;
        case BANSHEE:
            layers(Hair | Shroud | GlowEyes | Wisp);
            l.hunchDeg = 4.0f;
            l.torsoScaleX = 0.90f;
            l.torsoScaleZ = 0.88f;
            l.armScale = 1.03f;
            accent(0.82f, 0.72f, 1.0f);
            break;
        case BEHEMOTH:
            layers(Horns | Tusks | Pauldrons | ChestPlate | CoreGlow | Spikes | Cloak);
            l.hunchDeg = 14.0f;
            l.torsoScaleX = 1.22f;
            l.torsoScaleZ = 1.18f;
            l.armScale = 1.12f;
            accent(1.0f, 0.30f, 0.16f);
            break;
        case THROWER:
            layers(Harness | Claws | ClothWrap | GlowEyes);
            l.hunchDeg = 10.0f;
            l.torsoScaleX = 1.08f;
            l.torsoScaleZ = 1.04f;
            l.armScale = 1.15f;
            accent(1.0f, 0.68f, 0.28f);
            break;
        case GHOST_LADY:
            layers(Hair | Shroud | GlowEyes | Wisp);
            l.hunchDeg = 4.0f;
            l.torsoScaleX = 0.92f;
            l.torsoScaleZ = 0.90f;
            l.armScale = 1.02f;
            accent(0.72f, 0.88f, 1.0f);
            break;
        case PHIL_THE_STICK:
            layers(Horns | Claws | GlowEyes | Spikes);
            l.hunchDeg = 12.0f;
            l.torsoScaleX = 0.78f;
            l.torsoScaleZ = 0.78f;
            l.armScale = 1.28f;
            accent(0.78f, 1.0f, 0.32f);
            break;
        default:
            layers(ClothWrap);
            break;
    }
    return l;
}

/// Nominal horizontal range of one hand grenade throw. New enemy abilities
/// are tuned relative to this: the Crawler leaps 1x this range and the
/// Thrower hurls another undead 2x this range.
inline constexpr float kGrenadeRange = 15.0f;
inline constexpr float kCrawlerLeapRange = kGrenadeRange;
inline constexpr float kThrowerThrowRange = 2.0f * kGrenadeRange;
/// Radius in which the Thrower can grab another undead.
inline constexpr float kThrowerGrabRadius = 4.0f;
/// Only undead whose *base* health is strictly below this can be thrown.
inline constexpr float kThrowerMaxGrabBaseHealth = 100.0f;
inline bool throwableByThrower(Kind kind) {
    return def(kind).health < kThrowerMaxGrabBaseHealth;
}

/// True for undead whose attack is ranged rather than a normal melee swing.
inline bool rangedAttacker(Kind kind) {
    return kind == SPITTER || kind == BANSHEE;
}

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
    int crawlers = 0;
    int spitters = 0;
    int bloaters = 0;
    int stalkers = 0;
    int shielders = 0;
    int howlers = 0;
    int wraiths = 0;
    int screamers = 0;
    int juggernauts = 0;
    int necromancers = 0;
    int hounds = 0;
    int gasGhouls = 0;
    int banshees = 0;
    int behemoths = 0;
    int throwers = 0;
    int ghostLadies = 0;
    int phils = 0;
    int total() const {
        return walkers + runners + brutes + bosses + crawlers + spitters +
               bloaters + stalkers + shielders + howlers + wraiths +
               screamers + juggernauts + necromancers + hounds + gasGhouls +
               banshees + behemoths + throwers + ghostLadies + phils;
    }
};

inline WaveComposition composition(int wave) {
    const int w = std::max(1, wave);
    // Wave 5 is the dedicated Phil the Stick boss encounter; wave 10 is the
    // Ghost Lady boss encounter, with Phil also joining as a normal enemy from
    // round 10 onwards.
    if (w == 5) {
        WaveComposition bossOnly;
        bossOnly.phils = 1;
        return bossOnly;
    }
    if (w == 10) {
        WaveComposition bossOnly;
        bossOnly.ghostLadies = 1;
        bossOnly.phils = 1;
        return bossOnly;
    }
    WaveComposition c;
    const int budget = std::min(30, 4 + w * 2);

    // One of each unlocked kind is always scheduled so the roster grows as
    // the run progresses. Heavy kinds consume more of the spawn budget.
    c.walkers = 1;
    if (w >= 2) { c.runners = 1; c.crawlers = 1; }
    if (w >= 3) { c.brutes = 1; c.screamers = 1; }
    if (w >= 4) {
        c.spitters = 1; c.stalkers = 1; c.throwers = 1; c.hounds = 1;
    }
    if (w >= 5) c.bloaters = 1;
    if (w >= 6) { c.shielders = 1; c.wraiths = 1; }
    if (w >= 7) { c.howlers = 1; c.gasGhouls = 1; }
    if (w >= 8) { c.necromancers = 1; c.banshees = 1; }
    if (w >= 9) c.juggernauts = 1;
    if (w >= 10) { c.behemoths = 1; c.phils = 1 + (w - 10) / 10; }
    if (w % 5 == 0) c.bosses = std::min(3, 1 + w / 15);

    auto weightedCost = [](const WaveComposition& x) {
        return x.walkers + x.runners + x.crawlers + x.spitters + x.bloaters +
               x.stalkers + x.shielders + x.howlers + x.wraiths +
               x.screamers + x.necromancers + x.hounds + x.gasGhouls +
               x.banshees + x.throwers +
               2 * x.brutes + 2 * x.juggernauts + 2 * x.behemoths +
               3 * x.bosses + 5 * x.ghostLadies + 3 * x.phils;
    };

    int remaining = budget - weightedCost(c);
    if (remaining > 0) c.walkers += remaining;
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
