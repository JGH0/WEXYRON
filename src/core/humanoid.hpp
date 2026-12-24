/**
 * @file humanoid.hpp
 * @brief Blocky humanoid model, walk/air/recoil animation and hit zones.
 *
 * Every actor (remote player, teammate, practice enemy) is built from the same
 * handful of boxes: two feet, lower legs, upper legs, a torso, a neck, a head,
 * upper/lower arms and hands. The head carries a tiny face whose mouth follows
 * the actor's health (:), :|, :().
 *
 * The model dimensions match Game::bodyWidth / Game::bodyHeight (0.8 x 1.8), so
 * what is drawn and what a shot hits use the same silhouette.
 */

#ifndef HUMANOID_HPP
#define HUMANOID_HPP

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

#include "engine/renderer.hpp"
#include "../game/character_look.hpp"

namespace humanoid {

/// Body dimensions shared with the game's hit boxes.
constexpr float kBodyWidth  = 0.8f;
constexpr float kBodyHeight = 1.8f;
constexpr float kHipY       = 0.90f;   ///< upper-leg pivot
constexpr float kKneeY      = 0.50f;   ///< lower-leg pivot
constexpr float kAnkleY     = 0.10f;
constexpr float kShoulderY  = 1.40f;
constexpr float kElbowY     = 1.06f;
constexpr float kWristY     = 0.76f;
constexpr float kHeadMinY   = 1.50f;   ///< anything at/above this is a head shot
constexpr float kArmHalfX   = 0.24f;   ///< |local x| above this is an arm
constexpr float kHipHalfX   = 0.17f;

// Damage multipliers requested by the game rules.
constexpr float kHeadMultiplier = 2.0f;
constexpr float kBodyMultiplier = 1.0f;
constexpr float kLimbMultiplier = 0.5f;

/// Which part of a body a shot hit. Explosions ignore this (fixed damage).
enum class HitZone {
    Head,
    Body,
    Limb
};

inline const char* hitZoneName(HitZone zone) {
    switch (zone) {
        case HitZone::Head: return "head";
        case HitZone::Limb: return "limb";
        default:            return "body";
    }
}

inline float damageMultiplier(HitZone zone) {
    switch (zone) {
        case HitZone::Head: return kHeadMultiplier;
        case HitZone::Limb: return kLimbMultiplier;
        default:            return kBodyMultiplier;
    }
}

/// Base bullet damage before the hit-zone multiplier. Matches the weapon
/// system: pistol bullet 25, shotgun pellet 10, sniper round 100, everything
/// else 20.
inline float projectileBaseDamage(int projectileType) {
    switch (projectileType) {
        case 0: return 25.0f;   // pistol
        case 3: return 10.0f;   // shotgun pellet
        case 4: return 100.0f;  // sniper
        case 5: return 120.0f;  // RPG rocket (direct hit; blast also damages)
        case 7: return 90.0f;   // AP mine (proximity blast)
        default: return 20.0f;
    }
}

/// Per-actor animation state. Call advance() once per frame and push damage /
/// shoot events by setting the timers to 1.0.
struct Anim {
    float walkPhase = 0.0f;   ///< gait phase (radians)
    float walkBlend = 0.0f;   ///< 0 = standing, 1 = full stride
    float damage = 0.0f;      ///< 0..1 flinch timer, set to 1 on a hit
    float shoot = 0.0f;       ///< 0..1 fire/recoil timer, set to 1 on a shot
    /// 0 = upright, 1 = fully collapsed. Gameplay advances this after death so
    /// bodies fall over instead of disappearing in the same frame.
    float death = 0.0f;
    float vx = 0.0f;          ///< last horizontal velocity (world)
    float vy = 0.0f;          ///< last vertical velocity
    float vz = 0.0f;
    bool onGround = true;

    // Networked actors only receive positions at the packet rate: a short air
    // hold derived from vertical position changes keeps the jump/fall pose
    // visible between packets (see Game::updateRemoteAnimations).
    float lastY = 0.0f;
    float airHold = 0.0f;
    bool hasLastY = false;

