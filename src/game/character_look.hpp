/**
 * @file character_look.hpp
 * @brief Shared layered-look description for humanoid characters.
 *
 * Every enemy/player model is built from the same humanoid base rig in
 * humanoid.hpp. A Look only describes modifiers and additive layers on top of
 * that base (cloth, armour, horns, shields, glowing cores, ...), so changing
 * the base body or a limb updates every character at once. Later cosmetic
 * systems (user skins, clothing items) can compose the same layer stack.
 */

#ifndef CHARACTER_LOOK_HPP
#define CHARACTER_LOOK_HPP

#include <cstdint>

namespace character {

/// Additive geometry layers drawn on top of the shared humanoid base rig.
/// Bits are stable so profiles/configs can serialize/combine them later.
enum Layer : uint32_t {
    NONE        = 0u,
    ClothWrap   = 1u << 0,   ///< ragged bandage wraps on torso and limbs
    WaistRags   = 1u << 1,   ///< torn cloth strips hanging from the waist
    Scarf       = 1u << 2,   ///< neck wrap + trailing scarf tail
    Pauldrons   = 1u << 3,   ///< shoulder armour plates
    ChestPlate  = 1u << 4,   ///< torso armour plate
    Horns       = 1u << 5,   ///< curved horns on the head
    Tusks       = 1u << 6,   ///< lower tusks / fangs
    Spikes      = 1u << 7,   ///< back / shoulder spikes
    Claws       = 1u << 8,   ///< long claws on both hands
    Shield      = 1u << 9,   ///< front-facing shield plate
    Belly       = 1u << 10,  ///< swollen bloater belly
    Blisters    = 1u << 11,  ///< pustules / acid boils
    AcidSac     = 1u << 12,  ///< green acid sacs on back and throat
    Hood        = 1u << 13,  ///< hood framing the head
    Robe        = 1u << 14,  ///< long robe / skirt
    Shroud      = 1u << 15,  ///< tattered spectral shroud
    Cloak       = 1u << 16,  ///< torn back cloak
    Wisp        = 1u << 17,  ///< trailing spectral energy strips
    GasPuffs    = 1u << 18,  ///< lingering gas puffs around the body
    FuseGlow    = 1u << 19,  ///< burning explosive core / fuse
    CoreGlow    = 1u << 20,  ///< glowing chest core for elites
    Chains      = 1u << 21,  ///< crossing chains across the torso
    Ears        = 1u << 22,  ///< pointed hound ears
    Jaws        = 1u << 23,  ///< protruding snout + teeth
    Tail        = 1u << 24,  ///< hound tail
    HowlMaw     = 1u << 25,  ///< oversized screaming mouth
    Harness     = 1u << 26,  ///< leather straps / throwing rig
    GlowEyes    = 1u << 27,  ///< bright accent eyes
    Crown       = 1u << 28,  ///< boss crown / crest
    Staff       = 1u << 29,  ///< necromancer staff
    Hair        = 1u << 30,  ///< long spectral hair
};

/// Pose + layer recipe applied on top of the shared humanoid base model.
struct Look {
    uint32_t layers = NONE;

    /// 0 = upright humanoid, 1 = all-fours crawl/hound pose applied to the
    /// same base skeleton and animations.
    float crawl = 0.0f;
    /// Extra forward hunch baked into the base spine pose (degrees).
    float hunchDeg = 0.0f;
    /// Arm length multiplier on the base arm rig (e.g. Stalker / Thrower).
    float armScale = 1.0f;
    /// Torso width/depth multipliers on the base torso (e.g. Bloater / heavy).
    float torsoScaleX = 1.0f;
    float torsoScaleZ = 1.0f;

    /// Accent colour used by glowing eyes, cores, acid, runes, etc.
    float accentR = 0.85f;
    float accentG = 0.25f;
    float accentB = 0.20f;
};

} // namespace character

#endif // CHARACTER_LOOK_HPP