    void advance(float dt, float velocityX, float velocityY, float velocityZ,
                 bool grounded) {
        if (dt <= 0.0f) return;
        vx = velocityX;
        vy = velocityY;
        vz = velocityZ;
        onGround = grounded;

        const float speed = std::sqrt(vx * vx + vz * vz);
        const float target = (grounded && speed > 0.15f)
                                 ? std::min(1.0f, speed / 5.0f)
                                 : 0.0f;
        walkBlend += (target - walkBlend) * std::min(1.0f, dt * 8.0f);
        if (grounded && walkBlend > 0.01f) {
            walkPhase += dt * (3.5f + std::max(0.0f, speed) * 2.2f);
        }
        if (damage > 0.0f) damage = std::max(0.0f, damage - dt * 4.5f);
        if (shoot > 0.0f)  shoot  = std::max(0.0f, shoot - dt * 7.0f);
    }
};

/// Classify a world-space hit point against a body at `feet` and facing
/// `yawDeg` (same yaw the camera/player uses). `stance` is 0 standing,
/// 1 crouching, 2 prone; the head/hip thresholds follow the same body height
/// the renderer and hit box use.
inline HitZone hitZone(const glm::vec3& point, const glm::vec3& feet,
                       float yawDeg, uint8_t stance = 0) {
    const glm::vec3 d = point - feet;
    const float yaw = glm::radians(yawDeg);
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    // Body-local axes: forward = (cy, 0, sy), right = (-sy, 0, cy).
    const float localX = d.x * (-sy) + d.z * cy;
    const float localZ = d.x * cy + d.z * sy;

    if (stance == 2) {
        // The prone body lies along local Z: head forward of the torso, legs
        // trailing behind the feet, arms outside the torso line.
        if (localZ > 0.65f && std::abs(localX) <= 0.20f) return HitZone::Head;
        if (localZ < -0.20f) return HitZone::Limb;
        if (std::abs(localX) > kArmHalfX) return HitZone::Limb;
        return HitZone::Body;
    }

    const float heightScale = (stance == 1) ? (1.2f / kBodyHeight) : 1.0f;
    if (d.y >= kHeadMinY * heightScale) {
        // Only the actual head box is a head shot; shoulder-height hits at the
        // sides of the wide body box stay body hits.
        if (std::abs(localX) <= 0.20f && std::abs(localZ) <= 0.20f) {
            return HitZone::Head;
        }
        return HitZone::Body;
    }

    // Legs/feet below the hip, arms outside the torso.
    if (d.y < kHipY * heightScale) return HitZone::Limb;
    if (std::abs(localX) > kArmHalfX) return HitZone::Limb;
    return HitZone::Body;
}

/// Root matrix for an actor whose feet are at `feet` and that faces `yawDeg`
/// (camera yaw convention). The same facing the procedural body uses.
///
/// This must be a *proper* rotation (determinant +1): a mirrored basis flips
/// the triangle winding of a glTF mesh, so back-face culling removes the
/// front faces and the model looks inside-out. The old per-face box renderer
/// corrected its own winding, which is why this was harmless before.
inline glm::mat4 rootTransform(const glm::vec3& feet, float yawDeg) {
    const float yaw = glm::radians(yawDeg);
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    const glm::vec3 forward(cy, 0.0f, sy);
    // local +X (the model's left) = up x forward
    const glm::vec3 left(sy, 0.0f, -cy);
    glm::mat4 root(1.0f);
    root[0] = glm::vec4(left, 0.0f);
    root[1] = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
    root[2] = glm::vec4(forward, 0.0f);
    root[3] = glm::vec4(feet, 1.0f);
    return root;
}

/// Draw one blocky humanoid.
/// @param feet       feet position (bottom centre)
/// @param yawDeg     facing direction (camera yaw convention)
/// @param baseColor  team/enemy colour (no texture is used)
/// @param healthPct  0..1, selects the face expression
/// @param anim       current animation state
/// @param pitchDeg   look pitch, used for a small head tilt
/// @param armed      draw a simple gun in the right hand
inline void render(Renderer& renderer, const glm::vec3& feet, float yawDeg,
                   const glm::vec3& baseColor, float healthPct,
                   const Anim& anim, float pitchDeg = 0.0f, bool armed = true,
                   uint8_t stance = 0,
                   const character::Look& look = character::Look{},
                   float modelScale = 1.0f) {
    using glm::mat4;
    using glm::vec3;
    using glm::vec4;

    const float health = std::clamp(healthPct, 0.0f, 1.0f);

    // ── Root frame: feet at the origin, +Y up, +Z forward ─────────────────
    const float yaw = glm::radians(yawDeg);
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    const vec3 forward(cy, 0.0f, sy);
    const vec3 right(-sy, 0.0f, cy);

    mat4 root(1.0f);
    root[0] = vec4(right, 0.0f);
    root[1] = vec4(0.0f, 1.0f, 0.0f, 0.0f);
    root[2] = vec4(forward, 0.0f);
    root[3] = vec4(feet, 1.0f);

    // Death animation: rotate the whole body around the feet (fall backwards)
    // and lift it a little off the floor so the collapsed model does not sink
    // into the ground.
    const float death = std::clamp(anim.death, 0.0f, 1.0f);
    if (death > 0.0f) {
        const float fall = death * (2.0f - death);   // ease out
        root = glm::rotate(root, glm::radians(-82.0f * fall), vec3(1, 0, 0));
        root[3].y += 0.10f * fall;
    }
    if (modelScale != 1.0f) {
        // Scale around the feet so Def.scale matches the gameplay hit box.
        root = root * glm::scale(mat4(1.0f), vec3(modelScale));
    }

    const bool crouching = stance == 1 && death <= 0.0f;
    const bool prone = stance == 2 && death <= 0.0f;
    float hipY = prone ? 0.35f : (crouching ? 0.42f : kHipY);

    // Layer/profile pose modifiers (shared by every character using this base
    // rig). Default Look is a no-op, preserving the original humanoid model.
    const float crawl = std::clamp(look.crawl, 0.0f, 1.0f);
    const float armScale = std::max(0.45f, look.armScale);
    const float torsoScaleX = std::max(0.55f, look.torsoScaleX);
    const float torsoScaleZ = std::max(0.55f, look.torsoScaleZ);

    // Push a box in a parent's local space. `rot` is applied around the box
    // centre (X then Y then Z).
    auto add = [&](const mat4& parent, const vec3& centre, const vec3& size,
                   const vec3& color, const vec3& rot = vec3(0.0f)) {
        mat4 m = glm::translate(parent, centre);
        if (rot.x != 0.0f) m = glm::rotate(m, glm::radians(rot.x), vec3(1, 0, 0));
        if (rot.y != 0.0f) m = glm::rotate(m, glm::radians(rot.y), vec3(0, 1, 0));
        if (rot.z != 0.0f) m = glm::rotate(m, glm::radians(rot.z), vec3(0, 0, 1));
        m = glm::scale(m, size);
        renderer.drawCube(m, color);
    };

    // Shade the palette slightly between parts so the silhouette reads even
    // without textures: head lightest, hands/feet darkest.
    const vec3 headColor  = glm::min(baseColor * 1.25f + vec3(0.04f), vec3(1.0f));
    const vec3 torsoColor = baseColor;
    const vec3 upperColor = glm::min(baseColor * 1.08f, vec3(1.0f));
    const vec3 lowerColor = baseColor * 0.82f;
    const vec3 handsColor = baseColor * 0.55f;
    const vec3 feetColor  = baseColor * 0.45f;
    const vec3 faceColor(0.035f, 0.035f, 0.045f);
    const vec3 accent(glm::clamp(look.accentR, 0.0f, 1.0f),
                      glm::clamp(look.accentG, 0.0f, 1.0f),
                      glm::clamp(look.accentB, 0.0f, 1.0f));
    const vec3 clothColor = glm::clamp(baseColor * 0.35f +
                                       vec3(0.16f, 0.14f, 0.12f), 0.0f, 1.0f);
    const vec3 robeColor  = glm::clamp(baseColor * 0.45f +
                                       vec3(0.08f, 0.07f, 0.10f), 0.0f, 1.0f);
    const vec3 boneColor(0.84f, 0.80f, 0.68f);
    const vec3 metalColor(0.42f, 0.46f, 0.50f);
    const vec3 darkMetal(0.20f, 0.22f, 0.25f);

    // ── Gait / air / hit-reaction pose ─────────────────────────────────────
    const float dirSign = (anim.vx * forward.x + anim.vz * forward.z) < -0.15f
                              ? -1.0f : 1.0f;
    const float swing = std::sin(anim.walkPhase) * 30.0f * anim.walkBlend * dirSign;
    const float sideSpeed = anim.vx * right.x + anim.vz * right.z;

    float leftHip =  swing;
    float rightHip = -swing;
    float leftKnee = std::max(0.0f,  std::sin(anim.walkPhase)) * 24.0f * anim.walkBlend;
    float rightKnee = std::max(0.0f, -std::sin(anim.walkPhase)) * 24.0f * anim.walkBlend;
    float leftArm = -swing * 0.65f;
    float rightArm =  swing * 0.65f;
    float armOutL = 4.0f;
    float armOutR = -4.0f;
    float torsoBob = std::abs(std::sin(anim.walkPhase)) * 0.022f * anim.walkBlend;
    // Lean/twist into sideways motion, so strafing in either direction reads
    // differently from walking straight ahead.
    float torsoLean = std::clamp(-sideSpeed * 1.5f, -9.0f, 9.0f);
    float torsoTwist = std::clamp(-sideSpeed * 0.6f, -4.0f, 4.0f);

    if (!anim.onGround) {
        // Jump: knees up, arms forward/out. Falling: legs trail, arms spread.
        const float rising = std::clamp(anim.vy / 4.0f, -1.0f, 1.0f);
        leftHip = rightHip = -12.0f - 8.0f * std::max(0.0f, rising);
        leftKnee = rightKnee = 22.0f + 8.0f * std::max(0.0f, -rising);
        leftArm = rightArm = -28.0f - 12.0f * std::max(0.0f, rising);
        armOutL = 14.0f;
        armOutR = -14.0f;
        torsoLean = -5.0f;
        torsoBob = 0.0f;
    }

    // Taking damage: recoil the torso back, fling the arms out a little.
    const float flinch = anim.damage;
    if (flinch > 0.0f) {
        torsoLean -= 13.0f * flinch;
        leftArm  -= 18.0f * flinch;
        rightArm -= 18.0f * flinch;
        armOutL  += 15.0f * flinch;
        armOutR  -= 15.0f * flinch;
    }

    // Shooting: both arms point forward, the right one holds the gun.
    const float fire = anim.shoot;
    if (fire > 0.0f) {
        rightArm = rightArm * (1.0f - fire) - 74.0f * fire;
        leftArm  = leftArm  * (1.0f - fire) - 58.0f * fire;
        armOutR  = armOutR  * (1.0f - fire) - 4.0f * fire;
        armOutL  = armOutL  * (1.0f - fire) + 10.0f * fire;
        torsoTwist = 8.0f * fire;
    }

    // Dead: limp limbs, no gait / firing pose.
    if (death > 0.0f) {
        leftHip = rightHip = -7.0f * death;
        leftKnee = rightKnee = 20.0f * death;
        leftArm = rightArm = -16.0f * death;
        armOutL = 30.0f * death;
        armOutR = -30.0f * death;
        torsoLean = 0.0f;
        torsoTwist = 0.0f;
        torsoBob = 0.0f;
    }

    // Crouch: bent knees, lowered hips and a forward torso lean. Prone: the
    // hips drop to the floor, the spine lies forward and the legs trail back.
    if (crouching) {
        leftHip = rightHip = -65.0f;
        leftKnee = rightKnee = 125.0f;
        if (fire <= 0.0f) {
            leftArm = rightArm = -10.0f;
            armOutL = 5.0f;
            armOutR = -5.0f;
        }
        torsoLean = 30.0f;
        torsoTwist = 0.0f;
        torsoBob = 0.0f;
    } else if (prone) {
        leftHip = rightHip = 90.0f;
        leftKnee = rightKnee = 0.0f;
        if (fire <= 0.0f) {
            leftArm = rightArm = 0.0f;
            armOutL = 7.0f;
            armOutR = -7.0f;
        }
        torsoLean = 90.0f;
        torsoTwist = 0.0f;
        torsoBob = 0.0f;
    }

    // Profile hunch + all-fours crawl modifier applied on top of the shared
    // base pose. Death still wins so collapsing bodies stay flat.
    if (death <= 0.0f) {
        torsoLean += look.hunchDeg * (1.0f - 0.5f * crawl);
        if (crawl > 0.0f) {
            const float c = crawl;
            const float crawlSwing =
                std::sin(anim.walkPhase) * 22.0f * anim.walkBlend * dirSign;
            hipY = glm::mix(hipY, 0.38f, c);
            torsoLean = glm::mix(torsoLean, 68.0f, c);
            torsoTwist = glm::mix(torsoTwist, 0.0f, c);
            torsoBob = glm::mix(torsoBob,
                                std::abs(std::sin(anim.walkPhase)) * 0.014f *
                                    anim.walkBlend, c);
            leftHip = glm::mix(leftHip, -24.0f, c) + crawlSwing * 0.55f * c;
            rightHip = glm::mix(rightHip, -24.0f, c) - crawlSwing * 0.55f * c;
            leftKnee = glm::mix(leftKnee, 82.0f, c) -
                       std::max(0.0f, crawlSwing) * 0.35f * c;
            rightKnee = glm::mix(rightKnee, 82.0f, c) +
                        std::max(0.0f, crawlSwing) * 0.35f * c;
            leftArm = glm::mix(leftArm, -64.0f + crawlSwing * 0.55f, c);
            rightArm = glm::mix(rightArm, -64.0f - crawlSwing * 0.55f, c);
            armOutL = glm::mix(armOutL, 8.0f, c);
            armOutR = glm::mix(armOutR, -8.0f, c);
        }
    }

    const float stanceHeadPitch = prone ? -35.0f : (crouching ? -22.0f : 0.0f);
    const float headPitch = std::clamp(pitchDeg * 0.35f, -18.0f, 18.0f)
                          - 8.0f * flinch - 14.0f * death + stanceHeadPitch
                          - 50.0f * crawl * (1.0f - death);

    // ── Torso / neck / head ────────────────────────────────────────────────
    mat4 torsoRoot = glm::translate(root, vec3(0.0f, hipY + torsoBob, 0.0f));
    torsoRoot = glm::rotate(torsoRoot, glm::radians(torsoLean), vec3(1, 0, 0));
    torsoRoot = glm::rotate(torsoRoot, glm::radians(torsoTwist), vec3(0, 1, 0));

    const float torsoW = 0.46f * torsoScaleX;
    const float torsoD = 0.28f * torsoScaleZ;
    add(torsoRoot, vec3(0.0f, 0.27f, 0.0f), vec3(torsoW, 0.54f, torsoD), torsoColor);
    add(torsoRoot, vec3(0.0f, 0.57f, 0.0f), vec3(0.16f * torsoScaleX, 0.06f,
                                                  0.16f * torsoScaleZ), lowerColor);

    mat4 headRoot = glm::translate(torsoRoot, vec3(0.0f, 0.60f, 0.0f));
    headRoot = glm::rotate(headRoot, glm::radians(headPitch), vec3(1, 0, 0));
    add(headRoot, vec3(0.0f, 0.15f, 0.0f), vec3(0.30f, 0.30f, 0.30f), headColor);

    // Face on the front (+Z) side of the head: two eyes and a health-based
    // mouth. Everything is a few flat dark boxes.
    const float eyeY = 0.19f;
    const float faceZ = 0.151f;
    add(headRoot, vec3(-0.075f, eyeY, faceZ), vec3(0.052f, 0.050f, 0.012f), faceColor);
    add(headRoot, vec3( 0.075f, eyeY, faceZ), vec3(0.052f, 0.050f, 0.012f), faceColor);

    float mouthY = 0.080f;
    float cornerOffset = 0.0f;
    if (health > 0.66f) {
        cornerOffset =  0.018f;   // :)
    } else if (health < 0.33f) {
        cornerOffset = -0.016f;   // :(
    }
    add(headRoot, vec3(0.0f, mouthY, faceZ), vec3(0.105f, 0.018f, 0.012f), faceColor);
    add(headRoot, vec3(-0.065f, mouthY + cornerOffset, faceZ),
        vec3(0.030f, 0.018f, 0.012f), faceColor);
    add(headRoot, vec3( 0.065f, mouthY + cornerOffset, faceZ),
        vec3(0.030f, 0.018f, 0.012f), faceColor);

    // ── Arms ───────────────────────────────────────────────────────────────
    // Shoulder local coordinates are relative to the torso pivot.
    auto arm = [&](float side, float swingDeg, float outDeg) {
        mat4 shoulder = glm::translate(
            torsoRoot, vec3(side * 0.295f * torsoScaleX, 0.50f, 0.0f));
        shoulder = glm::rotate(shoulder, glm::radians(outDeg), vec3(0, 0, 1));
        shoulder = glm::rotate(shoulder, glm::radians(swingDeg), vec3(1, 0, 0));

        const float upperLen = 0.34f * armScale;
        const float lowerLen = 0.30f * armScale;
        add(shoulder, vec3(0.0f, -upperLen * 0.5f, 0.0f),
            vec3(0.13f, upperLen, 0.16f), upperColor, vec3(0.0f, 0.0f, 0.0f));
        const float elbowBend = (fire > 0.0f ? -18.0f * fire : 0.0f)
                              + (anim.onGround ? 0.0f : 8.0f);
        mat4 elbow = glm::translate(shoulder, vec3(0.0f, -upperLen, 0.0f));
        elbow = glm::rotate(elbow, glm::radians(elbowBend), vec3(1, 0, 0));
        add(elbow, vec3(0.0f, -lowerLen * 0.5f, 0.0f),
            vec3(0.12f, lowerLen, 0.14f), lowerColor);
        mat4 hand = glm::translate(elbow, vec3(0.0f, -lowerLen, 0.0f));
        add(hand, vec3(0.0f, -0.055f, 0.0f), vec3(0.12f, 0.11f, 0.14f), handsColor);
        if ((look.layers & character::ClothWrap) != 0u) {
            add(shoulder, vec3(0.0f, -upperLen * 0.62f, 0.0f),
                vec3(0.142f, 0.055f, 0.172f), clothColor);
            add(shoulder, vec3(0.0f, -upperLen * 0.24f, 0.0f),
                vec3(0.136f, 0.035f, 0.166f), clothColor * 0.82f);
            add(elbow, vec3(0.0f, -lowerLen * 0.56f, 0.0f),
                vec3(0.132f, 0.050f, 0.152f), clothColor * 0.92f);
        }
        return hand;
    };

    const mat4 leftHand  = arm(+1.0f, leftArm,  armOutL);
    const mat4 rightHand = arm(-1.0f, rightArm, armOutR);

    if (armed) {
        // A compact blocky gun in the right hand. It points along the arm, so
        // raising the arm for a shot aims it forward.
        add(rightHand, vec3(0.0f, -0.10f, 0.0f), vec3(0.065f, 0.24f, 0.085f),
            vec3(0.10f, 0.10f, 0.12f));
        add(rightHand, vec3(0.0f, -0.215f, 0.0f), vec3(0.045f, 0.05f, 0.055f),
            vec3(0.05f, 0.05f, 0.06f));
        if (fire > 0.55f) {
            add(rightHand, vec3(0.0f, -0.255f, 0.0f), vec3(0.09f, 0.07f, 0.09f),
                vec3(1.0f, 0.72f, 0.18f));
        }
        // Supporting left hand meets the gun when firing.
        if (fire > 0.15f) {
            add(leftHand, vec3(0.0f, -0.04f, -0.02f), vec3(0.10f, 0.08f, 0.10f),
                handsColor);
        }
    }

    // ── Legs ────────────────────────────────────────────────────────────────
    auto leg = [&](float side, float hipDeg, float kneeDeg, float footDeg) {
        mat4 hip = glm::translate(root, vec3(side * kHipHalfX, hipY, 0.0f));
        hip = glm::rotate(hip, glm::radians(hipDeg), vec3(1, 0, 0));
        add(hip, vec3(0.0f, -0.20f, 0.0f), vec3(0.21f, 0.40f, 0.22f), upperColor);

        mat4 knee = glm::translate(hip, vec3(0.0f, -0.40f, 0.0f));
        knee = glm::rotate(knee, glm::radians(kneeDeg), vec3(1, 0, 0));
        add(knee, vec3(0.0f, -0.20f, 0.0f), vec3(0.19f, 0.40f, 0.20f), lowerColor);

        mat4 ankle = glm::translate(knee, vec3(0.0f, -0.40f, 0.0f));
        if (footDeg != 0.0f) {
            ankle = glm::rotate(ankle, glm::radians(footDeg), vec3(1, 0, 0));
        }
        add(ankle, vec3(0.0f, -0.05f, 0.06f), vec3(0.21f, 0.10f, 0.32f), feetColor);
        if ((look.layers & character::ClothWrap) != 0u) {
            add(hip, vec3(0.0f, -0.24f, 0.0f), vec3(0.224f, 0.060f, 0.234f),
                clothColor * 0.94f);
            add(knee, vec3(0.0f, -0.18f, 0.0f), vec3(0.204f, 0.050f, 0.214f),
                clothColor * 0.85f);
        }
    };

    const float footDeg = crouching ? -60.0f : (prone ? -90.0f : 0.0f);
    leg(+1.0f, leftHip, leftKnee, footDeg);
    leg(-1.0f, rightHip, rightKnee, footDeg);

    // ── Additive character layers ──────────────────────────────────────────
    // Everything below attaches to the same base joints/transforms, so edits
    // to the base body, arm or leg automatically carry to every layered look.
    const uint32_t L = look.layers;
    const float frontZ = torsoD * 0.5f;

    if ((L & character::ClothWrap) != 0u) {
        add(torsoRoot, vec3(0.0f, 0.13f, 0.0f),
            vec3(torsoW + 0.018f, 0.055f, torsoD + 0.018f), clothColor);
        add(torsoRoot, vec3(0.0f, 0.31f, 0.0f),
            vec3(torsoW + 0.016f, 0.040f, torsoD + 0.016f), clothColor * 0.86f);
        add(torsoRoot, vec3(0.0f, 0.46f, 0.0f),
            vec3(torsoW + 0.014f, 0.032f, torsoD + 0.014f), clothColor * 0.78f);
    }

    if ((L & character::WaistRags) != 0u) {
        // A belt sits at the actual waist (torso origin = hip line), with the
        // torn strips hanging from the belt rather than from the thighs.
        add(torsoRoot, vec3(0.0f, 0.03f, 0.0f),
            vec3(torsoW + 0.055f, 0.075f, torsoD + 0.055f), clothColor * 0.72f);
        for (int i = -2; i <= 2; ++i) {
            const float len = 0.36f + static_cast<float>((i + 2) % 2) * 0.11f;
            const float z = (i == 0) ? frontZ + 0.030f
                                     : ((i & 1) ? frontZ + 0.010f : -frontZ - 0.030f);
            add(torsoRoot, vec3(static_cast<float>(i) * 0.095f,
                                0.03f - len * 0.5f, z),
                vec3(0.080f, len, 0.036f), clothColor * 0.86f,
                vec3(0.0f, 0.0f, static_cast<float>(i) * 3.0f));
        }
    }

    if ((L & character::Scarf) != 0u) {
        add(torsoRoot, vec3(0.0f, 0.55f, 0.0f),
            vec3(0.34f, 0.10f, 0.31f), clothColor * 1.06f);
        add(torsoRoot, vec3(0.08f, 0.42f, -0.22f),
            vec3(0.11f, 0.38f, 0.04f), clothColor * 0.92f, vec3(-24.0f, 0, 0));
        add(torsoRoot, vec3(-0.04f, 0.34f, -0.30f),
            vec3(0.085f, 0.30f, 0.035f), clothColor * 0.80f, vec3(-34.0f, 0, 5.0f));
    }

    if ((L & character::Pauldrons) != 0u) {
        for (float side : {-1.0f, 1.0f}) {
            add(torsoRoot, vec3(side * 0.34f * torsoScaleX, 0.52f, 0.0f),
                vec3(0.24f, 0.13f, 0.32f), metalColor);
            add(torsoRoot, vec3(side * 0.40f * torsoScaleX, 0.42f, 0.0f),
                vec3(0.12f, 0.20f, 0.29f), darkMetal);
            add(torsoRoot, vec3(side * 0.34f * torsoScaleX, 0.595f, 0.0f),
                vec3(0.18f, 0.025f, 0.26f), accent * 0.70f);
        }
    }

    if ((L & character::ChestPlate) != 0u) {
        add(torsoRoot, vec3(0.0f, 0.32f, frontZ + 0.02f),
            vec3(torsoW * 0.86f, 0.36f, 0.055f), metalColor * 0.86f);
        add(torsoRoot, vec3(0.0f, 0.41f, frontZ + 0.052f),
            vec3(torsoW * 0.66f, 0.055f, 0.020f), accent * 0.80f);
        add(torsoRoot, vec3(-torsoW * 0.22f, 0.24f, frontZ + 0.052f),
            vec3(torsoW * 0.20f, 0.14f, 0.020f), darkMetal);
        add(torsoRoot, vec3( torsoW * 0.22f, 0.24f, frontZ + 0.052f),
            vec3(torsoW * 0.20f, 0.14f, 0.020f), darkMetal);
    }

    if ((L & character::Horns) != 0u) {
        for (float side : {-1.0f, 1.0f}) {
            add(headRoot, vec3(side * 0.16f, 0.28f, 0.0f),
                vec3(0.075f, 0.22f, 0.10f), boneColor,
                vec3(0.0f, 0.0f, -side * 24.0f));
            add(headRoot, vec3(side * 0.215f, 0.385f, 0.0f),
                vec3(0.050f, 0.14f, 0.065f), boneColor * 0.86f,
                vec3(0.0f, 0.0f, -side * 46.0f));
        }
    }

    if ((L & character::Tusks) != 0u) {
        for (float side : {-1.0f, 1.0f}) {
            add(headRoot, vec3(side * 0.085f, 0.045f, 0.165f),
                vec3(0.045f, 0.15f, 0.045f), boneColor,
                vec3(-16.0f, 0.0f, side * 8.0f));
        }
    }

    if ((L & character::Spikes) != 0u) {
        for (int i = -1; i <= 1; ++i) {
            add(torsoRoot, vec3(static_cast<float>(i) * 0.15f * torsoScaleX,
                                0.46f, -frontZ - 0.04f),
                vec3(0.07f, 0.22f, 0.07f), boneColor * 0.82f,
                vec3(-30.0f, 0.0f, 0.0f));
        }
        add(headRoot, vec3(0.0f, 0.285f, -0.10f),
            vec3(0.06f, 0.18f, 0.06f), boneColor * 0.76f, vec3(-24.0f, 0, 0));
    }

    if ((L & character::Claws) != 0u) {
        auto clawHand = [&](const mat4& hand) {
            for (int k = -1; k <= 1; ++k) {
                add(hand, vec3(static_cast<float>(k) * 0.040f, -0.135f, 0.035f),
                    vec3(0.028f, 0.135f, 0.028f), boneColor,
                    vec3(-10.0f, 0.0f, static_cast<float>(k) * 7.0f));
            }
        };
        clawHand(leftHand);
        clawHand(rightHand);
    }

    if ((L & character::Shield) != 0u) {
        const float shieldZ = frontZ + 0.14f;
        add(torsoRoot, vec3(0.06f, 0.25f, shieldZ),
            vec3(0.58f, 0.80f, 0.075f), darkMetal);
        add(torsoRoot, vec3(0.06f, 0.25f, shieldZ + 0.050f),
            vec3(0.48f, 0.68f, 0.065f), metalColor * 1.05f);
        add(torsoRoot, vec3(0.06f, 0.32f, shieldZ + 0.095f),
            vec3(0.12f, 0.12f, 0.045f), accent * 0.9f);
        add(torsoRoot, vec3(0.06f, 0.25f, shieldZ + 0.090f),
            vec3(0.055f, 0.56f, 0.030f), metalColor * 0.72f);
    }

    if ((L & character::Belly) != 0u) {
        const vec3 flesh = glm::min(baseColor * 1.18f + vec3(0.05f), vec3(1.0f));
        add(torsoRoot, vec3(0.0f, 0.20f, 0.10f),
            vec3(torsoW * 1.04f, 0.50f, torsoD * 1.15f), flesh);
        add(torsoRoot, vec3(-torsoW * 0.25f, 0.16f, 0.16f),
            vec3(0.20f, 0.38f, 0.34f), flesh * 0.92f);
        add(torsoRoot, vec3( torsoW * 0.25f, 0.16f, 0.16f),
            vec3(0.20f, 0.38f, 0.34f), flesh * 0.92f);
    }

    if ((L & character::Blisters) != 0u) {
        const vec3 boil = glm::min(accent * 0.85f + vec3(0.24f), vec3(1.0f));
        const float z = 0.16f * torsoScaleZ + 0.09f;
        const float spots[][2] = {
            {-0.14f, 0.34f}, {0.12f, 0.22f}, {0.01f, 0.43f},
            {-0.05f, 0.11f}, {0.19f, 0.39f}
        };
        for (const auto& s : spots) {
            const float r = (s[0] + s[1]) > 0.42f ? 0.060f : 0.048f;
            add(torsoRoot, vec3(s[0] * torsoScaleX, s[1], z),
                vec3(r, r, r * 0.62f), boil);
        }
    }

    if ((L & character::AcidSac) != 0u) {
        add(torsoRoot, vec3(0.0f, 0.44f, -frontZ - 0.08f),
            vec3(torsoW * 0.78f, 0.28f, 0.20f), accent * 0.62f);
        add(torsoRoot, vec3(torsoW * 0.18f, 0.35f, -frontZ - 0.10f),
            vec3(0.18f, 0.20f, 0.16f), accent * 0.82f);
        add(headRoot, vec3(0.0f, -0.015f, 0.14f),
            vec3(0.18f, 0.12f, 0.10f), accent * 0.86f);
        add(torsoRoot, vec3(0.08f, 0.16f, frontZ + 0.02f),
            vec3(0.045f, 0.10f, 0.045f), accent * 0.92f);
    }

    if ((L & character::Hood) != 0u) {
        const vec3 hoodColor = robeColor * 0.82f;
        add(headRoot, vec3(0.0f, 0.29f, -0.01f),
            vec3(0.38f, 0.11f, 0.36f), hoodColor);
        add(headRoot, vec3(0.0f, 0.12f, -0.13f),
            vec3(0.38f, 0.38f, 0.10f), hoodColor * 0.86f);
        add(headRoot, vec3(-0.19f, 0.13f, 0.0f),
            vec3(0.09f, 0.34f, 0.30f), hoodColor * 0.94f);
        add(headRoot, vec3( 0.19f, 0.13f, 0.0f),
            vec3(0.09f, 0.34f, 0.30f), hoodColor * 0.94f);
        add(headRoot, vec3(0.0f, 0.27f, -0.17f),
            vec3(0.10f, 0.20f, 0.10f), hoodColor * 0.80f, vec3(18.0f, 0, 0));
    }

    if ((L & character::Robe) != 0u) {
        add(torsoRoot, vec3(0.0f, -0.34f, 0.0f),
            vec3(torsoW + 0.10f, 0.98f, torsoD + 0.10f), robeColor);
        add(torsoRoot, vec3(0.0f, 0.06f, 0.0f),
            vec3(torsoW + 0.12f, 0.065f, torsoD + 0.12f), accent * 0.56f);
        for (int i = -2; i <= 2; ++i) {
            const float len = 0.20f + static_cast<float>((i + 2) % 2) * 0.10f;
            add(torsoRoot, vec3(static_cast<float>(i) * 0.10f,
                                -0.76f - len * 0.5f, 0.0f),
                vec3(0.085f, len, torsoD + 0.035f), robeColor * 0.78f);
        }
    }

    if ((L & character::Shroud) != 0u) {
        const vec3 shroudColor = glm::clamp(robeColor * 0.82f + accent * 0.08f,
                                            0.0f, 1.0f);
        add(torsoRoot, vec3(0.0f, -0.22f, -0.11f),
            vec3(torsoW + 0.05f, 0.95f, 0.06f), shroudColor * 0.86f);
        for (int i = -2; i <= 2; ++i) {
            const float len = (i & 1) ? 0.82f : 0.96f;
            const float z = (i & 1) ? 0.07f : 0.13f;
            add(torsoRoot, vec3(static_cast<float>(i) * 0.105f,
                                0.14f - len * 0.5f, z),
                vec3(0.085f, len, 0.045f), shroudColor * 0.80f);
        }
    }

    if ((L & character::Cloak) != 0u) {
        const vec3 capeColor = robeColor * 0.72f;
        add(torsoRoot, vec3(0.0f, 0.10f, -frontZ - 0.065f),
            vec3(torsoW * 1.08f, 1.05f, 0.055f), capeColor);
        for (int i = -1; i <= 1; ++i) {
            add(torsoRoot, vec3(static_cast<float>(i) * torsoW * 0.28f,
                                -0.52f, -frontZ - 0.080f),
                vec3(torsoW * 0.24f, 0.28f, 0.048f), capeColor * 0.82f);
        }
    }

    if ((L & character::Wisp) != 0u) {
        const vec3 wispColor = glm::min(accent * 0.92f + baseColor * 0.32f,
                                        vec3(1.0f));
        add(torsoRoot, vec3(-0.30f, 0.35f, -frontZ - 0.05f),
            vec3(0.10f, 0.38f, 0.060f), wispColor * 0.78f,
            vec3(-12.0f, 0, 8.0f));
        add(torsoRoot, vec3( 0.30f, 0.30f, -frontZ - 0.07f),
            vec3(0.09f, 0.42f, 0.060f), wispColor * 0.70f,
            vec3(-15.0f, 0, -10.0f));
        add(torsoRoot, vec3(0.0f, 0.08f, -frontZ - 0.08f),
            vec3(0.16f, 0.34f, 0.060f), wispColor * 0.62f);
        add(leftHand, vec3(0.0f, -0.09f, 0.0f),
            vec3(0.10f, 0.10f, 0.10f), wispColor * 0.74f);
        add(rightHand, vec3(0.0f, -0.09f, 0.0f),
            vec3(0.10f, 0.10f, 0.10f), wispColor * 0.74f);
        add(headRoot, vec3(0.0f, 0.17f, -0.12f),
            vec3(0.40f, 0.40f, 0.05f), wispColor * 0.48f);
    }

    if ((L & character::GasPuffs) != 0u) {
        const vec3 gas = glm::min(accent * 0.72f + vec3(0.02f, 0.08f, 0.0f),
                                  vec3(1.0f));
        struct Puff { float x, y, z, s; };
        const Puff puffs[] = {
            {-0.34f, 0.46f, 0.02f, 0.20f}, {0.33f, 0.38f, -0.04f, 0.18f},
            {-0.26f, 0.18f, -0.12f, 0.16f}, {0.28f, 0.56f, -0.10f, 0.22f},
            {0.04f, 0.52f, -0.22f, 0.16f}, {-0.10f, 0.66f, -0.14f, 0.14f}
        };
        int idx = 0;
        for (const Puff& p : puffs) {
            add(torsoRoot, vec3(p.x * torsoScaleX, p.y, p.z),
                vec3(p.s), gas * (0.72f + 0.06f * static_cast<float>(idx++)));
        }
    }

    if ((L & character::FuseGlow) != 0u) {
        const vec3 core = glm::min(accent * 1.05f + vec3(0.18f, 0.02f, 0.0f),
                                   vec3(1.0f));
        add(torsoRoot, vec3(0.0f, 0.27f, frontZ + 0.025f),
            vec3(0.28f, 0.26f, 0.060f), darkMetal);
        add(torsoRoot, vec3(0.0f, 0.27f, frontZ + 0.062f),
            vec3(0.18f, 0.17f, 0.055f), core);
        add(torsoRoot, vec3(0.0f, 0.40f, frontZ + 0.072f),
            vec3(0.10f, 0.055f, 0.045f), vec3(1.0f, 0.90f, 0.35f));
        add(torsoRoot, vec3(torsoW * 0.28f, 0.52f, frontZ - 0.02f),
            vec3(0.035f, 0.20f, 0.035f), vec3(0.15f, 0.12f, 0.10f),
            vec3(0.0f, 0.0f, -25.0f));
        add(torsoRoot, vec3(torsoW * 0.40f, 0.60f, frontZ - 0.02f),
            vec3(0.06f, 0.06f, 0.06f), vec3(1.0f, 0.88f, 0.42f));
    }

    if ((L & character::CoreGlow) != 0u) {
        const vec3 core = glm::min(accent * 1.10f + vec3(0.15f), vec3(1.0f));
        add(torsoRoot, vec3(0.0f, 0.33f, frontZ + 0.025f),
            vec3(0.17f, 0.17f, 0.055f), vec3(0.08f, 0.08f, 0.10f));
        add(torsoRoot, vec3(0.0f, 0.33f, frontZ + 0.060f),
            vec3(0.11f, 0.11f, 0.045f), core);
    }

    if ((L & character::Chains) != 0u) {
        const vec3 chainColor(0.34f, 0.35f, 0.38f);
        for (int i = 0; i <= 6; ++i) {
            const float t = static_cast<float>(i) / 6.0f;
            add(torsoRoot, vec3((-0.22f + 0.44f * t) * torsoScaleX,
                                0.46f - 0.36f * t, frontZ + 0.038f),
                vec3(0.060f, 0.035f, 0.035f), chainColor,
                vec3(0.0f, 0.0f, (i & 1) ? 45.0f : -45.0f));
        }
    }

    if ((L & character::Ears) != 0u) {
        for (float side : {-1.0f, 1.0f}) {
            add(headRoot, vec3(side * 0.11f, 0.33f, 0.0f),
                vec3(0.085f, 0.18f, 0.07f), baseColor * 0.80f,
                vec3(0.0f, 0.0f, -side * 18.0f));
        }
    }

    if ((L & character::Jaws) != 0u) {
        add(headRoot, vec3(0.0f, 0.105f, 0.205f),
            vec3(0.22f, 0.11f, 0.22f), baseColor * 1.08f);
        add(headRoot, vec3(0.0f, 0.015f, 0.215f),
            vec3(0.20f, 0.065f, 0.21f), baseColor * 0.72f);
        for (int i = -1; i <= 1; ++i) {
            add(headRoot, vec3(static_cast<float>(i) * 0.065f, 0.058f, 0.318f),
                vec3(0.032f, 0.075f, 0.030f), boneColor);
            add(headRoot, vec3(static_cast<float>(i) * 0.055f, 0.028f, 0.290f),
                vec3(0.026f, 0.050f, 0.026f), boneColor * 0.88f);
        }
        add(headRoot, vec3(0.0f, 0.12f, 0.322f),
            vec3(0.055f, 0.040f, 0.030f), faceColor);
    }

    if ((L & character::Tail) != 0u) {
        add(root, vec3(0.0f, 0.42f, -0.22f),
            vec3(0.075f, 0.075f, 0.42f), baseColor * 0.80f, vec3(25.0f, 0, 0));
        add(root, vec3(0.0f, 0.55f, -0.43f),
            vec3(0.060f, 0.060f, 0.24f), baseColor * 0.70f, vec3(42.0f, 0, 0));
    }

    if ((L & character::HowlMaw) != 0u) {
        const vec3 mouthGlow = glm::min(accent * 0.90f + vec3(0.14f), vec3(1.0f));
        add(headRoot, vec3(0.0f, 0.085f, 0.165f),
            vec3(0.26f, 0.22f, 0.060f), faceColor);
        add(headRoot, vec3(0.0f, 0.225f, 0.18f),
            vec3(0.24f, 0.055f, 0.08f), baseColor * 1.10f);
        add(headRoot, vec3(0.0f, -0.065f, 0.18f),
            vec3(0.24f, 0.060f, 0.10f), baseColor * 0.88f);
        for (int i = -1; i <= 1; ++i) {
            add(headRoot, vec3(static_cast<float>(i) * 0.08f, 0.185f, 0.195f),
                vec3(0.035f, 0.075f, 0.035f), boneColor);
            add(headRoot, vec3(static_cast<float>(i) * 0.08f, -0.025f, 0.195f),
                vec3(0.032f, 0.065f, 0.032f), boneColor);
        }
        add(headRoot, vec3(0.0f, 0.095f, 0.195f),
            vec3(0.11f, 0.10f, 0.020f), mouthGlow);
    }

    if ((L & character::Hair) != 0u) {
        const vec3 hair = glm::min(baseColor * 0.65f + vec3(0.35f, 0.32f, 0.42f),
                                   vec3(1.0f));
        for (float side : {-1.0f, 1.0f}) {
            add(headRoot, vec3(side * 0.17f, 0.07f, -0.03f),
                vec3(0.08f, 0.55f, 0.14f), hair, vec3(8.0f, 0.0f, side * 6.0f));
            add(headRoot, vec3(side * 0.20f, -0.08f, -0.08f),
                vec3(0.06f, 0.50f, 0.12f), hair * 0.88f,
                vec3(12.0f, 0.0f, side * 8.0f));
        }
        add(headRoot, vec3(0.0f, 0.02f, -0.18f),
            vec3(0.26f, 0.62f, 0.060f), hair * 0.80f, vec3(10.0f, 0, 0));
        add(headRoot, vec3(0.0f, 0.275f, 0.14f),
            vec3(0.32f, 0.070f, 0.08f), hair * 0.95f);
    }

    if ((L & character::Harness) != 0u) {
        const vec3 leather(0.30f, 0.20f, 0.12f);
        add(torsoRoot, vec3(0.0f, 0.11f, 0.0f),
            vec3(torsoW + 0.035f, 0.085f, torsoD + 0.035f), leather);
        add(torsoRoot, vec3(0.0f, 0.34f, frontZ + 0.035f),
            vec3(torsoW * 0.86f, 0.060f, 0.035f), leather * 1.15f,
            vec3(0.0f, 0.0f, 34.0f));
        add(torsoRoot, vec3(0.0f, 0.34f, frontZ + 0.040f),
            vec3(torsoW * 0.86f, 0.055f, 0.030f), leather * 0.85f,
            vec3(0.0f, 0.0f, -34.0f));
        add(torsoRoot, vec3(0.0f, 0.44f, -frontZ - 0.11f),
            vec3(0.26f, 0.24f, 0.16f), leather * 0.90f);
        add(torsoRoot, vec3(0.0f, 0.60f, -frontZ - 0.11f),
            vec3(0.15f, 0.14f, 0.14f), baseColor * 0.72f);
        add(torsoRoot, vec3(0.0f, 0.77f, -frontZ - 0.11f),
            vec3(0.12f, 0.065f, 0.12f), accent * 0.78f);
    }

    if ((L & character::GlowEyes) != 0u) {
        add(headRoot, vec3(-0.075f, 0.19f, 0.160f),
            vec3(0.052f, 0.045f, 0.012f), accent);
        add(headRoot, vec3( 0.075f, 0.19f, 0.160f),
            vec3(0.052f, 0.045f, 0.012f), accent);
    }

    if ((L & character::Crown) != 0u) {
        const vec3 crownColor(0.78f, 0.62f, 0.20f);
        add(headRoot, vec3(0.0f, 0.31f, 0.0f),
            vec3(0.34f, 0.055f, 0.34f), crownColor);
        for (int i = -1; i <= 1; ++i) {
            add(headRoot, vec3(static_cast<float>(i) * 0.115f, 0.365f, 0.0f),
                vec3(0.055f, 0.13f, 0.055f), crownColor * 1.08f);
        }
        add(headRoot, vec3(0.0f, 0.32f, 0.172f),
            vec3(0.075f, 0.075f, 0.035f), accent);
    }

    if ((L & character::Staff) != 0u) {
        const vec3 wood(0.32f, 0.22f, 0.14f);
        add(root, vec3(-0.42f, 0.76f, 0.10f),
            vec3(0.050f, 1.46f, 0.050f), wood);
        add(root, vec3(-0.42f, 1.52f, 0.10f),
            vec3(0.115f, 0.115f, 0.115f), accent * 0.92f);
        add(root, vec3(-0.42f, 1.39f, 0.10f),
            vec3(0.14f, 0.035f, 0.050f), boneColor);
    }
}

} // namespace humanoid

#endif // HUMANOID_HPP
