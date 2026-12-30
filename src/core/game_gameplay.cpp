#include "game.hpp"
#include "../game/local_bots.hpp"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <spatialkit/geometry.hpp>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <cmath>
#include <limits>
#include <GLFW/glfw3.h>
#include <array>

namespace {

// Gameplay works in GLM; SpatialKit deliberately has its own tiny math types
// so it stays engine-agnostic. These two helpers are the only bridge.
inline spatialkit::Vec3 toSpatial(const glm::vec3& value) {
    return spatialkit::Vec3(value.x, value.y, value.z);
}

inline glm::vec3 toGlm(const spatialkit::Vec3& value) {
    return glm::vec3(value.x, value.y, value.z);
}

} // namespace

// ---------------------------------------------------------------------------
// Player body: one box shared by rendering and hit detection. Positions are
// feet positions, so a body standing at `feet` spans from the ground up to
// bodyHeight and the camera sits eyeHeight above it.
// ---------------------------------------------------------------------------

void Game::bodyBox(const glm::vec3& feet, glm::vec3& boxMin, glm::vec3& boxMax,
                   float height) {
    const float half = bodyWidth * 0.5f;
    boxMin = glm::vec3(feet.x - half, feet.y, feet.z - half);
    boxMax = glm::vec3(feet.x + half, feet.y + height, feet.z + half);
}

float Game::distanceToBody(const glm::vec3& point, const glm::vec3& feet, float height) {
    glm::vec3 boxMin, boxMax;
    bodyBox(feet, boxMin, boxMax, height);
    // Distance from the point to an axis-aligned box (0 when inside it).
    const glm::vec3 d = glm::max(glm::max(boxMin - point, point - boxMax), glm::vec3(0.0f));
    return glm::length(d);
}

bool Game::pointHitsBody(const glm::vec3& point, const glm::vec3& feet, float slack,
                         float height) {
    return distanceToBody(point, feet, height) <= slack;
}

Game::ProjectileSweepHit Game::sweepProjectileAgainstBody(const glm::vec3& from,
                                                          const glm::vec3& to,
                                                          const glm::vec3& feet,
                                                          float radius,
                                                          float height) {
    ProjectileSweepHit result;

    glm::vec3 boxMin, boxMax;
    bodyBox(feet, boxMin, boxMax, height);

    // Fatten the body by the projectile radius. This is where the old
    // `bodyHitSlack` lives now, and it makes the swept test tolerant of
    // near-misses without ever skipping the segment in between frames.
    const glm::vec3 margin(radius, radius, radius);
    const spatialkit::AABB body{toSpatial(boxMin - margin),
                                toSpatial(boxMax + margin)};

    const spatialkit::RayHit hit =
        spatialkit::intersectSegmentAABB(toSpatial(from), toSpatial(to), body);
    if (!hit.hit) {
        return result;
    }

    result.hit = true;
    result.t = hit.t;
    result.point = toGlm(hit.point);
    return result;
}

glm::vec3 Game::projectileSegmentStart(const Projectile& projectile) const {
    for (int i = 0; i < MAX_PROJECTILES; ++i) {
        if (&projectiles[i] != &projectile) continue;
        // createProjectile() seeds this slot with the spawn position and every
        // map check refreshes it, so it is always the start of the current
        // frame's segment, including the very first frame after spawning.
        return projectilePrevPos[i];
    }
    return projectile.position;
}

// ---------------------------------------------------------------------------
// Player body collision
//
// The player is a rigid box from the toes to the head (feet position + body
// size), not a point with a radius. Map geometry collides with the whole box:
// a floating slab at knee height stops the body whether it hits the toes, the
// legs, the torso or the head. Box-vs-block tests run on the map's block grid
// (Map::boxOverlapsBlock), so this costs the same as the old point test.
// ---------------------------------------------------------------------------

float Game::bodyHeightForStance(uint8_t stance) {
    switch (stance) {
        case 1:  return crouchBodyHeight;
        case 2:  return proneBodyHeight;
        default: return bodyHeight;
    }
}

float Game::eyeHeightForStance(uint8_t stance) {
    switch (stance) {
        case 1:  return crouchEyeHeight;
        case 2:  return proneEyeHeight;
        default: return eyeHeight;
    }
}

float Game::currentEyeHeight() const {
    return eyeHeightForStance(static_cast<uint8_t>(stance_));
}

float Game::currentBodyHeight() const {
    return bodyHeightForStance(static_cast<uint8_t>(stance_));
}

float Game::currentBodyCenterHeight() const {
    return currentBodyHeight() * 0.5f;
}

void Game::stanceBodyLocalBox(uint8_t stance, glm::vec3& boxMin, glm::vec3& boxMax) {
    const float half = bodyWidth * 0.5f;
    boxMin = glm::vec3(-half, 0.0f, -half);
    if (stance == 2) {
        // A prone body lies along local Z: torso/head forward of the feet and
        // legs trailing just behind them.
        boxMin = glm::vec3(-half, 0.0f, -0.9f);
        boxMax = glm::vec3(half, proneBodyHeight, 1.2f);
    } else {
        boxMax = glm::vec3(half, bodyHeightForStance(stance), half);
    }
}

glm::vec3 Game::worldToBodyLocal(const glm::vec3& point, const glm::vec3& feet,
                                 float yawDeg) {
    const float yaw = glm::radians(yawDeg);
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    const glm::vec3 d = point - feet;
    return glm::vec3(d.x * (-sy) + d.z * cy, d.y,
                     d.x * cy + d.z * sy);
}

glm::vec3 Game::bodyLocalToWorld(const glm::vec3& local, const glm::vec3& feet,
                                 float yawDeg) {
    const float yaw = glm::radians(yawDeg);
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    return feet + glm::vec3(local.x * (-sy) + local.z * cy, local.y,
                            local.x * cy + local.z * sy);
}

float Game::distanceToStanceBody(const glm::vec3& point, const glm::vec3& feet,
                                 float yawDeg, uint8_t stance) {
    glm::vec3 boxMin, boxMax;
    stanceBodyLocalBox(stance, boxMin, boxMax);
    const glm::vec3 local = worldToBodyLocal(point, feet, yawDeg);
    const glm::vec3 d = glm::max(glm::max(boxMin - local, local - boxMax),
                                 glm::vec3(0.0f));
    return glm::length(d);
}

Game::ProjectileSweepHit Game::sweepProjectileAgainstStanceBody(
    const glm::vec3& from, const glm::vec3& to, const glm::vec3& feet,
    float yawDeg, float radius, uint8_t stance) {
    ProjectileSweepHit result;

    glm::vec3 boxMin, boxMax;
    stanceBodyLocalBox(stance, boxMin, boxMax);
    const glm::vec3 margin(radius, radius, radius);
    const spatialkit::AABB body{toSpatial(boxMin - margin),
                                toSpatial(boxMax + margin)};

    const glm::vec3 localFrom = worldToBodyLocal(from, feet, yawDeg);
    const glm::vec3 localTo = worldToBodyLocal(to, feet, yawDeg);
    const spatialkit::RayHit hit =
        spatialkit::intersectSegmentAABB(toSpatial(localFrom), toSpatial(localTo), body);
    if (!hit.hit) return result;

    result.hit = true;
    result.t = hit.t;
    result.point = bodyLocalToWorld(toGlm(hit.point), feet, yawDeg);
    return result;
}

bool Game::bodyFitsHeight(const glm::vec3& feet, float height) const {
    if (!currentMap) return true;
    const float half = bodyWidth * 0.5f;
    const glm::vec3 mn(feet.x - half, feet.y, feet.z - half);
    const glm::vec3 mx(feet.x + half, feet.y + height, feet.z + half);
    return !currentMap->boxOverlapsBlock(mn, mx);
}

bool Game::canStandAtPlayer() const {
    return bodyFitsHeight(playerPos, bodyHeight);
}

void Game::bodyBounds(const glm::vec3& feet, glm::vec3& mn, glm::vec3& mx) const {
    const float half = bodyWidth * 0.5f;
    mn = glm::vec3(feet.x - half, feet.y, feet.z - half);
    mx = glm::vec3(feet.x + half, feet.y + currentBodyHeight(), feet.z + half);
}

bool Game::bodyBlockedAt(const glm::vec3& feet) const {
    if (!currentMap) return false;
    glm::vec3 mn, mx;
    bodyBounds(feet, mn, mx);
    if (currentMap->boxOverlapsBlock(mn, mx)) return true;
    return bodyBoxOverlapsVehicle(mn, mx);
}

bool Game::resolveBodyPenetration(glm::vec3& feet) const {
    if (!currentMap) return false;
    if (!bodyBlockedAt(feet)) return true;

    // A body can end up marginally inside a low side wall after descending
    // stairs while overhanging it. Lifting onto the wall top leaves the same
    // corner overlap on the next step, so search a small horizontal ring for
    // the closest clear position instead. Height is kept, then the normal
    // ground step settles the feet on the surface below.
    const glm::vec3 origin = feet;
    for (int ring = 1; ring <= 24; ++ring) {
        const float radius = static_cast<float>(ring) * 0.04f;
        for (int i = 0; i < 16; ++i) {
            const float angle = static_cast<float>(i) * glm::pi<float>() / 8.0f;
            const glm::vec3 candidate = origin +
                glm::vec3(std::cos(angle) * radius, 0.0f,
                          std::sin(angle) * radius);
            if (!bodyBlockedAt(candidate)) {
                feet = candidate;
                return true;
            }
        }
    }
    return false;
}

bool Game::isWalkableSlope(const glm::vec3& normal) {
    return normal.y >= kMaxWalkableSlopeCos;
}

bool Game::groundSurfaceUnderBox(const glm::vec3& min, const glm::vec3& max,
                                 float maxDrop, float maxRise,
                                 float& height, glm::vec3& normal) const {
    if (!currentMap) return false;

    const float rise = std::max(0.0f, maxRise);
    const float drop = std::max(0.0f, maxDrop) + rise;
    if (drop <= 0.0f) return false;

    const float fromY = min.y + rise;
    const glm::vec2 samples[5] = {
        {(min.x + max.x) * 0.5f, (min.z + max.z) * 0.5f},
        {min.x, min.z}, {min.x, max.z}, {max.x, min.z}, {max.x, max.z}
    };

    bool found = false;
    float bestHeight = 0.0f;
    glm::vec3 bestNormal(0.0f, 1.0f, 0.0f);

    for (const glm::vec2& p : samples) {
        const Map::GroundHit hit =
            currentMap->groundSurfaceAt(p.x, p.y, fromY, drop);
        if (!hit.hit) continue;
        if (!found || hit.height > bestHeight) {
            found = true;
            bestHeight = hit.height;
            bestNormal = hit.normal;
        }
    }

    if (!found) return false;
    height = bestHeight;
    normal = bestNormal;
    return true;
}

void Game::movePlayerBody(float dt, const glm::vec3& horizontalSpeed) {
    if (!currentMap) {
        playerPos += playerVelocity * dt;
        return;
    }

    float dx = horizontalSpeed.x * dt;
    float dz = horizontalSpeed.z * dt;
    const float dy = playerVelocity.y * dt;

    // Sub-stepping: no single horizontal step may be longer than a fraction of
    // the thinnest map block, so a fast body cannot pass through a slab
    // between two frames (the box test would then land it inside the slab).
    const float maxStep = 0.3f;
    const int steps = glm::clamp(static_cast<int>(std::ceil(
        std::max(std::abs(dx), std::abs(dz)) / maxStep)), 1, 8);
    dx /= static_cast<float>(steps);
    dz /= static_cast<float>(steps);

    glm::vec3 feet = playerPos;
    glm::vec3 mn, mx;
    bodyBounds(feet, mn, mx);

    // Vertical first (falls land on a surface), then horizontal sliding on the
    // grounded body, then any remaining vertical motion (rising past a ledge).
    // Doing the dominant motion first is what keeps a falling body from
    // catching on the lip of a surface it should land on.
    const bool falling = dy <= 0.0f;
    if (falling) {
        verticalSweep(feet, mn, mx, dy, true);
        for (int i = 0; i < steps; ++i) horizontalSweep(feet, mn, mx, dx, dz);
    } else {
        for (int i = 0; i < steps; ++i) horizontalSweep(feet, mn, mx, dx, dz);
        verticalSweep(feet, mn, mx, dy, false);
    }

    // The box never ends up inside geometry: a final push-out covers corners
    // and the few cases the per-axis moves cannot resolve.
    currentMap->resolveBox(glm::vec3(dx, dy, dz), mn, mx);
    feet = glm::vec3((mn.x + mx.x) * 0.5f, mn.y, (mn.z + mx.z) * 0.5f);

    // The body never leaves the playable volume.
    const glm::vec3 half = currentMap->getDimensions() * 0.5f;
    const float bound = 1.0f;
    feet.x = glm::clamp(feet.x, -half.x + bound, half.x - bound);
    feet.z = glm::clamp(feet.z, -half.z + bound, half.z - bound);
    feet.y = std::max(feet.y, -30.0f);

    playerPos = feet;
}

void Game::horizontalSweep(glm::vec3& feet, glm::vec3& mn, glm::vec3& mx, float dx, float dz) {
    // One axis at a time: X then Z. A blocked axis either steps up onto a low
    // ledge (stairs/kerbs) or stops that component (so sliding along a wall
    // keeps the other). The step-up is what makes the authored staircases
    // walkable without jumping on every stair.
    auto tryMove = [&](int axis, float delta) -> bool {
        if (delta == 0.0f) return true;

        glm::vec3 tmn = mn, tmx = mx;
        if (axis == 0) { tmn.x += delta; tmx.x += delta; }
        else           { tmn.z += delta; tmx.z += delta; }

        glm::vec3 push;
        const bool vehicleBlock = bodyBoxOverlapsVehicle(tmn, tmx);
        if (!vehicleBlock && !currentMap->boxOverlapsBlock(tmn, tmx, push)) {
            mn = tmn; mx = tmx;
        } else if (vehicleBlock) {
            return false;   // solid vehicle hull: cannot step up through it
        } else {
            // Try the same horizontal move lifted onto the real surface there.
            // This covers both stairs and pitched ramps: the surface height is
            // measured from the actual (oriented) top face, not the AABB.
            // Do not require the current footprint to be clear: the front of
            // the body can already touch the low end of a ramp before the step
            // has been taken.
            const bool canStep = !isJumping && playerVelocity.y <= 0.0f;
            if (!canStep) return false;

            float support = 0.0f;
            glm::vec3 normal(0.0f, 1.0f, 0.0f);
            if (!groundSurfaceUnderBox(tmn, tmx, 0.02f, kStepHeight,
                                       support, normal)) {
                return false;
            }
            if (!isWalkableSlope(normal)) return false;
            if (support > mn.y + kStepHeight + 0.02f) return false; // too high

            // A ramp can start exactly at the feet height. Lifting by a small
            // clearance lets the body step onto its low lip even though the
            // sampled surface there is not yet above the current feet.
            const float lift = std::max(0.0f, support - mn.y) + 0.01f;
            glm::vec3 smn = tmn, smx = tmx;
            smn.y += lift;
            smx.y += lift;

            if (currentMap->boxOverlapsBlock(smn, smx, push)) return false;

            mn = smn; mx = smx;
        }

        feet = glm::vec3((mn.x + mx.x) * 0.5f, mn.y, (mn.z + mx.z) * 0.5f);
        return true;
    };

    if (!tryMove(0, dx)) playerVelocity.x = 0.0f;
    if (!tryMove(2, dz)) playerVelocity.z = 0.0f;
}

void Game::verticalSweep(glm::vec3& feet, glm::vec3& mn, glm::vec3& mx, float dy, bool falling) {
    // A vertical move is swept between the start and the target: the body
    // stops on the first surface it reaches in that direction, so a fall can
    // never pass through a slab (and lands without dropping a frame's worth).
    if (falling) {
        float support = mn.y;
        glm::vec3 normal(0.0f, 1.0f, 0.0f);
        if (groundSurfaceUnderBox(mn, mx, -dy + 0.02f, 0.0f, support, normal)) {
            // The body reaches the surface this step: rest exactly on it. This
            // uses the real sloped surface for pitched blocks, so landing on a
            // ramp does not stop at the AABB corner high above it.
            const float lift = support - mn.y + 0.002f;
            mn.y += lift; mx.y += lift;
            playerVelocity.y = 0.0f;
            isJumping = false;
            feet.y = mn.y;
            return;
        }
        if (dy != 0.0f) {
            glm::vec3 tmn = mn, tmx = mx;
            tmn.y += dy; tmx.y += dy;
            glm::vec3 push;
            if (!currentMap->boxOverlapsBlock(tmn, tmx, push)) {
                mn = tmn; mx = tmx;
            } else {
                playerVelocity.y = 0.0f;      // entered geometry: stop here
            }
        }
    } else if (dy > 0.0f) {
        // ceilingHeight() returns the top of the searched range when nothing
        // is above within reach (mx.y + maxRise); anything below that is real.
        const float ceiling = currentMap->ceilingHeight(mn, mx, dy + 0.05f);
        if (ceiling < mx.y + 0.01f) {
            // Already touching a surface above the head: stop.
            playerVelocity.y = 0.0f;
        } else if (ceiling - mx.y <= dy + 0.02f) {
            // The head reaches the surface this step: stop right under it.
            const float lift = ceiling - mx.y;
            if (lift > 0.0f) { mn.y += lift; mx.y += lift; }
            playerVelocity.y = 0.0f;
        } else {
            glm::vec3 tmn = mn, tmx = mx;
            tmn.y += dy; tmx.y += dy;
            glm::vec3 push;
            if (!currentMap->boxOverlapsBlock(tmn, tmx, push)) {
                mn = tmn; mx = tmx;
            } else {
                playerVelocity.y = 0.0f;
            }
        }
    }
    feet.y = mn.y;
}

// ---------------------------------------------------------------------------
// Safe placement: spawn points and "get me out of geometry" both end here, so
// a body never starts inside a block. The spot is searched near the requested
// point (up onto the surface first, then around it), and always rests on a
// floor rather than floating.
// ---------------------------------------------------------------------------

bool Game::placeAtSafePosition(glm::vec3& feet, float searchRadius) const {
    if (!currentMap) return false;

    const float half = bodyWidth * 0.5f;   // body collision half-extent

    // A body is usable when it is not inside geometry and not buried under a
    // surface it overlaps (i.e. its feet are below the top of a block it
    // stands in - the slab above such a surface would catch it next frame).
    auto usable = [&](const glm::vec3& p) {
        float floorTop;
        if (currentMap->getFloorBelow(p, half, 1.5f, floorTop) && floorTop > p.y + 0.02f) {
            return false;
        }
        return !bodyBlockedAt(p);
    };

    // Ordered candidates around the requested point:
    //   1. the requested spot itself (resting on the floor below it),
    //   2. up a few steps (out of a raised block or a pit),
    //   3. rings around it (overlapping a block side or a corner),
    //   4. the same rings lifted by one step (on top of a cover block).
    std::vector<glm::vec3> candidates;
    candidates.push_back(feet);
    for (float lift : {0.6f, 1.2f, 2.0f}) {
        candidates.push_back(feet + glm::vec3(0.0f, lift, 0.0f));
    }
    for (int ring = 1; ring <= 3; ++ring) {
        const float r = searchRadius * static_cast<float>(ring) / 3.0f;
        for (int i = 0; i < 8; ++i) {
            const float a = static_cast<float>(i) * glm::pi<float>() * 0.25f;
            const glm::vec3 off(std::cos(a) * r, 0.0f, std::sin(a) * r);
            candidates.push_back(feet + off);
            candidates.push_back(feet + off + glm::vec3(0.0f, 1.2f, 0.0f));
        }
    }

    for (glm::vec3 p : candidates) {
        // Resting on the floor below the candidate.
        glm::vec3 rested = p;
        if (currentMap->getFloorBelow(p, half, 100.0f, rested.y) && usable(rested)) {
            feet = rested;
            return true;
        }
        // Not restable: a body already standing in a room keeps its height.
        if (usable(p)) {
            feet = p;
            return true;
        }
    }
    return false;
}

bool Game::getRemotePlayerFeet(uint32_t id, glm::vec3& feet) const {
    for (int i = 0; i < MAX_REMOTE_PLAYERS; i++) {
        if (remotePlayers[i].active && remotePlayers[i].id == id) {
            feet = remotePlayers[i].position;   // network packets carry feet
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Damage without a projectile (blasts, falling). Same rules everywhere: no
// damage while already dead, death is resolved once, and the server is told
// so it can respawn the victim. Simply touching another body never hurts.
// ---------------------------------------------------------------------------

void Game::applyPlayerDamage(float damage, ammo::Type ammoType) {
    if (isDead || damage <= 0.0f || spawnProtectionTimer_ > 0.0f) return;
    if (opInfiniteHealth_) {
        playerHealth = playerMaxHealth;
        return;
    }
    if (activeVehicle_ >= 0 && activeVehicle_ < vehicleCount_ &&
        vehiclesAvailable()) {
        const vehicles::Vehicle& v = vehicleList_[activeVehicle_];
        const vehicles::Spec& sp = vehicles::spec(v.type);
        const glm::vec3 forward = vehicles::forwardDir(v.yaw);
        const glm::vec3 hit = v.position + glm::vec3(0.0f, sp.height * 0.45f, 0.0f) +
                              forward * (sp.halfLength * 0.2f);
        applyVehicleDamage(activeVehicle_, damage, ammoType, hit - forward,
                           hit, -forward, true);
        return;
    }

    // Online the server owns armor too (health arrives in PlayerState), so
    // only the offline damage path applies the local vest.
    if (!isConnectedToServer()) absorbArmor(damage, ammoType);
    damage *= roleIncomingDamageScale();
    if (damage <= 0.0f) return;
    // Taking a hit (or a nearby blast) shakes the aim; weapon control recovers
    // after a short delay. Rubber / bean-bag rounds suppress much harder.
    registerSuppression(std::min(0.45f, 0.15f + damage * 0.004f +
                                           ammo::suppression(ammoType)));
    playerHealth -= damage;
    damageEffectTime = std::max(damageEffectTime, 1.0f);
    playSoundEffect("player_damage", playerPos + glm::vec3(0.0f, currentEyeHeight(), 0.0f), 0.9f);
    reportLocalDamage(damage);

    std::cout << "Player hit! Health: " << playerHealth << "/" << playerMaxHealth << std::endl;

    if (playerHealth <= 0.0f) {
        playerHealth = 0.0f;
        dieLocally();
    }
}

void Game::reportLocalDamage(float damage, uint8_t weaponId) {
    // Damage resolved on this client (own grenade, falling) is sent
    // against ourselves. The server keeps the authoritative health/death; the
    // victim's client would otherwise die locally while the server and the
    // other clients still saw a living player.
    if (damage <= 0.0f) return;
    if (!networkClient || !networkClient->isConnected()) return;
    const uint32_t self = networkClient->getClientId();
    if (self == 0) return;
    const float capped = std::min(damage, 65535.0f);
    networkClient->sendPlayerDamage(self, static_cast<uint16_t>(capped), weaponId);
}

void Game::dieLocally() {
    if (isDead) return;
    if (droneRemoteOpen_) closeDroneRemote();
    // Medic Revive Stim: one emergency self-revive per round.
    if (roleSelectionEnabled() && localRole_ == roles::MEDIC &&
        hasRoleItem(economy::ITEM_ROLE_REVIVE_STIM) && reviveStimUsed_ < 1) {
        ++reviveStimUsed_;
        playerHealth = std::min(playerMaxHealth, 50.0f);
        playerBurnTime_ = 0.0f;
        playerBurnDps_ = 0.0f;
        spawnProtectionTimer_ = 1.0f;
        damageEffectTime = 0.5f;
        playUiSound("pickup");
        return;
    }
    if (pilotingDrone()) exitDronePilot();
    isDead = true;
    // CS-style round loss: the next round starts with pistol + knife. Money
    // and the loss bonus are untouched. The flag is consumed by the next
    // resetGame()/round start.
    if (isEconomyMode()) diedThisRound_ = true;
    // A death that happens while a menu page is open (the match keeps running
    // on the server) must not close that menu or show the death screen. Keep
    // the player in the match; the respawn happens on return to the round.
    const bool inMenu = isInMatchMenu();
    deaths_++;
    // Team kill counters only exist in Team Deathmatch. Bomb Defusal's team
    // scores are ROUND wins and must never be overwritten with kill counts.
    if (currentGameMode == TEAM_VS_TEAM) {
        if (localBots_) {
            localBots_->recordPlayerDeath(playerTeam & 1);
            teamAScore_ = localBots_->teamAKills();
            teamBScore_ = localBots_->teamBKills();
        } else if (playerTeam == 0) {
            ++teamBScore_;
        } else {
            ++teamAScore_;
        }
    }
    checkMatchEnd();
    playerVelocity = glm::vec3(0.0f);
    // A dying player cannot finish planting/defusing.
    isPlanting = false;
    isDefusing = false;
    plantProgress = 0.0f;
    defuseProgress = 0.0f;
    stance_ = STANCE_STANDING;
    eyeHeightCurrent_ = eyeHeight;
    playSoundEffect("player_death", playerPos + glm::vec3(0.0f, currentEyeHeight(), 0.0f));

    if (bombDefusalMode) {
        // Dead in a round-based mode: spectate until the next round. In a menu
        // this stays hidden behind the menu and is picked up on return.
        spectatorMode = true;
        std::cout << "Player died! Entering spectator mode." << std::endl;
    } else if (!inMenu) {
        gameState = DEAD;
    }

    // The server keeps the authoritative health: it sees health 0 and puts us
    // back at a spawn point (and broadcasts the respawned state to everyone).
    if (networkClient && networkClient->isConnected()) {
        const glm::vec3 eye = playerPos + glm::vec3(0.0f, currentEyeHeight(), 0.0f);
        networkClient->sendPlayerInput(0.0f, 0.0f, camera.Yaw, camera.Pitch, false, false,
                                       static_cast<uint8_t>(currentWeapon),
                                       eye.x, eye.y, eye.z, false,
                                       static_cast<uint8_t>(currentGameMode),
                                       static_cast<uint8_t>(matchFormat_),
                                       static_cast<uint8_t>(stance_),
                                       inMenu);
    }
    std::cout << "Player defeated!" << std::endl;
}

void Game::respawnLocally() {
    respawnPending_ = false;
    // Co-op Undead respawns keep the shared wave / enemies and the player's
    // bought loadout; only the body, ammo and temporary effects reset.
    preserveUndeadOnRespawn_ = isUndeadMode() && networkClient &&
                               networkClient->isConnected();
    resetGame();
    preserveUndeadOnRespawn_ = false;
    // A fresh respawn cannot be hit for one second (the server enforces the
    // same window for PvP; this also covers local damage sources).
    spawnProtectionTimer_ = kSpawnProtectionSeconds;
    // resetGame() also rebuilds the practice bots; they have no place in a
    // networked match (other players are the opponents there).
    if (networkClient && networkClient->isConnected()) {
        clearBots();
        // Our own state packets are ignored (we control ourselves), but the
        // inputs that follow carry the new spawn position to the server.
        std::cout << "Respawned" << std::endl;
    }
}

void Game::clearBots() {
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemies[i].active = false;
        enemies[i].alive  = false;
        enemies[i].undeadKind = undead::WALKER;
        enemies[i].undeadActor = false;
        enemies[i].maxHealth = 50.0f;
        enemies[i].attackCooldown = 0.0f;
        enemies[i].navPath.clear();
        enemies[i].navIndex = 0;
        enemies[i].verticalVelocity = 0.0f;
        enemies[i].stuckTimer = 0.0f;
        enemies[i].revealStationaryTime = 0.0f;
        enemies[i].revealBlinkTime = -1.0f;
        enemies[i].wanderTimer = 0.0f;
        enemies[i].wanderSide = 1.0f;
    }
    activeEnemies = 0;
}

void Game::updatePlayerPhysics(float deltaTime) {
    // AUTOMATIC UNSTUCK: if the body is inside a solid block (spawned in
    // geometry, or pushed into it), move it out to a safe spot. Only a body
    // that is really overlapping geometry triggers this - standing on a
    // floor does not (see bodyBlockedAt).
    if (!isDead && bodyBlockedAt(playerPos)) {
        const glm::vec3 before = playerPos;
        bool resolved = resolveBodyPenetration(playerPos);
        if (!resolved) resolved = placeAtSafePosition(playerPos);
        if (resolved) {
            std::cout << "UNSTUCK: moved from (" << before.x << ", " << before.y << ", "
                      << before.z << ") to (" << playerPos.x << ", " << playerPos.y << ", "
                      << playerPos.z << ")" << std::endl;
        }
        playerVelocity = glm::vec3(0.0f, 0.0f, 0.0f);
        playerDamageCooldown = std::max(playerDamageCooldown, 0.25f);
    }
    
    // Check for death by falling. A dead player is not falling again: the
    // respawn code (or the death screen) owns the body until it comes back.
    if (playerPos.y < -20.0f && !isDead) {
        if (opInfiniteHealth_) {
            placeAtSafePosition(playerPos);
            playerVelocity = glm::vec3(0.0f);
        } else {
            playerHealth = 0.0f;
            std::cout << "Player fell out of the world and died!" << std::endl;
            reportLocalDamage(100.0f);
            dieLocally();
            return;
        }
    }
    
    // ── Ground state ────────────────────────────────────────────────────────
    // isOnGround() is decided from where the body is *before* the gravity step,
    // so the jump pressed this frame can still act (the input runs before the
    // physics). The state is refreshed below from where the body ends up.
    const float feetBefore = playerPos.y;
    const bool groundedBefore = isOnGround();

    // Apply gravity
    playerVelocity.y -= 9.8f * deltaTime;

    // Horizontal speed comes from the input (processGameInput set it); the
    // vertical speed comes from gravity and jumps. Downhill momentum from a
    // steep slope is added on top of the input.
    const glm::vec3 horizontal(playerVelocity.x + slopeSlideVelocity_.x, 0.0f,
                               playerVelocity.z + slopeSlideVelocity_.z);
    movePlayerBody(deltaTime, horizontal);

    // ── Slopes / ramps ──────────────────────────────────────────────────────
    // Follow the real surface under the body. Walkable ramps (up to 40 deg)
    // snap the feet up/down so they can be climbed; steeper faces are not
    // support, and accelerate the body downhill.
    {
        glm::vec3 gmn, gmx;
        bodyBounds(playerPos, gmn, gmx);

        float support = 0.0f;
        glm::vec3 groundNormal(0.0f, 1.0f, 0.0f);
        bool steepContact = false;
        // Large step-follow is for walking. A fast fall must not snap down by
        // half a metre just because the floor came within the step range; the
        // vertical sweep already lands it continuously.
        const bool walking = groundedBefore && playerVelocity.y > -1.5f;
        const float rise = walking ? kStepHeight : 0.02f;
        const float drop = walking ? kStepHeight : 0.02f;

        if (!isJumping && playerVelocity.y <= 0.0f &&
            groundSurfaceUnderBox(gmn, gmx, drop, rise, support, groundNormal)) {
            const float gap = playerPos.y - support;
            if (gap <= drop + 0.02f && gap >= -rise - 0.02f) {
                if (isWalkableSlope(groundNormal)) {
                    playerPos.y = support + 0.002f;
                    playerVelocity.y = 0.0f;
                    isJumping = false;
                } else {
                    // Too steep to stand on: stay on the surface and slide.
                    steepContact = true;
                    playerPos.y = support + 0.002f;
                    playerVelocity.y = 0.0f;
                    isJumping = false;

                    glm::vec3 downhill(groundNormal.x, 0.0f, groundNormal.z);
                    const float len = glm::length(downhill);
                    if (len > 1.0e-4f) {
                        downhill /= len;
                        const float sinSlope = std::sqrt(std::max(
                            0.0f, 1.0f - groundNormal.y * groundNormal.y));
                        slopeSlideVelocity_ += downhill * (9.8f * sinSlope * deltaTime);
                        const float speed = glm::length(slopeSlideVelocity_);
                        const float maxSlideSpeed = 7.0f;
                        if (speed > maxSlideSpeed) {
                            slopeSlideVelocity_ *= maxSlideSpeed / speed;
                        }
                    }
                }
            }
        }

        // Flat ground / air: drop the downhill momentum quickly instead of
        // letting the player coast forever after a ramp.
        if (!steepContact) {
            slopeSlideVelocity_ *= std::exp(-6.0f * deltaTime);
            if (glm::length(slopeSlideVelocity_) < 0.03f) {
                slopeSlideVelocity_ = glm::vec3(0.0f);
            }
        }
    }

    // Descending onto stairs next to a low side wall can lower the body into
    // the wall's side. Resolve horizontally immediately instead of letting
    // the next frame's UNSTUCK lift it onto the wall top (which used to loop).
    if (!isDead && bodyBlockedAt(playerPos)) {
        if (!resolveBodyPenetration(playerPos)) {
            placeAtSafePosition(playerPos);
        }
    }

    // Standing after this frame: the feet rest on a surface (at most a small
    // step below them) and the body is not falling.
    const bool onGround = isOnGround();

    // Debug output
    static int frameCount = 0;
    if (frameCount++ % 120 == 0) {
        std::cout << "Physics - Pos: (" << playerPos.x << ", " << playerPos.y << ", " << playerPos.z 
                  << ") Vel: (" << playerVelocity.x << ", " << playerVelocity.y << ", " << playerVelocity.z 
                  << ") - " << (onGround ? "ON GROUND" : "IN AIR/FALLING") << std::endl;
    }
    
    // Update the eye height towards the stance (crouch / prone). The camera
    // follows the body exactly in X/Z; only the vertical eye offset eases, so
    // going prone does not snap the view to the floor in one frame.
    const float targetEye = currentEyeHeight();
    const float eyeBlend = 1.0f - std::exp(-deltaTime * 16.0f);
    eyeHeightCurrent_ += (targetEye - eyeHeightCurrent_) * eyeBlend;
    if (std::abs(eyeHeightCurrent_ - targetEye) < 0.005f) {
        eyeHeightCurrent_ = targetEye;
    }

    // Walking up stairs/kerbs snaps the body up by a whole step. Keep the
    // camera a little behind that vertical snap (visual only) so continuous
    // stairs do not jolt the view, then ease it back out.
    const float feetDelta = playerPos.y - feetBefore;
    if (groundedBefore && !isJumping &&
        std::abs(feetDelta) > 0.08f &&
        std::abs(feetDelta) <= kStepHeight + 0.05f) {
        stepSmoothOffset_ -= feetDelta;
        stepSmoothOffset_ = glm::clamp(stepSmoothOffset_, -kStepHeight, kStepHeight);
    }
    const float stepBlend = 1.0f - std::exp(-deltaTime * 22.0f);
    stepSmoothOffset_ += (0.0f - stepSmoothOffset_) * stepBlend;
    if (std::abs(stepSmoothOffset_) < 0.002f) stepSmoothOffset_ = 0.0f;

    // The camera follows the body exactly. (A smoothed X/Z lag made the map
    // look doubled: the world is drawn once mid-frame with this position and
    // once at the end, so any lag between the two shifted the two copies.)
    camera.Position = glm::vec3(playerPos.x,
                                playerPos.y + eyeHeightCurrent_ + stepSmoothOffset_,
                                playerPos.z);
    camera.updateCameraVectors();
}

// ---------------------------------------------------------------------------
// Ground and landing
// ---------------------------------------------------------------------------

bool Game::isSupportedAt(const glm::vec3& feet) const {
    if (!currentMap) return false;
    // The body rests on the highest real surface under its footprint, up to
    // one small step below the feet (a few millimetres above them are float
    // error after a snap).
    glm::vec3 mn, mx;
    bodyBounds(feet, mn, mx);
    float support = feet.y;
    glm::vec3 normal(0.0f, 1.0f, 0.0f);
    if (!groundSurfaceUnderBox(mn, mx, kGroundSnap + 0.02f, 0.02f,
                               support, normal)) {
        return false;
    }
    return isWalkableSlope(normal) &&
           support <= feet.y + 0.02f && feet.y - support <= kGroundSnap + 0.02f;
}

bool Game::isTouchingFloor() const {
    if (isDead || !currentMap || playerVelocity.y > 0.0f) return false;
    if (bodyBlockedAt(playerPos)) return false;
    glm::vec3 mn, mx;
    bodyBounds(playerPos, mn, mx);
    float support = playerPos.y;
    glm::vec3 normal(0.0f, 1.0f, 0.0f);
    if (!groundSurfaceUnderBox(mn, mx, 0.02f, 0.02f, support, normal)) {
        return false;
    }
    return isWalkableSlope(normal) &&
           support <= playerPos.y + 0.02f &&
           playerPos.y - support <= 0.05f;
}

void Game::registerSuppression(float amount) {
    if (amount <= 0.0f) return;
    // Marksman STEADY AIM ignores suppression for its duration.
    if (roleSteadyAimActive()) return;
    // Juggernaut is harder to shake under fire.
    if (roleSelectionEnabled() && localRole_ == roles::JUGGERNAUT) {
        amount *= 0.55f;
    }
    weaponControl_ = glm::clamp(weaponControl_ - amount, 0.15f, 1.0f);
    weaponControlDelay_ = 1.1f;
}

float Game::effectiveWeaponControl() const {
    if (roleSteadyAimActive()) return 1.0f;
    const float sprint = 1.0f - 0.35f * glm::clamp(sprintBloom_, 0.0f, 1.0f);
    return glm::clamp(weaponControl_ * sprint, 0.10f, 1.0f);
}

void Game::updateWeaponControl(float deltaTime) {
    if (isDead) {
        weaponControl_ = 1.0f;
        weaponControlDelay_ = 0.0f;
        return;
    }
    if (weaponControlDelay_ > 0.0f) {
        weaponControlDelay_ -= deltaTime;
        return;
    }
    if (weaponControl_ < 1.0f) {
        weaponControl_ = std::min(1.0f, weaponControl_ + deltaTime * 0.6f);
    }
}

bool Game::isOnGround() const {
    return !isDead && currentMap != nullptr && playerVelocity.y <= 0.0f &&
           !bodyBlockedAt(playerPos) && isSupportedAt(playerPos);
}

void Game::handleJump() {
    // A jump only starts from the ground: standing on a surface, and not still
    // rising from the previous jump. isJumping guards the air; the strict
    // floor check is what lets a held jump key jump again on every landing
    // without granting a second jump while the body is still falling.
    if (!isTouchingFloor()) return;
    if (isJumping) return;

    playerVelocity.y = kJumpSpeed * loadoutJumpScale();
    isJumping = true;
    playSoundEffect("jump", playerPos, 0.8f);
    std::cout << "Jump triggered! Player y: " << playerPos.y << std::endl;
}

bool Game::createProjectile(const glm::vec3& position, const glm::vec3& velocity,
                            float lifetime, uint32_t owner, int type,
                            ammo::Type ammoType, int fuseMode, float fuseTime) {
    lastCreatedProjectile_ = -1;
    // Find an inactive projectile slot
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        if (!projectiles[i].active) {
            projectiles[i].position = position;
            projectiles[i].velocity = velocity;
            projectiles[i].lifetime = lifetime;
            projectiles[i].active = true;
            projectiles[i].detonated = false;
            projectiles[i].owner = owner;
            projectiles[i].type = type;
            projectiles[i].ammoType = ammo::valid(ammoType) ? ammoType : ammo::FMJ;
            projectiles[i].wallPower = weapon_defs::wallPowerForShot(
                type, static_cast<int>(projectiles[i].ammoType));
            projectiles[i].damageScale = 1.0f;
            projectiles[i].wallsPenetrated = 0;
            projectiles[i].distanceTravelled = 0.0f;
            projectiles[i].isFragment = false;
            projectiles[i].isShrapnel = false;
            projectiles[i].shrapnelDamage = 0.0f;
            projectiles[i].isMine = false;
            projectiles[i].armTimer = 0.0f;
            projectiles[i].age = 0.0f;
            projectiles[i].flameLife = (type == 9) ? lifetime : 0.0f;
            projectiles[i].radius = (type == 9) ? flamethrower::kStartRadius : 0.0f;
            projectiles[i].seed = static_cast<float>(std::rand() % 1000) / 1000.0f;
            projectiles[i].hitMask = 0;
            // Fuse mode: -1 auto = time-fused for thrown HE grenades, impact
            // for everything else. Timed grenades bounce and slide, then
            // explode when their fuse expires.
            const bool timed = (fuseMode < 0) ? (type == 1) : (fuseMode != 0);
            projectiles[i].timeFused = timed;
            float fuse = fuseTime > 0.0f ? fuseTime
                                         : (lifetime > 0.0f ? lifetime : 3.0f);
            projectiles[i].fuseTimer = timed ? fuse : 0.0f;
            projectiles[i].fuseDuration = timed ? fuse : 0.0f;
            projectiles[i].grounded = false;
            projectiles[i].bounces = 0;
            projectiles[i].groundTextureId = -1;

            // Tracer rounds leave a bright reveal where the shot came from.
            // Only other actors' tracers are revealed: the local player does
            // not need a marker for their own muzzle.
            if (type != 9 && ammo::tracer(projectiles[i].ammoType) && owner != 0) {
                uint8_t tracerTeam = 0xFF;
                for (const RemotePlayer& remote : remotePlayers) {
                    if (remote.active && remote.id == owner) {
                        tracerTeam = remote.team;
                        break;
                    }
                }
                addTracerReveal(position, owner, tracerTeam,
                                1.8f * roleTracerRevealScale());
            }

            // Weapon control / suppression: a suppressed or sprinting shooter
            // does not put the round exactly on the crosshair. Relayed shots
            // (owner != 0) are never re-rolled on this client.
            if (owner == 0 &&
                (type == 0 || type == 3 || type == 4 || type == 5 || type == 6)) {
                const float control = effectiveWeaponControl();
                if (control < 0.999f) {
                    // A scope/stock steadies the rifle under suppression too.
                    const float steadiness =
                        currentWeaponInstance ? currentWeaponInstance->recoilScale() : 1.0f;
                    const float cone = (1.0f - control) * 0.045f * steadiness;
                    const float rx = (static_cast<float>(std::rand()) / RAND_MAX * 2.0f - 1.0f) * cone;
                    const float ry = (static_cast<float>(std::rand()) / RAND_MAX * 2.0f - 1.0f) * cone;
                    const float speed = glm::length(velocity);
                    if (speed > 0.0001f) {
                        glm::vec3 dir = glm::normalize(velocity) +
                                        camera.Right * rx + camera.Up * ry;
                        projectiles[i].velocity = glm::normalize(dir) * speed;
                    }
                }
            }

            activeProjectiles++;
            lastCreatedProjectile_ = i;
            // Reset swept-collision tracking state so stale prev positions
            // from a previous projectile in this slot don't cause false collisions.
            projectilePrevPosInitialized[i] = false;
            projectilePrevPos[i] = position;

            // Our own shot: the other clients see exactly this projectile.
            // Relaying the real spawn (instead of letting the server rebuild a
            // shot from the input flags) keeps the type, pellet count and ammo
            // use identical on every client.
            if (owner == 0 && networkClient && networkClient->isConnected()) {
                const float netLifetime = projectiles[i].timeFused
                                              ? projectiles[i].fuseDuration
                                              : lifetime;
                networkClient->sendProjectileSpawn(
                    position, projectiles[i].velocity, netLifetime,
                    static_cast<uint8_t>(type),
                    static_cast<uint8_t>(projectiles[i].ammoType),
                    projectiles[i].timeFused ? 1u : 0u);
            }
            return true;
        }
    }
    return false;
}

void Game::shoot() {
    if (currentWeaponInstance && currentWeaponInstance->canShoot()) {
        // Firing cancels an inspect so the action never gets in the way.
        weaponInspect_ = 0.0f;
        currentWeaponInstance->shoot(this);
        // Weapon viewmodel kick: pistols snap a little, the pump shotgun kicks
        // hard, throwables barely move the hand.
        float kick = 0.45f;
        if (currentWeapon == PUMP_SHOTGUN)      kick = 0.95f;
        else if (currentWeapon == SNIPER)       kick = 1.0f;
        else if (currentWeapon == KNIFE ||
                 currentWeapon == BATTLE_AXE ||
                 currentWeapon == MACE)         kick = 0.12f;
        else if (currentWeapon == LUNGE_MINE)   kick = 0.45f;
        else if (currentWeapon == FLAMETHROWER) kick = 0.06f;  // continuous stream
        else if (currentWeapon == GRENADE_LAUNCHER) kick = 0.85f;
        else if (currentWeapon == GRENADE ||
                 currentWeapon == FLASHBANG ||
                 currentWeapon == SMOKE_GRENADE)    kick = 0.25f;
        if (currentWeaponInstance) kick *= currentWeaponInstance->recoilScale();
        weaponRecoil_ = std::min(1.0f, weaponRecoil_ + kick);
    }
}

void Game::switchWeapon(WeaponType weapon) {
    // Nothing to do if we already hold this weapon (the "Switched to ..." log
    // must not repeat), and never let currentWeapon and currentWeaponInstance
    // drift apart: both are always assigned together in one place below.
    if (currentWeapon == weapon) {
        return;
    }
    // The buy-menu loadout owns which slots exist. Selecting a slot the player
    // does not own (empty primary, no grenade) does nothing.
    if (!weaponOwned(weapon)) {
        playDryFire();
        return;
    }

    // Switching away aborts a magazine swap; the new weapon starts from its
    // current state (a reload does not continue in the background).
    if (weapon != currentWeapon && currentWeaponInstance)
        currentWeaponInstance->cancelReload();

    currentWeapon = weapon;
    weaponSwitch_ = 1.0f;   // lower the old gun / raise the new one
    weaponInspect_ = 0.0f;  // a switch always returns to the normal pose
    if (weapon == PUMP_SHOTGUN || weapon == SNIPER || weapon == RPG ||
        weapon == GATLING_GUN || weapon == FLAMETHROWER ||
        weapon == GRENADE_LAUNCHER) lastPrimary_ = weapon;
    if (weapon == PISTOL || weapon == PRO_PISTOL) lastSidearm_ = weapon;
    if (weapon == GRENADE || weapon == FLASHBANG ||
        weapon == AP_MINE || weapon == SMOKE_GRENADE) lastGrenade_ = weapon;

    // Leaving the sniper cancels a queued bolt rattle from a shot.
    if (weapon != SNIPER) sniperBoltSoundPending_ = false;
    // The gatling barrels always wind back down when you switch away from it.
    if (weapon != GATLING_GUN && gatlingGun) gatlingGun->resetSpin();
    // A weapon switch cancels a running melee animation.
    if (!isMeleeWeapon(weapon)) {
        meleeLight_ = 0.0f;
        meleeHeavy_ = 0.0f;
    }

    switch (weapon) {
        case PISTOL:
            currentWeaponInstance = pistol;
            std::cout << "Switched to Pistol! Ammo: " << (infiniteAmmoMode ? "∞" : std::to_string(pistolAmmo)) << std::endl;
            break;
        case PRO_PISTOL:
            currentWeaponInstance = proPistol;
            std::cout << "Switched to Pro Pistol! Ammo: "
                      << (infiniteAmmoMode ? "∞" : std::to_string(proPistol ? proPistol->getAmmo() : 0))
                      << std::endl;
            break;
        case PUMP_SHOTGUN:
            currentWeaponInstance = shotgun;
            std::cout << "Switched to Pump Shotgun! Ammo: " << (infiniteAmmoMode ? "∞" : std::to_string(shotgunAmmo)) << std::endl;
            break;
        case SNIPER:
            currentWeaponInstance = sniper;
            // Raising the rifle includes working the bolt. It cannot fire
            // until the rack completes, and the rattle plays shortly after
            // the weapon-switch animation starts.
            sniper->startCycle(kSniperRackTime);
            scheduleSniperBolt(0.18f);
            std::cout << "Switched to Sniper! Racking bolt. Ammo: "
                      << (infiniteAmmoMode ? "∞" : std::to_string(sniper->getAmmo())) << std::endl;
            break;
        case GRENADE:
            currentWeaponInstance = grenade;
            std::cout << "Switched to Grenade! Count: " << (infiniteAmmoMode ? "∞" : std::to_string(grenadeCount)) << std::endl;
            break;
        case FLASHBANG:
            currentWeaponInstance = flashbang;
            std::cout << "Switched to Flashbang! Count: " << (infiniteAmmoMode ? "∞" : std::to_string(flashbangCount)) << std::endl;
            break;
        case KNIFE:
            currentWeaponInstance = knife;
            std::cout << "Switched to Knife!" << std::endl;
            break;
        case BATTLE_AXE:
            currentWeaponInstance = battleAxe;
            std::cout << "Switched to Battle Axe!" << std::endl;
            break;
        case MACE:
            currentWeaponInstance = mace;
            std::cout << "Switched to Mace!" << std::endl;
            break;
        case LUNGE_MINE:
            currentWeaponInstance = lungeMine;
            std::cout << "Switched to Lunge Mine!" << std::endl;
            break;
        case SHIELD:
            currentWeaponInstance = shield;
            std::cout << "Switched to Riot Shield!" << std::endl;
            break;
        case RPG:
            currentWeaponInstance = rpg;
            std::cout << "Switched to RPG! Ammo: " << (infiniteAmmoMode ? "∞" : std::to_string(rpg->getAmmo())) << std::endl;
            break;
        case GATLING_GUN:
            currentWeaponInstance = gatlingGun;
            std::cout << "Switched to Gatling Gun! Ammo: " << (infiniteAmmoMode ? "∞" : std::to_string(gatlingGun->getAmmo())) << std::endl;
            break;
        case AP_MINE:
            currentWeaponInstance = apMine;
            std::cout << "Switched to AP Mine! Ammo: " << (infiniteAmmoMode ? "∞" : std::to_string(apMine->getAmmo())) << std::endl;
            break;
        case SMOKE_GRENADE:
            currentWeaponInstance = smokeGrenade;
            std::cout << "Switched to Smoke Grenade! Count: "
                      << (infiniteAmmoMode ? "∞" : std::to_string(smokeGrenadeCount)) << std::endl;
            break;
        case FLAMETHROWER:
            currentWeaponInstance = flamethrower;
            std::cout << "Switched to Flamethrower! Fuel: "
                      << (infiniteAmmoMode ? "∞" : std::to_string(flamethrower->getAmmo()))
                      << std::endl;
            break;
        case GRENADE_LAUNCHER:
            currentWeaponInstance = grenadeLauncher;
            std::cout << "Switched to Grenade Launcher! Ammo: "
                      << (infiniteAmmoMode ? "∞" : std::to_string(grenadeLauncher ? grenadeLauncher->getAmmo() : 0))
                      << std::endl;
            break;
    }
}

void Game::cycleWeapon(int direction) {
    // Mouse-wheel order: pistol, primaries, melee group, throwables. Weapons
    // the current loadout does not own are skipped.
    static const WeaponType kOrder[17] = {
        PISTOL, PRO_PISTOL, PUMP_SHOTGUN, SNIPER, KNIFE, BATTLE_AXE, MACE,
        LUNGE_MINE, SHIELD, GRENADE, FLASHBANG, RPG, GATLING_GUN, AP_MINE,
        SMOKE_GRENADE, FLAMETHROWER, GRENADE_LAUNCHER
    };
    int index = 0;
    for (int i = 0; i < 17; ++i) {
        if (kOrder[i] == currentWeapon) { index = i; break; }
    }
    const int step = direction >= 0 ? 1 : -1;
    for (int offset = 1; offset <= 17; ++offset) {
        const int candidate = ((index + step * offset) % 17 + 17) % 17;
        if (kOrder[candidate] == currentWeapon) continue;
        if (!weaponOwned(kOrder[candidate])) continue;
        switchWeapon(kOrder[candidate]);
        return;
    }
}

void Game::ownedGrenadeTypes(WeaponType out[4], int& count) const {
    count = 0;
    if (hasHEGrenade_)   out[count++] = GRENADE;
    if (hasFlashbang_)   out[count++] = FLASHBANG;
    if (hasAPMine_)      out[count++] = AP_MINE;
    if (hasSmokeGrenade_)out[count++] = SMOKE_GRENADE;
}

void Game::selectWeaponSlot(int slot) {
    // Slot keys: 1 primary, 2 sidearm, 3 melee, 4/5 grenades. Primary, sidearm
    // and melee always cycle among the (at most one) owned weapon of that
    // slot; keys 4 and 5 select the first and second owned grenade type, and
    // both cycle through the owned grenade types. All rules go through
    // Weapon::slotOf so every slot behaves the same way.
    if (slot == 3 || slot == 4) {   // grenade slots
        WeaponType owned[4]; int n = 0;
        ownedGrenadeTypes(owned, n);
        if (n <= 0) { playDryFire(); return; }
        if (slot == 4) {   // slot 5: only works when a second type exists
            switchWeapon(owned[1 < n ? 1 : 0]);
            return;
        }
        // Slot 4: cycle among owned grenade types if already holding one,
        // otherwise equip the first owned type.
        if (Weapon::isGrenadeType(static_cast<Weapon::WeaponType>(currentWeapon))) {
            int cur = 0;
            for (int i = 0; i < n; ++i) if (owned[i] == currentWeapon) cur = i;
            switchWeapon(owned[(cur + 1) % n]);
        } else {
            switchWeapon(owned[0]);
        }
        return;
    }

    // Primary / sidearm / melee: pick the single owned weapon of that slot.
    const Weapon::Slot want =
        (slot == 0) ? Weapon::SLOT_PRIMARY :
        (slot == 1) ? Weapon::SLOT_SIDEARM : Weapon::SLOT_MELEE;

    switch (want) {
        case Weapon::SLOT_PRIMARY:
            if (hasPrimaryShotgun_)      switchWeapon(PUMP_SHOTGUN);
            else if (hasPrimarySniper_)  switchWeapon(SNIPER);
            else if (hasPrimaryRpg_)     switchWeapon(RPG);
            else if (hasPrimaryGatling_) switchWeapon(GATLING_GUN);
            else if (hasPrimaryFlamethrower_) switchWeapon(FLAMETHROWER);
            else if (hasPrimaryGrenadeLauncher_) switchWeapon(GRENADE_LAUNCHER);
            else                         playDryFire();
            break;
        case Weapon::SLOT_SIDEARM:
            // The sidearm slot holds exactly one pistol: the pro pistol when
            // owned, otherwise the starter pistol.
            switchWeapon(hasProPistol_ ? PRO_PISTOL : PISTOL);
            break;
        case Weapon::SLOT_MELEE:
            switchWeapon(meleeWeapon_);
            break;
        default:
            playDryFire();
            break;
    }
}

void Game::meleeAttack(float damage, float range, float facingDot, bool heavy) {
    // Short-range attack in front of the camera. One body per attack, mirrors
    // the projectile hit path (bots and remote players use the same body box).
    const glm::vec3 origin = playerPos + glm::vec3(0.0f, currentEyeHeight(), 0.0f);
    const glm::vec3 forward = camera.Front;

    // Drive the matching viewmodel animation.
    if (heavy) meleeHeavy_ = kMeleeHeavyDuration;
    else       meleeLight_ = kMeleeLightDuration;

    auto facing = [&](const glm::vec3& target) {
        glm::vec3 to = target - origin;
        const float len = glm::length(to);
        if (len < 0.001f || len > range) return false;
        to /= len;
        return glm::dot(to, forward) > facingDot;
    };

    // Remote players (online) / local bots copied into the remote slots.
    float bestDistance = range + 1.0f;
    RemotePlayer* best = nullptr;
    for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
        RemotePlayer& remote = remotePlayers[i];
        if (!remote.active || remote.isDead) continue;
        if (networkClient && remote.id == networkClient->getClientId()) continue;
        if (remoteIdInVehicle(remote.id)) continue;
        const glm::vec3 chest = remote.position +
            glm::vec3(0.0f, stanceBodyHeight(remote.stance) * 0.55f, 0.0f);
        if (!facing(chest)) continue;
        const float distance = glm::length(chest - origin);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = &remote;
        }
    }
    if (best) {
        if (networkClient && networkClient->isConnected()) {
            networkClient->sendPlayerDamage(best->id, static_cast<uint16_t>(damage),
                                            static_cast<uint8_t>(currentWeapon));
        } else {
            damageLocalBot(best->id, damage);
        }
        best->anim.damage = 1.0f;
        if (roleSelectionEnabled() && localRole_ == roles::RECON) {
            addTracerReveal(best->position, best->id, best->team, 2.4f);
        }
        playSoundEffect("hit_flesh", best->position +
                         glm::vec3(0.0f, stanceBodyHeight(best->stance) * 0.55f, 0.0f), 0.9f);
        playUiSound("hitmarker");
        return;
    }

    // Legacy practice targets (only present on maps that spawn them) / undead.
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (!enemies[i].active || !enemies[i].alive) continue;
        const float scale =
            (isUndeadMode() ? undead::def(enemies[i].undeadKind).scale : 1.0f) *
            std::max(0.25f, enemies[i].sizeScale);
        const glm::vec3 chest(enemies[i].x, enemies[i].y + 0.9f * scale, enemies[i].z);
        if (!facing(chest)) continue;
        float applied = damage;
        if (isUndeadMode() || enemies[i].undeadActor) {
            applied *= undeadIncomingDamageScale(
                enemies[i], UNDEAD_DMG_MELEE, chest - origin, false, &chest);
        }
        if (applied <= 0.0f) {
            playSoundEffect("bullet_impact", chest, 0.6f);
            return;
        }
        applyEnemyDamage(enemies[i], applied);
        playSoundEffect("hit_flesh", chest, 0.9f);
        playUiSound("hitmarker");
        return;
    }
}

void Game::lungeMineAttack() {
    // The lunge mine is a shaped charge on a stick: it detonates in front of
    // the player, hurting everything in that area (including the user a bit)
    // and is spent afterwards (the player falls back to the knife).
    constexpr float kBlastDistance = 2.2f;
    constexpr float kBlastRadius = 4.0f;
    constexpr float kBlastDamage = 110.0f;
    constexpr float kSelfDamage = 20.0f;

    const glm::vec3 origin = playerPos + glm::vec3(0.0f, currentEyeHeight(), 0.0f);
    const glm::vec3 forward = camera.Front;
    const glm::vec3 blast = origin + forward * kBlastDistance;

    meleeHeavy_ = kMeleeHeavyDuration;

    // Visible explosion + sound at the charge.
    for (int i = 0; i < MAX_EXPLOSIONS; ++i) {
        if (explosions[i].active) continue;
        explosions[i].position = blast;
        explosions[i].scale = 0.4f;
        explosions[i].maxScale = 4.0f;
        explosions[i].lifetime = 0.7f;
        explosions[i].active = true;
        explosions[i].color = glm::vec3(1.0f, 0.55f, 0.10f);
        break;
    }
    playSoundEffect("explosion", blast, 1.0f);
    playSoundEffect("explosion", origin, 0.6f);

    auto inBlast = [&](const glm::vec3& feet, uint8_t stance) {
        const glm::vec3 centre = feet + glm::vec3(0.0f, stanceBodyHeight(stance) * 0.5f, 0.0f);
        if (glm::length(centre - blast) >= kBlastRadius) return false;
        glm::vec3 to = centre - origin;
        const float len = glm::length(to);
        if (len < 0.001f) return true;
        return glm::dot(to / len, forward) > 0.0f;   // only in front
    };

    // Remote players / local bots in the blast.
    for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
        RemotePlayer& remote = remotePlayers[i];
        if (!remote.active || remote.isDead) continue;
        if (networkClient && remote.id == networkClient->getClientId()) continue;
        if (!inBlast(remote.position, remote.stance)) continue;
        if (networkClient && networkClient->isConnected()) {
            networkClient->sendPlayerDamage(remote.id,
                static_cast<uint16_t>(kBlastDamage), static_cast<uint8_t>(currentWeapon));
        } else {
            damageLocalBot(remote.id, kBlastDamage);
        }
        remote.anim.damage = 1.0f;
    }

    // Legacy practice targets / undead.
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (!enemies[i].active || !enemies[i].alive) continue;
        const float scale =
            (isUndeadMode() ? undead::def(enemies[i].undeadKind).scale : 1.0f) *
            std::max(0.25f, enemies[i].sizeScale);
        const glm::vec3 centre(enemies[i].x, enemies[i].y + 0.9f * scale, enemies[i].z);
        if (glm::length(centre - blast) >= kBlastRadius) continue;
        applyEnemyDamage(enemies[i], kBlastDamage);
    }

    // A little self damage (armor / spawn protection still apply).
    applyPlayerDamage(kSelfDamage);

    // The charge is spent: fall back to the default knife.
    meleeWeapon_ = KNIFE;
    if (lungeMine) lungeMine->setAmmo(0);
    if (networkClient && networkClient->isConnected()) {
        networkClient->sendMeleeUse(static_cast<uint8_t>(economy::ITEM_MELEE_LUNGE));
    }
    switchWeapon(KNIFE);
}

// ---------------------------------------------------------------------------
// Riot shield (player melee weapon + upgrades)
// ---------------------------------------------------------------------------

Weapon* Game::shieldSidearm() const {
    return hasProPistol_ ? static_cast<Weapon*>(proPistol)
                         : static_cast<Weapon*>(pistol);
}

bool Game::shieldProtectionActive() const {
    if (!weaponOwned(SHIELD)) return false;
    if (currentWeapon == SHIELD) return true;
    const bool carrier =
        (weaponUpgradeMask(SHIELD) & weapon_defs::UPG_SHIELD_SIDEARM) != 0;
    return carrier && (currentWeapon == PISTOL || currentWeapon == PRO_PISTOL);
}

void Game::shieldKick(float damage) {
    // Use the normal melee hit path so kick damage, range and hit feedback are
    // shared with the other melee weapons.
    meleeAttack(damage, 2.35f, 0.20f, damage >= 50.0f);
    playSoundEffect("hit_flesh", playerPos + glm::vec3(0.0f, 0.9f, 0.0f),
                    0.35f, 1.15f);
}

void Game::shieldFlash() {
    const bool hasFlash =
        (weaponUpgradeMask(SHIELD) & weapon_defs::UPG_SHIELD_FLASH) != 0;
    if (!hasFlash || shieldFlashCooldown_ > 0.0f) return;
    shieldFlashCooldown_ = RiotShield::kFlashCooldown;
    shieldFlashAnim_ = 1.0f;

    glm::vec3 forward = camera.Front;
    forward.y = 0.0f;
    if (glm::length(forward) < 0.001f) forward = glm::vec3(1.0f, 0.0f, 0.0f);
    forward = glm::normalize(forward);
    const glm::vec3 burstPos = playerPos + glm::vec3(0.0f, currentEyeHeight(), 0.0f) +
                               forward * 1.15f;
    // A shield flash is a flashbang burst that never blinds its user.
    createFlashbangEffect(burstPos, false);

    // Bright muzzle-like burst for the flash itself.
    for (int i = 0; i < MAX_EXPLOSIONS; ++i) {
        if (explosions[i].active) continue;
        explosions[i].position = burstPos;
        explosions[i].scale = 0.25f;
        explosions[i].maxScale = 2.6f;
        explosions[i].lifetime = 0.28f;
        explosions[i].active = true;
        explosions[i].color = glm::vec3(1.0f, 0.98f, 0.86f);
        break;
    }
}

bool Game::shieldFireSidearm() {
    const bool carrier =
        (weaponUpgradeMask(SHIELD) & weapon_defs::UPG_SHIELD_SIDEARM) != 0;
    if (!carrier) return false;
    Weapon* side = shieldSidearm();
    if (!side || !side->canShoot()) return false;
    side->shoot(this);
    return true;
}

bool Game::shieldSidearmHasAmmo() const {
    Weapon* side = shieldSidearm();
    if (!side) return false;
    return side->isInfiniteAmmo() || side->getAmmo() > 0 ||
           side->getReserveAmmo() > 0;
}

float Game::shieldApplyIncomingDamage(float damage, ammo::Type ammoType,
                                      const glm::vec3* sourcePos,
                                      const glm::vec3* hitPoint, bool melee) {
    if (damage <= 0.0f || !shieldProtectionActive()) return damage;
    // Deployed wall turns off held-shield protection via weaponOwned(SHIELD).

    const float yawRad = glm::radians(camera.Yaw);
    const glm::vec3 forward(std::cos(yawRad), 0.0f, std::sin(yawRad));
    const glm::vec3 right(-std::sin(yawRad), 0.0f, std::cos(yawRad));

    if (sourcePos) {
        glm::vec3 toSource = *sourcePos - playerPos;
        toSource.y = 0.0f;
        const float len = glm::length(toSource);
        if (len > 0.001f) {
            if (glm::dot(toSource / len, forward) < 0.10f) {
                return damage;   // flank or rear hit bypasses the shield
            }
        }
    }

    float localX = 0.0f;
    float localY = currentBodyCenterHeight();
    if (hitPoint) {
        const glm::vec3 delta = *hitPoint - playerPos;
        localX = glm::dot(delta, right);
        localY = delta.y;
    }

    // Large full-height shield with a narrow peek slit at eye level.
    const float eye = currentEyeHeight();
    const float winBottom = eye - 0.12f;
    const float winTop = eye + 0.12f;
    if (hitPoint && (std::abs(localX) > 0.86f || localY < 0.12f ||
                     localY > eye + 0.30f)) {
        return damage;   // above, below or around the shield
    }
    if (melee) {
        // Kicks/melee are stopped by the shield plate.
        shieldBlockFlash_ = 1.0f;
        playSoundEffect("bullet_impact",
                        playerPos + glm::vec3(0.0f, 0.9f, 0.0f), 0.55f, 0.8f);
        return 0.0f;
    }

    const bool hitWindow = std::abs(localX) <= 0.24f &&
                           localY >= winBottom && localY <= winTop;
    if (hitWindow) {
        const bool hasWindow =
            (weaponUpgradeMask(SHIELD) & weapon_defs::UPG_SHIELD_WINDOW) != 0;
        if (!hasWindow || shieldWindowBroken_ || shieldWindowHits_ <= 0) {
            return damage;   // open/broken viewport lets the round through
        }
        const bool broke = weapon_defs::breaksShieldWindow(
            static_cast<int>(ammoType));
        if (broke) {
            shieldWindowHits_ = 0;
            shieldWindowBroken_ = true;
        } else {
            shieldWindowHits_ = std::max(0, shieldWindowHits_ - 1);
            if (shieldWindowHits_ <= 0) shieldWindowBroken_ = true;
        }
        shieldBlockFlash_ = 1.0f;
        playSoundEffect("bullet_impact",
                        playerPos + glm::vec3(0.0f, localY, 0.0f), 0.75f, 1.1f);
        if (shieldWindowBroken_) {
            playSoundEffect("explosion",
                            playerPos + glm::vec3(0.0f, localY, 0.0f), 0.22f,
                            1.6f);
        }
        return 0.0f;
    }

    // Shield plate blocks the hit.
    shieldBlockFlash_ = 1.0f;
    playSoundEffect("bullet_impact",
                    playerPos + glm::vec3(0.0f, 0.85f, 0.0f), 0.65f, 0.75f);
    return 0.0f;
}

bool Game::spawnShieldWall(const glm::vec3& position, float yaw) {
    for (int i = 0; i < MAX_DROPPED_WEAPONS; ++i) {
        if (droppedWeapons[i].active) continue;
        DroppedWeapon& slot = droppedWeapons[i];
        slot = DroppedWeapon{};
        slot.weapon = SHIELD;
        slot.position = position;
        slot.velocity = glm::vec3(0.0f);
        slot.lifetime = 300.0f;
        slot.yaw = yaw;
        slot.active = true;
        slot.settled = true;
        slot.shieldWall = true;
        return true;
    }
    return false;
}

bool Game::checkShieldWallProjectile(Projectile& projectile,
                                     const glm::vec3& from,
                                     const glm::vec3& to) {
    if (projectile.type == 9) return false;   // flame puffs pass/fade naturally
    const bool bullet = projectile.type == 0 || projectile.type == 3 ||
                        projectile.type == 4 || projectile.type == 6;
    for (DroppedWeapon& wall : droppedWeapons) {
        if (!wall.active || !wall.shieldWall) continue;
        const float yawRad = glm::radians(wall.yaw);
        const glm::vec3 forward(std::cos(yawRad), 0.0f, std::sin(yawRad));
        const glm::vec3 right(-std::sin(yawRad), 0.0f, std::cos(yawRad));
        auto local = [&](const glm::vec3& p) {
            const glm::vec3 d = p - wall.position;
            return glm::vec3(glm::dot(d, right), d.y, glm::dot(d, forward));
        };
        const glm::vec3 l0 = local(from);
        const glm::vec3 l1 = local(to);
        const glm::vec3 delta = l1 - l0;
        float tMin = 0.0f, tMax = 1.0f;
        bool hit = true;
        auto slab = [&](float p0, float d, float mn, float mx) {
            if (!hit) return;
            if (std::abs(d) < 1.0e-6f) {
                if (p0 < mn || p0 > mx) hit = false;
                return;
            }
            float t1 = (mn - p0) / d;
            float t2 = (mx - p0) / d;
            if (t1 > t2) std::swap(t1, t2);
            tMin = std::max(tMin, t1);
            tMax = std::min(tMax, t2);
            if (tMin > tMax) hit = false;
        };
        slab(l0.x, delta.x, -0.56f, 0.56f);
        slab(l0.y, delta.y, 0.08f, 1.84f);
        slab(l0.z, delta.z, -0.09f, 0.09f);
        if (!hit) continue;

        const glm::vec3 hitLocal = l0 + delta * tMin;
        const glm::vec3 hitPoint = from + (to - from) * tMin;
        const bool inWindow = std::abs(hitLocal.x) <= 0.24f &&
                              hitLocal.y >= 1.48f && hitLocal.y <= 1.72f;
        if (inWindow) {
            const bool hasWindow =
                (weaponUpgradeMask(SHIELD) & weapon_defs::UPG_SHIELD_WINDOW) != 0;
            if (!hasWindow || shieldWindowBroken_ || shieldWindowHits_ <= 0) {
                continue;   // through the open/broken viewport
            }
            if (weapon_defs::breaksShieldWindow(
                    static_cast<int>(projectile.ammoType))) {
                shieldWindowHits_ = 0;
                shieldWindowBroken_ = true;
            } else {
                shieldWindowHits_ = std::max(0, shieldWindowHits_ - 1);
                if (shieldWindowHits_ <= 0) shieldWindowBroken_ = true;
            }
        }

        projectile.position = hitPoint;
        if (bullet) {
            playSoundEffect("bullet_impact", hitPoint, 0.6f);
            projectile.active = false;
            if (activeProjectiles > 0) --activeProjectiles;
            return true;
        }
        if (projectile.type == 1 || projectile.type == 5) {
            if (!projectile.detonated) {
                projectile.detonated = true;
                projectile.active = false;
                if (activeProjectiles > 0) --activeProjectiles;
                createSimpleExplosion(hitPoint, &projectile);
            }
            return true;
        }
        if (projectile.type == 2) {
            if (!projectile.detonated) {
                projectile.detonated = true;
                projectile.active = false;
                if (activeProjectiles > 0) --activeProjectiles;
                createFlashbangEffect(hitPoint);
            }
            return true;
        }
        if (projectile.type == 8) {
            if (!projectile.detonated) {
                projectile.detonated = true;
                projectile.active = false;
                if (activeProjectiles > 0) --activeProjectiles;
                spawnSmokeCloud(hitPoint);
            }
            return true;
        }
    }
    return false;
}

void Game::updateScope(float deltaTime) {
    // Leaving the match (menu, death screen, editor) ends the scope. Do not
    // touch camera.Zoom outside PLAYING afterwards: other screens own the
    // current FOV.
    if (gameState != PLAYING) {
        if (sniperScoped_) {
            sniperScoped_ = false;
            camera.Zoom = kDefaultFov;
        }
        return;
    }

    // The scope is a held binding while the sniper is the active weapon.
    // The round-freeze releases it like everything else.
    const bool roundIntermission =
        matchOver_ || (roundEndTimer > 0.0f && currentGameMode == BOMB_DEFUSAL);
    const bool periscope = periscopeActive();
    const bool canScope =
        window && !spectatorMode && !isDead && !roundIntermission &&
        (currentWeapon == SNIPER || periscope);

    // The scope is a held binding (right mouse button by default) and can be
    // rebound on the CONTROLS page like every other button. The Sniper's
    // periscope forces the scoped view while its timed window is active.
    const bool scopeDown = canScope &&
        (periscope || bindingDown(gameSettings_.bindScope));
    const bool wasScoped = sniperScoped_;
    sniperScoped_ = debugScopeOverride_ ? debugScopedValue_ : scopeDown;
    if (sniperScoped_ && !wasScoped) {
        // Scope-in click/zoom sound (2D so it is always audible).
        playUiSound("sniper_scope_in");
    }

    // Smooth FOV transition instead of a hard snap; the blend is frame-rate
    // independent. Mouse look is also slowed down while scoped
    // (see Game::mouseCallback).
    const float targetFov = sniperScoped_ ? kSniperFov : kDefaultFov;
    const float blend = 1.0f - std::exp(-deltaTime * 22.0f);
    camera.Zoom += (targetFov - camera.Zoom) * blend;
    if (std::abs(camera.Zoom - targetFov) < 0.05f) {
        camera.Zoom = targetFov;
    }
}

void Game::scheduleSniperBolt(float delay) {
    sniperBoltSoundPending_ = true;
    sniperBoltSoundDelay_ = std::max(0.0f, delay);
}

void Game::updateSniperBolt(float deltaTime) {
    if (!sniperBoltSoundPending_) return;
    if (gameState != PLAYING) {
        sniperBoltSoundPending_ = false;
        return;
    }
    sniperBoltSoundDelay_ -= deltaTime;
    if (sniperBoltSoundDelay_ > 0.0f) return;

    sniperBoltSoundPending_ = false;
    const float pitch = 0.96f + static_cast<float>(std::rand() % 9) * 0.01f;
    playSoundEffect("sniper_bolt_custom", camera.Position, 0.9f, pitch);
}

void Game::shootPistol() {
    // Safety check
    if (activeProjectiles >= MAX_PROJECTILES) {
        std::cout << "Max projectiles reached!" << std::endl;
        return;
    }
    
    if (pistolCooldown > 0.0f) {
        return;
    }
    
    if (pistolAmmo <= 0 && !infiniteAmmoMode) {
        std::cout << "Out of pistol ammo!" << std::endl;
        return;
    }
    
    createProjectile(camera.Position, camera.Front * 150.0f, 2.0f, 0, 0); // owner=0, type=0 (pistol) for local player
    lastLocalShot_ = std::chrono::steady_clock::now();
    if (!infiniteAmmoMode) {
        pistolAmmo--;
    }
    pistolCooldown = 0.15f; 
    std::cout << "Pistol shot! Active: " << activeProjectiles << " Ammo: " << (infiniteAmmoMode ? "∞" : std::to_string(pistolAmmo)) << std::endl;
}

void Game::shootShotgun() {
    // Safety check
    if (activeProjectiles >= MAX_PROJECTILES) {
        std::cout << "Max projectiles reached!" << std::endl;
        return;
    }
    
    if (shotgunAmmo <= 0 && !infiniteAmmoMode) {
        std::cout << "Out of shotgun ammo!" << std::endl;
        return;
    }
    
    // Shoot 5 projectiles in a spread pattern
    int pelletsShot = 0;
    for (int i = 0; i < MAX_PROJECTILES && pelletsShot < 5; i++) {
        if (!projectiles[i].active) {
            // Add spread to shotgun pellets - REDUCED SPREAD
            glm::vec3 spread = glm::vec3(
                (rand() % 100 - 50) * 0.002f, // -0.1 to 0.1 (reduced from 0.5)
                (rand() % 100 - 50) * 0.002f, // -0.1 to 0.1 (reduced from 0.5)
                0.0f
            );
            createProjectile(camera.Position, (camera.Front + spread) * 110.0f, 1.0f, 0, 3); // owner=0, type=3 (shotgun) for local player
            pelletsShot++;
        }
    }
    if (!infiniteAmmoMode) {
        shotgunAmmo--;
    }
    lastLocalShot_ = std::chrono::steady_clock::now();
    shotgunCooldown = 0.8f; // 0.8 second cooldown (pump action)
    std::cout << "Shotgun blast! Pellets: " << pelletsShot << " Ammo: " << (infiniteAmmoMode ? "∞" : std::to_string(shotgunAmmo)) << std::endl;
}

void Game::throwGrenade() {
    // Safety check
    if (activeProjectiles >= MAX_PROJECTILES) {
        std::cout << "Max projectiles reached!" << std::endl;
        return;
    }
    
    if (grenadeCount <= 0 && !infiniteAmmoMode) {
        std::cout << "Out of grenades!" << std::endl;
        return;
    }
    
    createProjectile(camera.Position, camera.Front * 30.0f, 5.0f, 0, 1); // owner=0, type=1 (grenade) for local player
    lastLocalShot_ = std::chrono::steady_clock::now();
    if (!infiniteAmmoMode) {
        grenadeCount--;
    }
    grenadeCooldown = 1.5f; // Longer cooldown
    std::cout << "Threw grenade! Grenades left: " << (infiniteAmmoMode ? "∞" : std::to_string(grenadeCount)) << std::endl;
}

void Game::throwFlashbang() {
    // Safety check
    if (activeProjectiles >= MAX_PROJECTILES) {
        std::cout << "Max projectiles reached!" << std::endl;
        return;
    }
    
    if (flashbangCount <= 0 && !infiniteAmmoMode) {
        std::cout << "Out of flashbangs!" << std::endl;
        return;
    }
    
    createProjectile(camera.Position, camera.Front * 25.0f, 4.0f, 0, 2); // owner=0, type=2 (flashbang) for local player
    lastLocalShot_ = std::chrono::steady_clock::now();
    if (!infiniteAmmoMode) {
        flashbangCount--;
    }
    flashbangCooldown = 2.0f; // Longer cooldown
    std::cout << "Threw flashbang! Flashbangs left: " << (infiniteAmmoMode ? "∞" : std::to_string(flashbangCount)) << std::endl;
}

bool Game::placeApMine(const glm::vec3& nearPos) {
    // Find a free slot in the placed-mine pool.
    for (int i = 0; i < MAX_PLACED_MINES; ++i) {
        if (placedMines[i].active) continue;

        // Drop the mine slightly in front of / below the eye and let it rest on
        // the nearest floor: step the candidate height down until the ground
        // surface under the point is found, so the mine lies on the ground.
        glm::vec3 feet = nearPos;
        feet.y = std::min(feet.y, playerPos.y);
        float groundY = feet.y;
        if (currentMap) {
            glm::vec3 mn(feet.x - 0.05f, feet.y + 0.6f, feet.z - 0.05f);
            glm::vec3 mx(feet.x + 0.05f, feet.y + 0.6f, feet.z + 0.05f);
            float height = feet.y;
            glm::vec3 nrm;
            // Look down from just above the player's feet to find the floor.
            if (groundSurfaceUnderBox(mn, mx, 18.0f, 1.0f, height, nrm)) {
                groundY = height;
            }
        }

        placedMines[i].position = glm::vec3(feet.x, groundY, feet.z);
        placedMines[i].armTimer = 0.75f;   // arming delay after placement
        placedMines[i].active = true;
        placedMines[i].owner = 0;
        std::cout << "Placed AP mine at (" << feet.x << ", " << groundY << ", "
                  << feet.z << ")" << std::endl;
        return true;
    }
    std::cout << "Too many placed mines!" << std::endl;
    return false;
}

void Game::updatePlacedMines(float deltaTime) {
    constexpr float kTriggerRadius = 1.15f;

    for (int i = 0; i < MAX_PLACED_MINES; ++i) {
        PlacedMine& mine = placedMines[i];
        if (!mine.active) continue;

        // Arming delay: the mine cannot trigger until it has settled.
        if (mine.armTimer > 0.0f) {
            mine.armTimer -= deltaTime;
            continue;
        }

        // Anybody walking over it (including the owner) sets it off.
        bool triggered = false;

        // Local player body.
        if (!isDead && !spectatorMode) {
            const float d = distanceToStanceBody(
                mine.position, playerPos, camera.Yaw,
                static_cast<uint8_t>(stance_));
            if (d < kTriggerRadius) triggered = true;
        }

        // Practice targets / bots / undead.
        for (int j = 0; j < MAX_ENEMIES; ++j) {
            if (!enemies[j].active || !enemies[j].alive) continue;
            glm::vec3 feet(enemies[j].x, enemies[j].y, enemies[j].z);
            if (distanceToBody(mine.position, feet) < kTriggerRadius) {
                triggered = true;
            }
        }

        // Remote players / network bots.
        if (!triggered) {
            for (int j = 0; j < MAX_REMOTE_PLAYERS && !triggered; ++j) {
                const RemotePlayer& remote = remotePlayers[j];
                if (!remote.active || remote.isDead) continue;
                if (distanceToStanceBody(mine.position, remote.position,
                                         remote.yaw, remote.stance) < kTriggerRadius) {
                    triggered = true;
                }
            }
        }

        if (triggered) {
            mine.active = false;
            if (mine.abilityTrip) {
                spawnAbilityBlast(mine.position, mine.blastRadius,
                                  mine.blastDamage, 0.35f);
            } else {
                // Mines blast like a grenade, damaging everyone in the radius.
                createSimpleExplosion(mine.position, nullptr);
            }
            std::cout << "AP mine detonated at (" << mine.position.x << ", "
                      << mine.position.y << ", " << mine.position.z << ")" << std::endl;
        }
    }
}

void Game::renderPlacedMines() {
    for (int i = 0; i < MAX_PLACED_MINES; ++i) {
        if (!placedMines[i].active) continue;
        glm::mat4 m = glm::translate(glm::mat4(1.0f), placedMines[i].position);
        const float mineScale = placedMines[i].abilityTrip ? 0.42f : 0.34f;
        m = glm::scale(m, glm::vec3(mineScale, 0.075f, mineScale));
        renderer.drawCube(m, placedMines[i].abilityTrip
                                 ? glm::vec3(0.32f, 0.16f, 0.10f)
                                 : glm::vec3(0.16f, 0.20f, 0.12f));
        // A tiny status lamp on top so the mine reads clearly.
        glm::mat4 lamp = glm::translate(glm::mat4(1.0f),
                                        placedMines[i].position + glm::vec3(0, 0.05f, 0));
        lamp = glm::scale(lamp, glm::vec3(0.05f));
        renderer.drawCube(lamp, placedMines[i].abilityTrip
                                  ? glm::vec3(1.0f, 0.55f, 0.10f)
                                  : glm::vec3(0.85f, 0.20f, 0.12f));
    }
}

void Game::dropWeapon() {
    // Dropping the riot shield deploys it upright as a temporary wall that can
    // be picked back up with E.
    if (currentWeapon == SHIELD) {
        if (!weaponOwned(SHIELD)) return;
        const float yawRad = glm::radians(camera.Yaw);
        const glm::vec3 forward(std::cos(yawRad), 0.0f, std::sin(yawRad));
        glm::vec3 pos = playerPos + forward * 0.9f;
        pos.y = playerPos.y;
        if (!spawnShieldWall(pos, camera.Yaw)) return;
        meleeWeapon_ = KNIFE;
        currentWeapon = KNIFE;
        currentWeaponInstance = knife;
        weaponSwitch_ = 1.0f;
        playUiSound("ui_select");
        std::cout << "Deployed shield wall at (" << pos.x << ", " << pos.y
                  << ", " << pos.z << ")" << std::endl;
        return;
    }
    // Grenades/mines are thrown, not dropped on the ground.
    if (isMeleeWeapon(currentWeapon)) return;
    if (currentWeapon == GRENADE || currentWeapon == FLASHBANG ||
        currentWeapon == AP_MINE) {
        return;
    }
    if (!weaponOwned(currentWeapon)) return;

    // Throw the weapon a bit in front of the player along the aim direction.
    // We use the authored yaw/pitch (like throwPhysicsProps) so it leaves the
    // camera's eye toward where the player is looking.
    const float yaw = glm::radians(camera.Yaw);
    const float pitch = glm::radians(camera.Pitch);
    const glm::vec3 forward(std::cos(pitch) * std::cos(yaw),
                            std::sin(pitch),
                            std::cos(pitch) * std::sin(yaw));
    const glm::vec3 eye(playerPos.x, playerPos.y + eyeHeight, playerPos.z);
    const glm::vec3 origin = eye + forward * 0.8f;
    const glm::vec3 launch = forward * 5.0f + glm::vec3(0.0f, 1.0f, 0.0f);

    // Remember which weapon is dropped and remove it from the loadout. The
    // starter pistol and fallback gear are never manually dropped.
    const WeaponType dropped = currentWeapon;
    const bool droppable = dropped == PUMP_SHOTGUN || dropped == SNIPER ||
                           dropped == RPG || dropped == GATLING_GUN ||
                           dropped == FLAMETHROWER ||
                           dropped == GRENADE_LAUNCHER || dropped == PRO_PISTOL;
    if (!droppable || !spawnDroppedWeaponPickup(dropped, origin, launch, 30.0f)) {
        return;   // pool full / fallback gear: keep the weapon rather than lose it
    }
    switch (dropped) {
        case PUMP_SHOTGUN: hasPrimaryShotgun_ = false; break;
        case SNIPER:       hasPrimarySniper_ = false; break;
        case RPG:          hasPrimaryRpg_ = false; break;
        case GATLING_GUN:  hasPrimaryGatling_ = false; break;
        case FLAMETHROWER: hasPrimaryFlamethrower_ = false; break;
        case GRENADE_LAUNCHER: hasPrimaryGrenadeLauncher_ = false; break;
        case PRO_PISTOL:   hasProPistol_ = false; break;
        default: break;
    }

    // Drop the remaining spare ammunition as a separate pickup beside the
    // weapon, so dropping gear also leaves something to recover with E.
    Weapon* droppedInstance = weaponInstance(dropped);
    if (droppedInstance && droppedInstance->getReserveAmmo() > 0) {
        const int rounds = droppedInstance->getReserveAmmo();
        spawnAmmoDrop(origin, dropped,
                      droppedInstance->getAmmoType(), rounds,
                      launch * 0.65f + glm::vec3(0.0f, 0.4f, 0.0f));
    }

    // Fall back to the owned sidearm (pro pistol when owned, else starter).
    equipFallbackSidearm();
    playUiSound("ui_select");
    std::cout << "Dropped weapon " << static_cast<int>(dropped) << " at ("
              << origin.x << ", " << origin.y << ", " << origin.z << ")"
              << std::endl;
}

void Game::pickupWeapon() {
    // Find the nearest dropped weapon within reach.
    constexpr float kPickupRange = 2.0f;
    DroppedWeapon* best = nullptr;
    float bestDist = kPickupRange;
    for (int i = 0; i < MAX_DROPPED_WEAPONS; ++i) {
        DroppedWeapon& d = droppedWeapons[i];
        if (!d.active) continue;
        const float dist = glm::length(d.position - playerPos);
        if (dist < bestDist) { bestDist = dist; best = &d; }
    }
    if (!best) { return; }   // nothing in reach: let E fall through to use/plant

    // Grant it into its slot, dropping any previous weapon of that slot.
    const WeaponType picked = best->weapon;
    const bool changed = acquireWeapon(picked, true, true);
    if (changed || weaponOwned(picked)) {
        best->active = false;
        if (!changed) switchWeapon(picked);
        playUiSound("pickup");
        std::cout << "Picked up weapon " << static_cast<int>(picked) << std::endl;
    }
}

void Game::updateDroppedWeapons(float deltaTime) {
    for (int i = 0; i < MAX_DROPPED_WEAPONS; ++i) {
        DroppedWeapon& d = droppedWeapons[i];
        if (!d.active) continue;

        // Simple thrown physics: fall under gravity until the weapon lands on
        // the ground under it, then rest there. Deployed shield walls are
        // static cover and only age out.
        if (!d.settled) {
            d.velocity.y -= 15.0f * deltaTime;
            d.position += d.velocity * deltaTime;

            float groundY = d.position.y;
            bool found = false;
            if (currentMap) {
                glm::vec3 mn(d.position.x - 0.05f, d.position.y + 0.2f, d.position.z - 0.05f);
                glm::vec3 mx(d.position.x + 0.05f, d.position.y + 0.2f, d.position.z + 0.05f);
                float height = d.position.y;
                glm::vec3 nrm;
                if (groundSurfaceUnderBox(mn, mx, 18.0f, 1.0f, height, nrm)) {
                    groundY = height;
                    found = true;
                }
            } else {
                found = true;   // no map: settle wherever it is
            }

            if (found && d.position.y <= groundY + 0.02f) {
                d.position.y = groundY + 0.06f;
                d.velocity = glm::vec3(0.0f);
                d.settled = true;
            }
        }

        d.lifetime -= deltaTime;
        if (d.lifetime <= 0.0f) d.active = false;
    }
}

void Game::renderDroppedWeapons() {
    for (int i = 0; i < MAX_DROPPED_WEAPONS; ++i) {
        const DroppedWeapon& d = droppedWeapons[i];
        if (!d.active) continue;
        // Draw the weapon's own viewmodel lying flat on the ground.
        const int weaponIndex = static_cast<int>(d.weapon);
        const int modelIndex = d.weapon == PRO_PISTOL ? static_cast<int>(PISTOL)
                                                      : weaponIndex;
        // Fade out during the last second of its lifetime.
        if (d.lifetime < 1.0f && std::fmod(d.lifetime, 0.2f) < 0.1f) continue;

        if (d.shieldWall) {
            const float yawRad = glm::radians(d.yaw);
            const glm::vec3 forward(std::cos(yawRad), 0.0f, std::sin(yawRad));
            const glm::vec3 left(std::sin(yawRad), 0.0f, -std::cos(yawRad));
            glm::mat4 root(1.0f);
            root[0] = glm::vec4(left, 0.0f);
            root[1] = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
            root[2] = glm::vec4(forward, 0.0f);
            root[3] = glm::vec4(d.position, 1.0f);
            auto box = [&](const glm::vec3& c, const glm::vec3& s,
                           const glm::vec3& col) {
                glm::mat4 m = glm::translate(root, c);
                m = glm::scale(m, s);
                renderer.drawCube(m, col);
            };
            const glm::vec3 steel(0.36f, 0.40f, 0.46f);
            const glm::vec3 dark(0.16f, 0.18f, 0.21f);
            const uint16_t up = weaponUpgradeMask(SHIELD);
            // Overall plate with a real opening for the viewport window.
            box(glm::vec3(0.0f, 0.68f, 0.0f), glm::vec3(1.10f, 1.20f, 0.10f), steel);
            box(glm::vec3(0.0f, 1.76f, 0.0f), glm::vec3(1.10f, 0.14f, 0.10f), steel);
            box(glm::vec3(-0.365f, 1.48f, 0.0f), glm::vec3(0.37f, 0.42f, 0.10f), steel);
            box(glm::vec3(0.365f, 1.48f, 0.0f), glm::vec3(0.37f, 0.42f, 0.10f), steel);
            box(glm::vec3(0.0f, 0.12f, 0.0f), glm::vec3(1.14f, 0.10f, 0.14f), dark);
            if (up & weapon_defs::UPG_SHIELD_FLASH) {
                box(glm::vec3(-0.38f, 1.05f, 0.065f),
                    glm::vec3(0.18f, 0.70f, 0.025f), glm::vec3(1.0f, 0.86f, 0.22f));
                box(glm::vec3(0.38f, 1.05f, 0.065f),
                    glm::vec3(0.18f, 0.70f, 0.025f), glm::vec3(1.0f, 0.86f, 0.22f));
            }
            if (up & weapon_defs::UPG_SHIELD_SPIKES) {
                for (int sx = -1; sx <= 1; sx += 2) {
                    for (int sy = 0; sy < 3; ++sy) {
                        box(glm::vec3(sx * 0.30f, 0.40f + sy * 0.28f, 0.09f),
                            glm::vec3(0.10f, 0.10f, 0.12f),
                            glm::vec3(0.62f, 0.66f, 0.70f));
                    }
                }
            }
            continue;
        }

        glm::mat4 m = glm::translate(glm::mat4(1.0f), d.position);
        m = glm::rotate(m, glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        m = glm::rotate(m, glm::radians(20.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        m = glm::scale(m, glm::vec3(0.6f));
        if (modelIndex >= 0 && modelIndex < weapon_defs::kWeaponCount &&
            weaponModels_[modelIndex] && weaponModels_[modelIndex]->isLoaded()) {
            renderer.submitModel(weaponModels_[modelIndex].get(),
                                  &weaponModelAnims_[modelIndex], m);
        } else {
            // Fallback: a simple box in a weapon-ish colour.
            glm::mat4 box = glm::translate(glm::mat4(1.0f), d.position);
            box = glm::scale(box, glm::vec3(0.5f, 0.12f, 0.14f));
            renderer.drawCube(box, glm::vec3(0.32f, 0.30f, 0.26f));
        }
    }
}

// ---------------------------------------------------------------------------
// Dropped ammo pickups
// ---------------------------------------------------------------------------

bool Game::spawnAmmoDrop(const glm::vec3& position, WeaponType weapon,
                         ammo::Type ammoType, int rounds,
                         const glm::vec3& launch) {
    if (rounds <= 0) return false;
    DroppedAmmo* slot = nullptr;
    for (int i = 0; i < MAX_DROPPED_AMMO; ++i) {
        if (!droppedAmmo[i].active) { slot = &droppedAmmo[i]; break; }
    }
    if (!slot) return false;
    slot->weapon = weapon;
    slot->ammoType = ammo::valid(ammoType) ? ammoType : ammo::FMJ;
    slot->rounds = rounds;
    slot->position = position;
    slot->velocity = launch;
    slot->settled = launch.x == 0.0f && launch.y == 0.0f && launch.z == 0.0f;
    slot->lifetime = 40.0f;
    slot->active = true;
    return true;
}

namespace {
int ammoDropRoundsForWeapon(int weapon) {
    switch (weapon) {
        case 0: case 9:  return 18;  // pistols
        case 1:          return 6;   // pump shotgun
        case 2:          return 3;   // sniper
        case 10:         return 1;   // RPG
        case 11:         return 60;  // gatling
        case 14:         return 24;  // flamethrower
        case 16:         return 2;   // grenade launcher
        default:         return 0;
    }
}
} // namespace

void Game::maybeDropUndeadAmmo(const Enemy& enemy) {
    if (!isUndeadMode()) return;
    const undead::Kind kind = undead::validKind(static_cast<int>(enemy.undeadKind))
                                  ? enemy.undeadKind
                                  : undead::WALKER;
    const undead::Def& def = undead::def(kind);
    const bool guaranteed = def.boss || kind == undead::JUGGERNAUT ||
                            kind == undead::BEHEMOTH;
    // Regular undead drop ammunition roughly two times in five; bosses and
    // heavies always leave a supply box.
    if (!guaranteed && std::rand() % 100 >= 40) return;

    // Prefer the currently held firearm; otherwise fall back to an owned
    // primary, the pro pistol, or the starter pistol.
    WeaponType dropWeapon = PISTOL;
    Weapon* held = weaponInstance(currentWeapon);
    if (weaponOwned(currentWeapon) && held && held->isFirearm() &&
        ammoDropRoundsForWeapon(static_cast<int>(currentWeapon)) > 0) {
        dropWeapon = currentWeapon;
    } else if (hasPrimaryFlamethrower_) dropWeapon = FLAMETHROWER;
    else if (hasPrimaryGrenadeLauncher_) dropWeapon = GRENADE_LAUNCHER;
    else if (hasPrimaryGatling_)      dropWeapon = GATLING_GUN;
    else if (hasPrimaryRpg_)          dropWeapon = RPG;
    else if (hasPrimarySniper_)       dropWeapon = SNIPER;
    else if (hasPrimaryShotgun_)      dropWeapon = PUMP_SHOTGUN;
    else if (hasProPistol_)           dropWeapon = PRO_PISTOL;

    int rounds = ammoDropRoundsForWeapon(static_cast<int>(dropWeapon));
    if (def.boss || kind == undead::JUGGERNAUT ||
        kind == undead::BEHEMOTH || kind == undead::BRUTE) {
        rounds *= 2;
    }
    if (rounds <= 0) return;

    const float angle = static_cast<float>(std::rand() % 628) / 100.0f;
    const glm::vec3 launch(std::cos(angle) * 1.2f, 1.4f,
                           std::sin(angle) * 1.2f);
    const glm::vec3 at(enemy.x, enemy.y + 0.75f,
                       enemy.z);
    spawnAmmoDrop(at, dropWeapon, weaponAmmo(dropWeapon), rounds, launch);
}

bool Game::pickupAmmo() {
    const glm::vec3 playerCentre = playerPos + glm::vec3(0.0f, 0.8f, 0.0f);
    DroppedAmmo* best = nullptr;
    float bestDist = 2.2f;
    for (int i = 0; i < MAX_DROPPED_AMMO; ++i) {
        DroppedAmmo& d = droppedAmmo[i];
        if (!d.active) continue;
        if (!weaponOwned(d.weapon)) continue;
        const glm::vec3 delta = d.position - playerCentre;
        const float horizontal = std::sqrt(delta.x * delta.x + delta.z * delta.z);
        if (horizontal > bestDist || std::abs(delta.y) > 2.4f) continue;
        bestDist = horizontal;
        best = &d;
    }
    if (!best) return false;

    Weapon* weapon = weaponInstance(best->weapon);
    if (!weapon) return false;
    const int added = weapon->addReserveAmmo(best->rounds);
    if (added <= 0) return false;

    if (ammo::valid(best->ammoType) &&
        weapon_defs::ammoAllowedForWeapon(static_cast<int>(best->weapon),
                                          static_cast<int>(best->ammoType))) {
        setWeaponAmmo(best->weapon, best->ammoType);
    }
    // Keep legacy grenade mirrors in sync if a non-firearm pickup is added.
    if (best->weapon == GRENADE) grenadeCount = grenade ? grenade->getAmmo() : 0;
    if (best->weapon == FLASHBANG) flashbangCount = flashbang ? flashbang->getAmmo() : 0;
    if (best->weapon == AP_MINE) apMineCount = apMine ? apMine->getAmmo() : 0;
    if (best->weapon == SMOKE_GRENADE) smokeGrenadeCount = smokeGrenade ? smokeGrenade->getAmmo() : 0;

    playSoundEffect("ammo_pickup", best->position, 0.8f);
    std::cout << "Picked up " << added << " " << ammo::name(best->ammoType)
              << " rounds for " << weapon_defs::def(static_cast<int>(best->weapon)).name
              << std::endl;
    best->active = false;
    return true;
}

void Game::updateDroppedAmmo(float deltaTime) {
    for (int i = 0; i < MAX_DROPPED_AMMO; ++i) {
        DroppedAmmo& d = droppedAmmo[i];
        if (!d.active) continue;
        if (!d.settled) {
            d.velocity.y -= 15.0f * deltaTime;
            d.position += d.velocity * deltaTime;
            float groundY = d.position.y;
            bool found = false;
            if (currentMap) {
                const glm::vec3 mn(d.position.x - 0.12f, d.position.y + 0.2f,
                                   d.position.z - 0.12f);
                const glm::vec3 mx(d.position.x + 0.12f, d.position.y + 0.2f,
                                   d.position.z + 0.12f);
                float height = d.position.y;
                glm::vec3 nrm;
                if (groundSurfaceUnderBox(mn, mx, 18.0f, 1.0f, height, nrm)) {
                    groundY = height;
                    found = true;
                }
            } else {
                found = true;
            }
            if (found && d.position.y <= groundY + 0.12f) {
                d.position.y = groundY + 0.12f;
                d.velocity = glm::vec3(0.0f);
                d.settled = true;
            }
        }
        d.lifetime -= deltaTime;
        if (d.lifetime <= 0.0f) d.active = false;
    }
}

void Game::renderDroppedAmmo() {
    for (int i = 0; i < MAX_DROPPED_AMMO; ++i) {
        const DroppedAmmo& d = droppedAmmo[i];
        if (!d.active) continue;
        // Blink out during the last second of its lifetime.
        if (d.lifetime < 1.0f && std::fmod(d.lifetime, 0.2f) < 0.1f) continue;

        const ammo::Color stripe = ammo::stripeColor(d.ammoType);
        const glm::vec3 stripeColor(stripe.r, stripe.g, stripe.b);
        const bool explosive = d.weapon == RPG;
        const glm::vec3 boxColor = explosive ? glm::vec3(0.28f, 0.20f, 0.14f)
                                             : glm::vec3(0.20f, 0.27f, 0.16f);
        glm::mat4 m = glm::translate(glm::mat4(1.0f), d.position);
        m = glm::rotate(m, glm::radians(d.settled ? 18.0f : 0.0f),
                        glm::vec3(0.0f, 1.0f, 0.0f));
        m = glm::scale(m, explosive ? glm::vec3(0.42f, 0.22f, 0.24f)
                                    : glm::vec3(0.34f, 0.18f, 0.24f));
        renderer.drawCube(m, boxColor);

        // Bright ammo-type band across the lid so the pickup reads at range.
        glm::mat4 band = glm::translate(glm::mat4(1.0f), d.position +
                                        glm::vec3(0.0f, explosive ? 0.02f : 0.10f,
                                                  0.0f));
        band = glm::rotate(band, glm::radians(d.settled ? 18.0f : 0.0f),
                           glm::vec3(0.0f, 1.0f, 0.0f));
        band = glm::scale(band, explosive ? glm::vec3(0.26f, 0.05f, 0.27f)
                                          : glm::vec3(0.20f, 0.055f, 0.255f));
        renderer.drawCube(band, stripeColor);

        // Upright casing(s) poking out of the box for the primary weapons.
        if (!explosive && d.weapon != PISTOL && d.weapon != PRO_PISTOL) {
            glm::mat4 round = glm::translate(
                glm::mat4(1.0f), d.position + glm::vec3(-0.07f, 0.16f, 0.02f));
            round = glm::scale(round, glm::vec3(0.055f, 0.16f, 0.055f));
            renderer.drawCube(round, stripeColor * 0.85f);
            round = glm::translate(
                glm::mat4(1.0f), d.position + glm::vec3(0.06f, 0.155f, -0.02f));
            round = glm::scale(round, glm::vec3(0.050f, 0.15f, 0.050f));
            renderer.drawCube(round, glm::vec3(0.72f, 0.55f, 0.22f));
        }
    }
}

void Game::updateProjectiles(float deltaTime) {
    // Store previous positions for swept collision
    static glm::vec3 prevGrenadePositions[MAX_PROJECTILES];
    
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        if (!projectiles[i].active) continue;
        // Flamethrower fuel puffs use their own fluid physics (drag,
        // buoyancy, turbulence, ground pooling) and resolve their own hits.
        if (projectiles[i].type == 9) {
            updateFlameParticle(i, deltaTime);
            continue;
        }
        {
            // Store position before update
            glm::vec3 prevPos = projectiles[i].position;

            // A timed grenade that has settled on the floor keeps sliding
            // briefly: horizontal speed decays exponentially each frame until
            // friction brings it to rest.
            if (projectiles[i].timeFused && projectiles[i].grounded) {
                const float friction = weapon_defs::floorSlideFriction(
                    projectiles[i].groundTextureId);
                const float slide = std::exp(-friction * deltaTime);
                projectiles[i].velocity.x *= slide;
                projectiles[i].velocity.z *= slide;
                const float planar = std::sqrt(
                    projectiles[i].velocity.x * projectiles[i].velocity.x +
                    projectiles[i].velocity.z * projectiles[i].velocity.z);
                if (planar < 0.04f) {
                    projectiles[i].velocity.x = 0.0f;
                    projectiles[i].velocity.z = 0.0f;
                }
            }
            
            // Ballistic drop per projectile type. Bullets, grenades and
            // flashbangs fall at the full rate; an RPG rocket is powered and
            // mostly flies straight, so it drops far less over distance.
            const bool isRocket = projectiles[i].type == 5;
            const float gravity = isRocket ? 2.0f : 15.0f;
            projectiles[i].velocity.y -= gravity * deltaTime;
            
            // Simple position update
            projectiles[i].position += projectiles[i].velocity * deltaTime;

            // Range falloff uses the distance the round has actually flown,
            // not the shooter-to-target straight line (wall bounces count).
            projectiles[i].distanceTravelled +=
                glm::length(projectiles[i].position - prevPos);

            // Bullets punch a temporary tunnel through smoke. This uses the
            // frame's swept segment so fast rounds cannot skip the cloud.
            const int ptype = projectiles[i].type;
            if ((ptype == 0 || ptype == 3 || ptype == 4 || ptype == 6) &&
                !projectiles[i].isShrapnel &&
                glm::length(projectiles[i].position - prevPos) > 0.001f) {
                carveSmokeHoles(prevPos, projectiles[i].position, 0.9f);
            }

            // Check projectile type using the type field
            bool isGrenade = projectiles[i].type == 1;
            bool isFlashbang = projectiles[i].type == 2;
            bool isRpg = projectiles[i].type == 5;
            bool isSmoke = projectiles[i].type == 8;
            const bool timedThrowable = projectiles[i].timeFused &&
                                        (isGrenade || isFlashbang || isSmoke);

            auto detonateAndDeactivate = [&](const glm::vec3& atPos) {
                if (projectiles[i].detonated || !projectiles[i].active) return; // Prevent double detonation
                projectiles[i].detonated = true;
                projectiles[i].active = false;

                if (isGrenade) {
                    createSimpleExplosion(atPos, &projectiles[i]);
                } else if (isFlashbang) {
                    createFlashbangEffect(atPos);
                } else if (isRpg) {
                    // RPG rocket explodes on impact.
                    createSimpleExplosion(atPos, &projectiles[i]);
                } else if (isSmoke) {
                    spawnSmokeCloud(atPos);
                } else {
                    // Bullets: no explosion, no bounce. Just leave a mark.
                    createBulletHole(atPos, glm::vec3(0.0f, 1.0f, 0.0f));
                }
                activeProjectiles--;
            };

            // Deployed riot-shield walls block projectiles (and absorb shots
            // on their bullet-resistant window when that upgrade is fitted).
            if (!timedThrowable && projectiles[i].active &&
                checkShieldWallProjectile(projectiles[i], prevPos,
                                          projectiles[i].position)) {
                continue;
            }

            // FPV drones are small flying targets: any bullet can shoot them
            // down (the owner's own shot is ignored).
            if (!timedThrowable && projectiles[i].active &&
                checkProjectileDroneCollision(projectiles[i], prevPos)) {
                continue;
            }
            
            // Map block collisions for grenades/flashbangs/rockets/smoke.
            // Impact-fused throwables detonate on contact; timed grenades
            // bounce off the surface (with a little loss) and slide on floors.
            if ((isGrenade || isFlashbang || isRpg || isSmoke) && currentMap) {
                const std::vector<MapBlock>& blocks = currentMap->getCollisionBlocks();
                const glm::vec3 seg = projectiles[i].position - prevPos;
                const float segLength = glm::length(seg);
                const glm::vec3 rayDir =
                    segLength > 0.0001f ? seg / segLength : glm::vec3(0.0f);

                bool surfaceHit = false;
                float nearestT = std::numeric_limits<float>::infinity();
                glm::vec3 hitPoint = projectiles[i].position;
                glm::vec3 hitNormal(0.0f, 1.0f, 0.0f);
                const MapBlock* hitBlock = nullptr;

                if (segLength > 0.0001f) {
                    for (const MapBlock& block : blocks) {
                        if (!block.solid) continue;
                        const MapBlockRayHit hit =
                            intersectMapBlockRay(block, prevPos, rayDir, segLength);
                        if (hit.hit && hit.distance <= segLength + 0.001f &&
                            hit.distance < nearestT) {
                            nearestT = hit.distance;
                            hitPoint = hit.point;
                            hitNormal = hit.normal;
                            hitBlock = &block;
                            surfaceHit = true;
                        }
                    }
                }
                // Fallback for a projectile that ended inside a block (e.g.
                // spawned embedded or moved less than a frame's epsilon):
                // push it out through the nearest oriented face.
                if (!surfaceHit) {
                    for (const MapBlock& block : blocks) {
                        if (!block.solid ||
                            !block.containsPoint(projectiles[i].position)) continue;
                        glm::vec3 ax, ay, az;
                        mapBlockBasis(block, ax, ay, az);
                        const glm::vec3 rel = projectiles[i].position - block.position;
                        const glm::vec3 local(glm::dot(rel, ax), glm::dot(rel, ay),
                                              glm::dot(rel, az));
                        const glm::vec3 half = block.scale * 0.5f;
                        int axis = 0;
                        float bestPen = 1.0e30f;
                        for (int a = 0; a < 3; ++a) {
                            const float pen = half[a] - std::abs(local[a]);
                            if (pen < bestPen) { bestPen = pen; axis = a; }
                        }
                        const glm::vec3 axes[3] = {ax, ay, az};
                        const float sign = local[axis] >= 0.0f ? 1.0f : -1.0f;
                        hitNormal = axes[axis] * sign;
                        hitPoint = projectiles[i].position + hitNormal * bestPen;
                        hitBlock = &block;
                        surfaceHit = true;
                        break;
                    }
                }

                if (surfaceHit) {
                    if (timedThrowable) {
                        // Keep the grenade on the surface and reflect the
                        // normal velocity component. Floors use a lower
                        // restitution and keep some tangential speed so it
                        // skids before friction stops it.
                        projectiles[i].position = hitPoint + hitNormal * 0.015f;
                        glm::vec3 v = projectiles[i].velocity;
                        const float vn = glm::dot(v, hitNormal);
                        const bool floor = hitNormal.y > 0.55f;
                        const int floorTex = hitBlock ? hitBlock->textureId : -1;
                        const float restitution = floor ? 0.22f : 0.55f;
                        const float tangentKeep = floor
                            ? weapon_defs::floorImpactGrip(floorTex)
                            : 0.88f;
                        if (floor) projectiles[i].groundTextureId = floorTex;
                        if (vn < 0.0f) {
                            const glm::vec3 tangent = v - hitNormal * vn;
                            float bounce = -vn * restitution;
                            if (floor && bounce < 0.40f) bounce = 0.0f;
                            v = tangent * tangentKeep + hitNormal * bounce;
                            if (floor && bounce <= 0.0f) {
                                v.y = 0.0f;
                                projectiles[i].grounded = true;
                            } else if (floor) {
                                projectiles[i].grounded = false;
                            }
                        } else if (floor) {
                            v.y = std::max(0.0f, v.y);
                            projectiles[i].grounded = true;
                        }
                        if (!floor) projectiles[i].grounded = false;
                        projectiles[i].velocity = v;
                        projectiles[i].bounces += 1;
                        if (projectiles[i].bounces <= 4) {
                            playSoundEffect("bullet_impact",
                                             projectiles[i].position, 0.35f, 1.2f);
                        }
                    } else {
                        projectiles[i].position = hitPoint;
                        detonateAndDeactivate(projectiles[i].position);
                    }
                }
                if (timedThrowable) {
                    projectilePrevPosInitialized[i] = true;
                    projectilePrevPos[i] = projectiles[i].position;
                }
                // Store current position for next frame
                prevGrenadePositions[i] = projectiles[i].position;
            }
            
            // World boundary: use the loaded map's real extent. The old fixed
            // 20-unit box was inside the walls of the larger maps, so bullets
            // and grenades vanished in mid-air. The +2 margin is only a
            // fallback for maps without solid outer walls.
            const glm::vec3 mapHalf = currentMap ? currentMap->getDimensions() * 0.5f
                                                 : glm::vec3(20.0f);
            const float boundX = mapHalf.x + 2.0f;
            const float boundZ = mapHalf.z + 2.0f;
            const float maxY = std::max(20.0f, mapHalf.y * 2.0f + 5.0f);
            bool hitBoundary =
                projectiles[i].position.x > boundX || projectiles[i].position.x < -boundX ||
                projectiles[i].position.z > boundZ || projectiles[i].position.z < -boundZ ||
                projectiles[i].position.y <= -10.0f || projectiles[i].position.y > maxY;

            if (hitBoundary) {
                // Clamp so effects/holes spawn near the boundary, not far outside it.
                glm::vec3 clamped = projectiles[i].position;
                clamped.x = std::min(boundX, std::max(-boundX, clamped.x));
                clamped.z = std::min(boundZ, std::max(-boundZ, clamped.z));
                clamped.y = std::max(-9.8f, std::min(maxY - 0.1f, clamped.y));

                // Timed grenades bounce off the map bounds and only detonate
                // if they fall out of the bottom of the world.
                if (timedThrowable && projectiles[i].position.y > -9.5f) {
                    if (projectiles[i].position.x > boundX) {
                        projectiles[i].velocity.x = -std::abs(projectiles[i].velocity.x) * 0.55f;
                    } else if (projectiles[i].position.x < -boundX) {
                        projectiles[i].velocity.x = std::abs(projectiles[i].velocity.x) * 0.55f;
                    }
                    if (projectiles[i].position.z > boundZ) {
                        projectiles[i].velocity.z = -std::abs(projectiles[i].velocity.z) * 0.55f;
                    } else if (projectiles[i].position.z < -boundZ) {
                        projectiles[i].velocity.z = std::abs(projectiles[i].velocity.z) * 0.55f;
                    }
                    if (projectiles[i].position.y > maxY) {
                        projectiles[i].velocity.y = -std::abs(projectiles[i].velocity.y) * 0.40f;
                    }
                    projectiles[i].position = clamped;
                } else {
                    detonateAndDeactivate(clamped);
                    continue;
                }
            }

            if (timedThrowable) {
                // Timed grenades use fuseTimer, not the generic lifetime.
                projectiles[i].fuseTimer -= deltaTime;
                if (projectiles[i].fuseTimer <= 0.0f) {
                    detonateAndDeactivate(projectiles[i].position);
                    continue;
                }
            } else {
                // Update lifetime
                projectiles[i].lifetime -= deltaTime;

                // Detonate / expire with no bounce
                if (projectiles[i].lifetime <= 0.0f) {
                    // Grenade, RPG rocket, Flashbang or smoke canister -> pop.
                    if (isGrenade || isFlashbang || isRpg || isSmoke) {
                        detonateAndDeactivate(projectiles[i].position);
                    } else {
                        projectiles[i].active = false;
                        activeProjectiles--;
                    }
                    continue;
                }
            }

            // Vehicles are solid targets: AP rounds can penetrate their
            // armour and damage modules; non-penetrating rounds bounce off.
            if (!timedThrowable && checkProjectileVehicleCollision(projectiles[i])) {
                continue;
            }

            // Check collision with enemies first. Timed grenades pass through
            // bodies and keep rolling until their fuse expires.
            bool hitTarget = false;
            if (!timedThrowable) {
                hitTarget = checkProjectileEnemyCollision(projectiles[i]);
                if (projectiles[i].owner == 0 &&
                    ((networkClient && networkClient->isConnected()) || localBots_)) {
                    // Our own shot: remote bodies are either network-relayed or
                    // single-player bots. The hit is resolved on this client
                    // (see checkProjectileRemoteCollision).
                    hitTarget = checkProjectileRemoteCollision(projectiles[i]) || hitTarget;
                }
            }
            if (hitTarget && projectiles[i].active) {
                // Smoke pops on contact regardless of who threw it. It deals
                // no damage, so there is nothing to authorise server-side.
                if (projectiles[i].type == 8) {
                    projectiles[i].detonated = true;
                    projectiles[i].active = false;
                    --activeProjectiles;
                    spawnSmokeCloud(projectiles[i].position);
                    std::cout << "Smoke canister hit a player! Active: "
                              << activeProjectiles << std::endl;
                    continue;
                }
                // A throwable/rocket that hits a body detonates right there
                // (the server only relays blasts that hit the map).
                const bool localBlast =
                    (projectiles[i].type == 1 || projectiles[i].type == 2 ||
                     projectiles[i].type == 5) && projectiles[i].owner == 0;
                if (localBlast) {
                    projectiles[i].detonated = true;
                    projectiles[i].active = false;
                    activeProjectiles--;
                    if (projectiles[i].type == 1 || projectiles[i].type == 5) {
                        // The blast itself reports damage to nearby remote
                        // players (see createSimpleExplosion).
                        createSimpleExplosion(projectiles[i].position, &projectiles[i]);
                    } else {
                        createFlashbangEffect(projectiles[i].position);
                    }
                    std::cout << "Throwable hit a player! Active: " << activeProjectiles << std::endl;
                    continue;
                }

                // Create simple explosion for grenades
                bool isGrenade = projectiles[i].type == 1;
                bool isFlashbang = projectiles[i].type == 2;
                bool isRpg = projectiles[i].type == 5;

                // Every projectile reports itself as the blast source: blasts
                // from other players' relays never damage us from here (see
                // createSimpleExplosion). Local shots reach this branch only
                // against a bot (a remote player hit was handled above).
                if (isGrenade || isRpg) {
                    if (!projectiles[i].detonated) {
                        projectiles[i].detonated = true;
                        projectiles[i].active = false;
                        activeProjectiles--;
                        createSimpleExplosion(projectiles[i].position, &projectiles[i]);
                    }
                }
                // Create flashbang effect for flashbangs when they expire
                else if (isFlashbang) {
                    if (!projectiles[i].detonated) {
                        projectiles[i].detonated = true;
                        projectiles[i].active = false;
                        activeProjectiles--;
                        createFlashbangEffect(projectiles[i].position);
                    }
                }
                // Deactivate projectile (bullets)
                else {
                    if (projectiles[i].active) {
                        projectiles[i].active = false;
                        activeProjectiles--;
                    }
                }
                std::cout << "Projectile hit enemy! Active: " << activeProjectiles << std::endl;
            }

            // Relayed bullets: stop at our own body. The shooter resolves the
            // damage; this only ends the visible bullet where it hits us.
            if (!timedThrowable && projectiles[i].active &&
                checkProjectilePlayerBody(projectiles[i])) {
                continue;
            }

            // Timed grenades already resolved their map / boundary collisions
            // above; keep their sweep state in sync and skip the generic wall
            // test (which would otherwise detonate them on contact).
            if (timedThrowable) {
                projectilePrevPosInitialized[i] = true;
                projectilePrevPos[i] = projectiles[i].position;
                continue;
            }

            // Check collision with walls (different behavior for different projectile types)
            if (checkProjectileCollision(projectiles[i]) && projectiles[i].active) {
                // Check projectile type by type field
                bool isGrenade = projectiles[i].type == 1;
                bool isFlashbang = projectiles[i].type == 2;
                // Bullet types: pistol 0, shotgun pellet 3, sniper 4.
                // The sniper round used to be missing here, so it passed
                // straight through walls for its full lifetime.
                const bool isBullet = projectiles[i].type == 0 ||
                                      projectiles[i].type == 3 ||
                                      projectiles[i].type == 4 ||
                                      projectiles[i].type == 6;

                if (isBullet) {
                    // Fragmentation rounds shatter on cover too: the cone is
                    // sprayed from the impact before this round is retired.
                    if (!projectiles[i].isFragment) {
                        applyFragmentationCone(projectiles[i],
                                               projectiles[i].position,
                                               projectiles[i].velocity);
                    }
                    // Bullets: simple impact, no bounce, no explosion
                    playSoundEffect("bullet_impact", projectiles[i].position, 0.6f);
                    createBulletHole(projectiles[i].position, glm::vec3(0.0f, 1.0f, 0.0f)); // Default normal up
                    projectiles[i].active = false;
                    activeProjectiles--;
                    std::cout << "Bullet hit wall! Active: " << activeProjectiles << std::endl;
                }
                else if (isGrenade) {
                    // Grenades: explode on wall hit
                    if (!projectiles[i].detonated) {
                        projectiles[i].detonated = true;
                        projectiles[i].active = false;
                        activeProjectiles--;
                        createSimpleExplosion(projectiles[i].position, &projectiles[i]);
                    }
                    std::cout << "Grenade exploded on wall! Active: " << activeProjectiles << std::endl;
                }
                else if (isFlashbang) {
                    // Flashbangs: flash effect on wall hit
                    if (!projectiles[i].detonated) {
                        projectiles[i].detonated = true;
                        projectiles[i].active = false;
                        activeProjectiles--;
                        createFlashbangEffect(projectiles[i].position);
                    }
                    std::cout << "Flashbang hit wall! Active: " << activeProjectiles << std::endl;
                }
                else if (projectiles[i].type == 5) {
                    // RPG rocket: explode on wall hit
                    if (!projectiles[i].detonated) {
                        projectiles[i].detonated = true;
                        projectiles[i].active = false;
                        activeProjectiles--;
                        createSimpleExplosion(projectiles[i].position, &projectiles[i]);
                    }
                    std::cout << "RPG exploded on wall! Active: " << activeProjectiles << std::endl;
                }
                else if (projectiles[i].type == 8) {
                    // Smoke canister: pop the cloud where it lands.
                    if (!projectiles[i].detonated) {
                        projectiles[i].detonated = true;
                        projectiles[i].active = false;
                        activeProjectiles--;
                        spawnSmokeCloud(projectiles[i].position);
                    }
                    std::cout << "Smoke canister landed! Active: " << activeProjectiles << std::endl;
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Flamethrower simulation
// ---------------------------------------------------------------------------

bool Game::emitFlamethrowerJet(float spreadScale) {
    const glm::vec3 forward = glm::length(camera.Front) > 0.0001f
                                  ? glm::normalize(camera.Front)
                                  : glm::vec3(0.0f, 0.0f, -1.0f);
    glm::vec3 right = glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f));
    if (glm::length(right) < 0.0001f) right = camera.Right;
    if (glm::length(right) < 0.0001f) right = glm::vec3(1.0f, 0.0f, 0.0f);
    right = glm::normalize(right);
    const glm::vec3 up = glm::normalize(glm::cross(right, forward));

    // Desired nozzle position. Pull it back to the camera if a wall is closer
    // than the muzzle offset, so firing while hugging cover cannot spawn the
    // fuel jet behind the wall.
    glm::vec3 origin = camera.Position +
        forward * flamethrower::kMuzzleForward +
        right * flamethrower::kMuzzleRight -
        up * flamethrower::kMuzzleDown;
    if (currentMap) {
        const glm::vec3 seg = origin - camera.Position;
        const float len = glm::length(seg);
        if (len > 0.001f) {
            const glm::vec3 dir = seg / len;
            float nearest = len;
            for (const MapBlock& block : currentMap->getCollisionBlocks()) {
                if (!block.solid) continue;
                const MapBlockRayHit hit =
                    intersectMapBlockRay(block, camera.Position, dir, len);
                if (hit.hit && hit.distance < nearest) nearest = hit.distance;
            }
            if (nearest < len) {
                origin = camera.Position +
                         forward * std::max(0.0f, nearest - 0.04f);
            }
        }
    }

    const float control = effectiveWeaponControl();
    const float controlSpread = 1.0f + (1.0f - control) * 1.5f;
    bool spawned = false;
    for (int puff = 0; puff < flamethrower::kPuffsPerEmission; ++puff) {
        const bool wisp = puff > 0;
        const float angle = static_cast<float>(std::rand()) /
                            static_cast<float>(RAND_MAX) * 6.2831853f;
        const float radial = std::sqrt(static_cast<float>(std::rand()) /
                                       static_cast<float>(RAND_MAX));
        const float tanSpread = std::tan(
            flamethrower::kSpread *
            std::max(0.15f, spreadScale) * controlSpread *
            (wisp ? 1.22f : 1.0f)) * radial;
        const glm::vec3 dir = glm::normalize(
            forward + right * (std::cos(angle) * tanSpread) +
            up * (std::sin(angle) * tanSpread));
        const float jitter =
            1.0f + (static_cast<float>(std::rand()) /
                    static_cast<float>(RAND_MAX) * 2.0f - 1.0f) *
                       flamethrower::kSpeedJitter;
        const float speed = flamethrower::kInitialSpeed * jitter *
                            (wisp ? 0.92f : 1.0f);
        const float lifetime =
            flamethrower::kParticleLifetime *
            (1.0f + (static_cast<float>(std::rand()) /
                     static_cast<float>(RAND_MAX) * 2.0f - 1.0f) *
                        flamethrower::kLifetimeJitter);
        if (createProjectile(origin, dir * speed, lifetime, 0u, 9,
                             ammo::INCENDIARY)) {
            const int slot = lastCreatedProjectile_;
            if (slot >= 0) {
                projectiles[slot].flameLife = lifetime;
                projectiles[slot].radius = flamethrower::kStartRadius;
                projectiles[slot].damageScale =
                    wisp ? flamethrower::kWispDamageScale : 1.0f;
                projectiles[slot].seed =
                    static_cast<float>(std::rand()) /
                    static_cast<float>(RAND_MAX);
            }
            spawned = true;
        }
    }
    return spawned;
}

void Game::spawnFirePatch(const glm::vec3& position, float radius) {
    radius = glm::clamp(radius, 0.45f, 2.4f);
    const float floorY = position.y + 0.025f;

    // Merge into an existing nearby fire on the same floor level: a steady
    // stream keeps one fire alive instead of stacking overlapping DPS zones.
    FirePatch* merge = nullptr;
    float mergeDistance = 1.0e9f;
    for (FirePatch& patch : firePatches) {
        if (!patch.active) continue;
        if (std::abs(patch.position.y - floorY) > 0.65f) continue;
        const float dx = patch.position.x - position.x;
        const float dz = patch.position.z - position.z;
        const float d = std::sqrt(dx * dx + dz * dz);
        const float limit = std::max(0.70f, patch.radius * 0.95f);
        if (d > limit || d >= mergeDistance) continue;
        mergeDistance = d;
        merge = &patch;
    }
    if (merge) {
        merge->position.x += (position.x - merge->position.x) * 0.25f;
        merge->position.z += (position.z - merge->position.z) * 0.25f;
        merge->position.y = floorY;
        merge->radius = std::min(1.65f, std::max(merge->radius, radius));
        merge->age = std::min(merge->age, 0.35f);
        merge->lifetime = std::max(merge->lifetime,
                                   merge->age + flamethrower::kPatchLifetime * 0.9f);
        merge->dps = std::max(merge->dps, flamethrower::kPatchDps);
        return;
    }

    FirePatch* slot = nullptr;
    for (FirePatch& patch : firePatches) {
        if (!patch.active) { slot = &patch; break; }
    }
    if (!slot) {
        // Recycle the patch closest to burning out.
        slot = &firePatches[0];
        float bestRemaining = 1.0e9f;
        for (FirePatch& patch : firePatches) {
            const float remaining = patch.lifetime - patch.age;
            if (remaining < bestRemaining) {
                bestRemaining = remaining;
                slot = &patch;
            }
        }
    }

    slot->position = glm::vec3(position.x, floorY, position.z);
    slot->radius = radius;
    slot->age = 0.0f;
    slot->lifetime = flamethrower::kPatchLifetime *
                     (0.88f + static_cast<float>(std::rand()) /
                                  static_cast<float>(RAND_MAX) * 0.24f);
    slot->dps = flamethrower::kPatchDps;
    const float s = std::sin(position.x * 12.9898f + position.z * 78.233f) *
                    43758.5453f;
    slot->seed = s - std::floor(s);
    slot->active = true;
}

void Game::updateFlameParticle(int index, float deltaTime) {
    Projectile& p = projectiles[index];
    if (!p.active) return;

    const float dt = std::max(0.0f, std::min(deltaTime, 0.05f));
    const glm::vec3 prevPos = p.position;
    p.age += dt;
    p.lifetime -= deltaTime;

    const float life = std::max(0.01f, p.flameLife);
    if (p.lifetime <= 0.0f || p.age >= life) {
        p.active = false;
        if (activeProjectiles > 0) --activeProjectiles;
        return;
    }

    const float t = glm::clamp(p.age / life, 0.0f, 1.0f);
    p.radius = glm::mix(flamethrower::kStartRadius,
                        flamethrower::kEndRadius, std::sqrt(t));
    const float heat = glm::clamp(
        (p.age - flamethrower::kIgnitionDelay) / flamethrower::kHeatRamp,
        0.0f, 1.0f) * (1.0f - 0.35f * t);

    // Aerodynamic drag (linear + quadratic) acts opposite the velocity. This
    // brakes the jet quickly, letting the hot gas linger and rise instead of
    // flying like a bullet.
    float speed = glm::length(p.velocity);
    if (speed > 0.0001f) {
        const glm::vec3 dir = p.velocity / speed;
        const float dragAccel =
            flamethrower::kDragLinear * speed +
            flamethrower::kDragQuadratic * speed * speed;
        speed = std::max(0.0f, speed - dragAccel * dt);
        p.velocity = dir * speed;
    }

    // Hot combustion gas is buoyant; the unignited first few centimetres of
    // fuel still fall a little under gravity. Turbulence billows the plume.
    const float phase = p.seed * 6.2831853f;
    p.velocity.y += (flamethrower::kBuoyancy * heat -
                     0.6f * (1.0f - heat)) * dt;
    const float churn = flamethrower::kTurbulence * (1.0f - 0.35f * t);
    p.velocity.x += std::sin(p.age * 9.0f + phase) * churn * dt;
    p.velocity.z += std::cos(p.age * 7.5f + phase * 1.7f) * churn * dt;
    p.velocity.y += std::sin(p.age * 11.0f + phase * 0.6f) * churn * 0.45f * dt;

    p.position += p.velocity * dt;
    const float stepLength = glm::length(p.position - prevPos);
    p.distanceTravelled += stepLength;
    const float energy = glm::clamp(1.0f - 0.55f * t, 0.35f, 1.0f);
    const float hitRadius = 0.12f + (p.radius - flamethrower::kStartRadius) * 0.65f;

    // World bounds: a puff that leaves the map simply burns out.
    const glm::vec3 mapHalf = currentMap ? currentMap->getDimensions() * 0.5f
                                         : glm::vec3(50.0f);
    const float boundX = mapHalf.x + 2.0f;
    const float boundZ = mapHalf.z + 2.0f;
    const float maxY = std::max(20.0f, mapHalf.y * 2.0f + 5.0f);
    if (p.position.y <= -10.0f || p.position.y > maxY ||
        std::abs(p.position.x) > boundX || std::abs(p.position.z) > boundZ) {
        p.active = false;
        if (activeProjectiles > 0) --activeProjectiles;
        return;
    }

    // Swept body contacts. Each puff can hurt a given body once; the stream
    // as a whole keeps dealing damage as new puffs arrive.
    if (p.owner == 0) {
        for (int i = 0; i < MAX_ENEMIES; ++i) {
            const uint32_t bit = 1u << i;
            if (p.hitMask & bit) continue;
            Enemy& enemy = enemies[i];
            if (!enemy.active || !enemy.alive) continue;
            const glm::vec3 feet(enemy.x, enemy.y, enemy.z);
            const ProjectileSweepHit hit =
                sweepProjectileAgainstBody(prevPos, p.position, feet, hitRadius);
            if (!hit.hit) continue;
            if (projectileWallBetween(p, prevPos, hit.point)) continue;
            p.hitMask |= bit;

            const float damage = flamethrower::kDirectDamage * p.damageScale * energy;
            applyEnemyDamage(enemy, damage);
            applyBurnToEnemy(enemy, flamethrower::kBurnDps * p.damageScale,
                             flamethrower::kBurnDuration);
            if (flameHitSoundCooldown_ <= 0.0f) {
                playSoundEffect("hit_flesh", hit.point, 0.45f, 0.92f);
                playUiSound("hitmarker");
                flameHitSoundCooldown_ = 0.09f;
            }
        }

        // Networked bodies / offline bots.
        for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
            const uint32_t bit = 1u << (10 + i);
            if (p.hitMask & bit) continue;
            RemotePlayer& remote = remotePlayers[i];
            if (!remote.active || remote.isDead) continue;
            if (networkClient && remote.id == networkClient->getClientId()) continue;
            if (remoteIdInVehicle(remote.id)) continue;
            const ProjectileSweepHit hit = sweepProjectileAgainstStanceBody(
                prevPos, p.position, remote.position, remote.yaw, hitRadius,
                remote.stance);
            if (!hit.hit) continue;
            if (projectileWallBetween(p, prevPos, hit.point)) continue;
            p.hitMask |= bit;

            const float damage = flamethrower::kDirectDamage * p.damageScale * energy;
            if (networkClient && networkClient->isConnected()) {
                const uint16_t packetDamage = static_cast<uint16_t>(
                    std::max(1.0f, std::round(damage)));
                networkClient->sendPlayerDamage(
                    remote.id, packetDamage, 9,
                    static_cast<uint8_t>(ammo::INCENDIARY));
                PvpRemote& book = pvpRemotes_[i];
                book.lastHitTime = static_cast<float>(glfwGetTime());
                book.health = std::max(0.0f, book.health - damage);
                book.damageSent += static_cast<int>(packetDamage);
                book.pending = true;
                book.sentAt = std::chrono::steady_clock::now();
            } else {
                damageLocalBot(remote.id, damage);
            }
            RemoteBurn& burn = remoteBurns_[i];
            burn.time = std::max(burn.time, flamethrower::kBurnDuration);
            burn.dps = std::max(burn.dps,
                                flamethrower::kBurnDps * p.damageScale);
            remote.anim.damage = 1.0f;
            if (flameHitSoundCooldown_ <= 0.0f) {
                playSoundEffect("hit_flesh", hit.point, 0.45f, 0.92f);
                playUiSound("hitmarker");
                flameHitSoundCooldown_ = 0.09f;
            }
        }
    } else {
        // A relayed enemy flame stops on our body. The shooter's client sends
        // the direct damage packet; locally we only show the burning effect.
        const uint32_t localBit = 1u << 26;
        if (!(p.hitMask & localBit) && !isDead) {
            const ProjectileSweepHit hit = sweepProjectileAgainstStanceBody(
                prevPos, p.position, playerPos, camera.Yaw, hitRadius,
                static_cast<uint8_t>(stance_));
            if (hit.hit && !projectileWallBetween(p, prevPos, hit.point)) {
                p.hitMask |= localBit;
                applyBurnToPlayer(flamethrower::kBurnDps,
                                  flamethrower::kBurnDuration);
                p.lifetime = std::min(p.lifetime, 0.08f);
            }
        }
    }

    // Map collision: burning fuel splashes and pools on walkable surfaces.
    if (currentMap && stepLength > 0.001f) {
        const glm::vec3 segment = p.position - prevPos;
        const glm::vec3 dir = segment / stepLength;
        float nearestT = std::numeric_limits<float>::infinity();
        MapBlockRayHit nearestHit;
        const MapBlock* hitBlock = nullptr;
        for (const MapBlock& block : currentMap->getCollisionBlocks()) {
            if (!block.solid) continue;
            const MapBlockRayHit hit =
                intersectMapBlockRay(block, prevPos, dir, stepLength);
            if (hit.hit && hit.distance < nearestT) {
                nearestT = hit.distance;
                nearestHit = hit;
                hitBlock = &block;
            }
        }
        if (hitBlock && nearestT <= stepLength) {
            p.position = nearestHit.point;
            if (nearestHit.normal.y > 0.55f) {
                spawnFirePatch(nearestHit.point,
                               flamethrower::kPatchRadius *
                                   (0.85f + 0.15f * energy));
            }
            p.active = false;
            if (activeProjectiles > 0) --activeProjectiles;
            return;
        }
    }
}

void Game::updateFirePatches(float deltaTime) {
    if (flameHitSoundCooldown_ > 0.0f) {
        flameHitSoundCooldown_ = std::max(0.0f, flameHitSoundCooldown_ - deltaTime);
    }

    for (FirePatch& patch : firePatches) {
        if (!patch.active) continue;
        patch.age += deltaTime;
        if (patch.age >= patch.lifetime) {
            patch.active = false;
            continue;
        }
        const float fadeIn = glm::clamp(patch.age / 0.12f, 0.0f, 1.0f);
        const float fadeOut = glm::clamp(
            (patch.lifetime - patch.age) / 0.55f, 0.0f, 1.0f);
        const float strength = std::min(fadeIn, fadeOut);
        const float dps = patch.dps * (0.55f + 0.45f * strength);
        const float reach = patch.radius + 0.15f;

        for (Enemy& enemy : enemies) {
            if (!enemy.active || !enemy.alive) continue;
            const glm::vec3 feet(enemy.x, enemy.y, enemy.z);
            if (distanceToBody(patch.position, feet) <= reach) {
                applyBurnToEnemy(enemy, dps, flamethrower::kPatchBurnRefresh);
                enemy.anim.damage = std::max(enemy.anim.damage, 0.35f);
            }
        }

        for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
            RemotePlayer& remote = remotePlayers[i];
            if (!remote.active || remote.isDead) continue;
            if (distanceToStanceBody(patch.position, remote.position,
                                     remote.yaw, remote.stance) <= reach) {
                RemoteBurn& burn = remoteBurns_[i];
                burn.time = std::max(burn.time, flamethrower::kPatchBurnRefresh);
                burn.dps = std::max(burn.dps, dps);
                remote.anim.damage = std::max(remote.anim.damage, 0.35f);
            }
        }

        if (!isDead &&
            distanceToStanceBody(patch.position, playerPos, camera.Yaw,
                                 static_cast<uint8_t>(stance_)) <= reach) {
            applyBurnToPlayer(dps, flamethrower::kPatchBurnRefresh);
        }
    }
}

void Game::createSimpleExplosion(glm::vec3 position, const Projectile* source) {
    // Grenade launcher shells dispatch on their selected ammunition payload.
    if (source && source->type == 1) {
        if (source->ammoType == ammo::GL_SMOKE) {
            spawnSmokeCloud(position);
            return;
        }
        if (source->ammoType == ammo::GL_GAS) {
            spawnGasCloud(position);
            return;
        }
        if (source->ammoType == ammo::GL_EMP) {
            detonateEmpGrenade(position);
            return;
        }
    }
    // RPG warheads carry their own explosive profile; grenades keep the
    // baseline blast. Armour interaction also follows the round type.
    const ammo::Type blastAmmo = source ? source->ammoType : ammo::FMJ;
    const bool isWarhead = source && source->type == 5;
    const float blastDamage =
        isWarhead ? explosionDamage_ * ammo::spec(blastAmmo).unarmoredScale
                  : explosionDamage_;

    std::cout << "BOOM! Grenade exploded at: (" << position.x << ", " << position.y << ", " << position.z << ")" << std::endl;

    // 3D boom at the blast position (attenuated/panned from the camera).
    playSoundEffect("explosion", position);

    // A blast pushes nearby smoke outward, opening a temporary gap even
    // without hitting the cloud directly.
    pushSmokeFromBlast(position, explosionRadius_ * 2.4f, 11.0f);
    
    // Explosion visual: a particle fireball / smoke cloud rendered by
    // renderExplosions(). No opaque placeholder cube.
    for (int i = 0; i < MAX_EXPLOSIONS; i++) {
        if (!explosions[i].active) {
            explosions[i] = Explosion{};
            explosions[i].position = position;
            explosions[i].scale = 0.5f;
            explosions[i].maxScale = std::max(3.0f, explosionRadius_ * 0.9f);
            explosions[i].lifetime = 0.75f;
            explosions[i].active = true;
            explosions[i].color = glm::vec3(1.0f, 0.48f, 0.10f);
            explosions[i].age = 0.0f;
            explosions[i].duration = explosions[i].lifetime;
            explosions[i].seed = static_cast<float>(
                (std::rand() % 100000) + 1) / 100000.0f;
            break;
        }
    }
    
    // Damage nearby enemies. Explosions have no distance falloff: touching the
    // blast (within its radius) always deals the same damage.
    const float explosionRadius = explosionRadius_;
    for (int j = 0; j < MAX_ENEMIES; j++) {
        if (enemies[j].active && enemies[j].alive) {
            glm::vec3 enemyFeet(enemies[j].x, enemies[j].y, enemies[j].z);
            const float enemyHeight =
                bodyHeight *
                (isUndeadMode() ? undead::def(enemies[j].undeadKind).scale : 1.0f) *
                std::max(0.25f, enemies[j].sizeScale);
            float distance = distanceToBody(position, enemyFeet, enemyHeight);
            if (distance < explosionRadius) {
                float scaleMult = 1.0f;
                if (isUndeadMode() || enemies[j].undeadActor) {
                    scaleMult = undeadIncomingDamageScale(
                        enemies[j], UNDEAD_DMG_EXPLOSION, glm::vec3(0.0f));
                }
                applyEnemyDamage(enemies[j], blastDamage * scaleMult);
                playUiSound("hitmarker");
                std::cout << "Enemy hit by explosion! Health: " << enemies[j].health << std::endl;

                if (!enemies[j].alive) {
                    std::cout << "Enemy killed by explosion!" << std::endl;
                }
            }
        }
    }
    
    // A blast relayed from another player only draws its effect here: the
    // thrower's client is the one that resolves the damage (see below) and
    // reports it to the server.
    const bool localBlast = !source || source->owner == 0;
    if (networkClient && networkClient->isConnected() && !localBlast) {
        return;
    }

    // Sharpnel burst: even azimuth coverage with two upward layers, plus a
    // direct radial shrapnel check for bodies just outside the fireball. The
    // owner's own body is ignored by the projectile hit rules (blast
    // self-damage above handles that).
    {
        const uint32_t owner = source ? source->owner : 0u;
        const float shardDamage = std::max(6.0f, blastDamage * 0.18f);
        const float seedAngle = std::abs(position.x * 1.7f +
                                        position.z * 2.3f + position.y * 3.1f);
        constexpr int kAzimuths = 18;
        constexpr float kLayers[2] = {0.06f, 0.52f};
        for (int layer = 0; layer < 2; ++layer) {
            const float y = kLayers[layer];
            const float ring = std::sqrt(std::max(0.0f, 1.0f - y * y));
            for (int a = 0; a < kAzimuths; ++a) {
                const int k = layer * kAzimuths + a;
                const float theta = seedAngle +
                    6.2831853f * static_cast<float>(a) /
                        static_cast<float>(kAzimuths);
                glm::vec3 dir(std::cos(theta) * ring, y,
                              std::sin(theta) * ring);
                dir = glm::normalize(dir);
                const float speed = 13.0f + static_cast<float>((k * 7) % 9);
                if (!createProjectile(position + dir * 0.25f, dir * speed,
                                      0.72f, owner, 3, ammo::FMJ)) {
                    break;
                }
                const int slot = lastCreatedProjectile_;
                if (slot >= 0) {
                    projectiles[slot].isShrapnel = true;
                    projectiles[slot].shrapnelDamage = shardDamage;
                    projectiles[slot].wallPower = 0.0f;
                    projectiles[slot].damageScale = 1.0f;
                }
            }
        }

        // A body just outside the fireball can still catch a shrapnel hit.
        const float shrapnelRange = explosionRadius_ * 2.4f;
        for (int j = 0; j < MAX_ENEMIES; ++j) {
            Enemy& enemy = enemies[j];
            if (!enemy.active || !enemy.alive) continue;
            const glm::vec3 enemyFeet(enemy.x, enemy.y, enemy.z);
            const float enemyHeight =
                bodyHeight *
                (isUndeadMode() ? undead::def(enemy.undeadKind).scale : 1.0f) *
                std::max(0.25f, enemy.sizeScale);
            const float dist = distanceToBody(position, enemyFeet, enemyHeight);
            if (dist <= explosionRadius || dist > shrapnelRange) continue;
            const glm::vec3 chest = enemyFeet +
                                    glm::vec3(0.0f, enemyHeight * 0.55f, 0.0f);
            if (wallThicknessBetween(position, chest) > 0.08f) continue;
            const float falloff = glm::clamp(
                1.0f - (dist - explosionRadius) /
                    std::max(0.1f, shrapnelRange - explosionRadius),
                0.35f, 1.0f);
            applyEnemyDamage(enemy, shardDamage * falloff);
        }
    }

    // Explosions also strike nearby vehicles (the local player's own vehicle
    // is handled through applyPlayerDamage below so it is not hit twice).
    applyExplosionToVehicles(position, explosionRadius_, blastDamage, blastAmmo);

    // Damage the local player if the blast reaches the body. No falloff: a hit
    // always deals the same explosion damage (only the hit zone is ignored,
    // because an explosion has no "head shot").
    const float playerDistance = distanceToStanceBody(
        position, playerPos, camera.Yaw, static_cast<uint8_t>(stance_));
    if (playerDistance < explosionRadius) {
        applyPlayerDamage(blastDamage * roleExplosiveSelfDamageScale(),
                          blastAmmo);
        damageEffectTime = std::max(damageEffectTime, 1.5f); // Longer screen effect
    }

    // Our own grenade also has to hurt the remote bodies around the blast.
    // Networked clients only see the relayed projectile and deliberately do
    // not apply blast damage themselves (the server is the single authority);
    // offline bots are damaged by the local host.
    if ((networkClient && networkClient->isConnected()) || localBots_) {
        checkExplosionRemoteCollision(position, explosionRadius, blastDamage, blastAmmo);
    }
}

void Game::createFlashbangEffect(glm::vec3 position, bool blindLocal) {
    std::cout << "FLASH! Flashbang detonated at: (" << position.x << ", " << position.y << ", " << position.z << ")" << std::endl;

    playSoundEffect("flashbang_explode", position);
    float flashRadius = 12.0f; // 12 unit flash radius

    // Disorient enemies in the blast radius (a real stun timer, not only log).
    for (int j = 0; j < MAX_ENEMIES; j++) {
        if (!enemies[j].active || !enemies[j].alive) continue;
        const glm::vec3 enemyPos(enemies[j].x, enemies[j].y, enemies[j].z);
        const float enemyDistance = glm::length(position - enemyPos);
        if (enemyDistance < flashRadius) {
            const float strength = 1.0f - enemyDistance / flashRadius;
            enemies[j].flashTimer = std::max(
                enemies[j].flashTimer, 1.5f + 2.5f * std::max(0.0f, strength));
            std::cout << "Enemy disoriented by flashbang!" << std::endl;
        }
    }

    if (!blindLocal) {
        // A shield flash never blinds the user.
        return;
    }

    // The flash is seen from the eyes, not the feet. Using the feet as the ray
    // origin made a flashbang on lower ground (or on the floor below a ledge)
    // look "blocked" even when the camera could see it directly.
    const glm::vec3 eye = camera.Position;
    float playerDistance = glm::length(position - eye);

    // Check if there's a wall between the eyes and the flashbang (but ignore
    // walls very close to the flashbang itself).
    bool hasLineOfSight = true;
    if (currentMap) {
        glm::vec3 toFlash = position - eye;
        const float rayLength = glm::length(toFlash);
        glm::vec3 rayDir = rayLength > 0.001f ? toFlash / rayLength : glm::vec3(0.0f);
        const std::vector<MapBlock>& blocks = currentMap->getCollisionBlocks();

        for (const MapBlock& block : blocks) {
            if (!block.solid) continue;

            // Oriented block ray cast: a rotated wall blocks the flash where it
            // is drawn, not over the larger axis-aligned box around it.
            const MapBlockRayHit hit =
                intersectMapBlockRay(block, eye, rayDir, rayLength);

            // Only block if the wall is NOT very close to the flashbang
            // (the flashbang may be touching the wall it explodes against).
            if (hit.hit) {
                const float distanceFromFlashbang = rayLength - hit.distance;
                if (distanceFromFlashbang > 0.5f) {
                    hasLineOfSight = false;
                    break;
                }
            }
        }
    }

    if (!hasLineOfSight) {
        std::cout << "Flashbang blocked by wall - no effect" << std::endl;
        return;
    }

    // Calculate facing direction
    glm::vec3 toFlash = position - eye;
    float toLen = glm::length(toFlash);
    if (toLen < 0.001f) toLen = 0.001f;
    toFlash /= toLen;
    float facing = glm::dot(glm::normalize(camera.Front), toFlash); // 1=looking at it, 0=90deg, -1=behind

    // Scale strength by distance
    float flashIntensity = 1.0f - (playerDistance / flashRadius);
    if (flashIntensity < 0.0f) flashIntensity = 0.0f;
    if (flashIntensity > 1.0f) flashIntensity = 1.0f;

    // Calculate duration based on facing and distance
    float duration;
    if (facing > 0.3f) {
        // Looking at flashbang: very aggressive duration
        // Close range: up to 5 seconds, distant: up to 3 seconds
        duration = (5.0f * flashIntensity) + (3.0f * (1.0f - flashIntensity));
        // Add facing bonus
        duration *= (0.5f + facing * 0.5f);
    } else if (facing > 0.0f) {
        // Partially looking: moderate duration
        duration = (3.0f * flashIntensity) + (1.5f * (1.0f - flashIntensity));
    } else {
        // Not looking at it: very short duration but still effective
        duration = 0.5f * flashIntensity;
    }

    // Minimum duration for any flash
    if (duration < 0.2f) duration = 0.2f;

    flashEffectTime = duration;
    isFlashed = true;
    std::cout << "Player flashed! Duration: " << flashEffectTime << " seconds (facing: " << facing << ", distance: " << playerDistance << ")" << std::endl;
}

void Game::updateFlashbangEffect(float deltaTime) {
    if (flashEffectTime > 0.0f) {
        flashEffectTime -= deltaTime;
        if (flashEffectTime <= 0.0f) {
            isFlashed = false;
            std::cout << "Flash effect worn off" << std::endl;
        }
    }
}

void Game::updateExplosions(float deltaTime) {
    // Update all active explosions
    for (int i = 0; i < MAX_EXPLOSIONS; i++) {
        if (!explosions[i].active) continue;
        if (explosions[i].duration <= 0.0f) {
            explosions[i].duration = std::max(0.05f,
                                              explosions[i].lifetime);
            explosions[i].age = 0.0f;
            explosions[i].seed = static_cast<float>((i + 1) * 37) / 97.0f +
                std::sin(explosions[i].position.x * 3.1f +
                         explosions[i].position.z * 2.7f) * 0.5f;
        }
        explosions[i].lifetime -= deltaTime;
        explosions[i].age += deltaTime;
        const float growthRate = explosions[i].maxScale / 0.5f;
        explosions[i].scale += growthRate * deltaTime;
        if (explosions[i].scale > explosions[i].maxScale)
            explosions[i].scale = explosions[i].maxScale;
        if (explosions[i].lifetime <= 0.0f) {
            explosions[i].active = false;
            explosions[i].duration = -1.0f;
        }
    }
}

void Game::renderExplosions() {
    // Realistic-looking particle explosion: expanding fireball puffs, a hot
    // core flash, expanding shockwave haze and lingering smoke/sparks. Every
    // puff is an oriented alpha-blended box, built deterministically from the
    // explosion seed so frames animate smoothly.
    auto rnd = [](uint32_t& state) {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) * (1.0f / 16777216.0f);
    };

    for (int i = 0; i < MAX_EXPLOSIONS; ++i) {
        const Explosion& e = explosions[i];
        if (!e.active) continue;
        const bool fresh = e.duration <= 0.0f;
        const float duration = fresh ? std::max(0.05f, e.lifetime)
                                     : e.duration;
        const float age = fresh ? 0.0f : e.age;
        const float t = glm::clamp(age / duration, 0.0f, 1.0f);
        const float fade = std::pow(1.0f - t, 1.35f);
        if (fade <= 0.002f) continue;

        const bool emp = e.color.b > e.color.r * 1.25f;
        const float radius = std::max(0.5f, e.maxScale * 0.52f);
        // Fast initial expansion, slowing as it ages.
        const float expand = 1.0f - std::pow(1.0f - t, 2.6f);
        const glm::vec3 center = e.position + glm::vec3(0.0f, radius * 0.18f, 0.0f);
        const float seed = fresh
            ? static_cast<float>(i + 1) * 0.371f
            : e.seed;
        uint32_t state = static_cast<uint32_t>(std::abs(seed) * 100000.0f) +
                         7919u * static_cast<uint32_t>(i + 1);

        auto submitPuff = [&](const glm::vec3& at, float size,
                              const glm::vec3& color, float alpha) {
            if (alpha <= 0.002f) return;
            const float a = rnd(state) * 6.2831853f;
            const float tilt = rnd(state) * 3.1415926f;
            const float roll = rnd(state) * 6.2831853f;
            glm::mat4 rot(1.0f);
            rot = glm::rotate(rot, a, glm::vec3(0.0f, 1.0f, 0.0f));
            rot = glm::rotate(rot, tilt, glm::vec3(1.0f, 0.0f, 0.0f));
            rot = glm::rotate(rot, roll, glm::vec3(0.0f, 0.0f, 1.0f));
            const glm::vec3 ax = glm::vec3(rot[0]) * size;
            const glm::vec3 ay = glm::vec3(rot[1]) * size * 0.92f;
            const glm::vec3 az = glm::vec3(rot[2]) * size;
            renderer.submitOrientedBox(at, ax, ay, az, color,
                                       BlendMode::Alpha, alpha);
        };

        const glm::vec3 hot(1.0f, 0.96f, 0.78f);
        const glm::vec3 yellow(1.0f, 0.78f, 0.24f);
        const glm::vec3 orange(1.0f, 0.34f, 0.06f);
        const glm::vec3 deep(0.38f, 0.06f, 0.03f);
        const glm::vec3 smokeDark(0.13f, 0.13f, 0.14f);
        const glm::vec3 empHot(0.86f, 0.95f, 1.0f);
        const glm::vec3 empBlue(0.18f, 0.45f, 1.0f);

        // Hot core flash for the first instants.
        if (t < 0.28f) {
            const float coreFade = (1.0f - t / 0.28f);
            const float coreSize = radius * (0.75f + 1.4f * t);
            const glm::vec3 coreColor = emp ? empHot : hot;
            submitPuff(center, coreSize, coreColor, 0.55f * coreFade);
            submitPuff(center + glm::vec3(0.0f, 0.1f, 0.0f),
                       coreSize * 0.72f, coreColor, 0.50f * coreFade);
        }

        // Main fireball: 34 puffs spread through the blast volume. The outer
        // shell turns orange/red then cools to dark smoke as t advances.
        for (int p = 0; p < 34; ++p) {
            const float z = 2.0f * rnd(state) - 1.0f;
            const float ring = std::sqrt(std::max(0.0f, 1.0f - z * z));
            const float theta = 6.2831853f * rnd(state);
            const float radial = 0.16f + 0.84f * std::cbrt(rnd(state));
            const float phase = rnd(state);
            const float puffRadius = radius * expand * radial;
            const glm::vec3 dir(std::cos(theta) * ring, z,
                                std::sin(theta) * ring);
            glm::vec3 at = center + dir * puffRadius;
            // Slight buoyant rise as the fireball cools.
            at.y += radius * 0.25f * t * t;
            const float heat = glm::clamp(1.0f - t * 1.55f - phase * 0.22f,
                                          0.0f, 1.0f);
            glm::vec3 color;
            if (emp) {
                color = glm::mix(empBlue, empHot, heat);
            } else if (heat > 0.72f) {
                color = glm::mix(yellow, hot, (heat - 0.72f) / 0.28f);
            } else if (heat > 0.35f) {
                color = glm::mix(orange, yellow, (heat - 0.35f) / 0.37f);
            } else {
                color = glm::mix(deep, orange, heat / 0.35f);
            }
            const float size = radius * (0.26f + 0.20f * rnd(state)) *
                               (0.55f + 0.85f * expand);
            const float alpha = (0.20f + 0.35f * heat) * fade *
                                (emp ? 0.9f : 1.0f);
            submitPuff(at, size, color, alpha);

            // Outer smoke/dark shell once the fireball starts cooling.
            if (!emp && t > 0.18f && phase > 0.34f) {
                const float smokeT = glm::clamp((t - 0.18f) / 0.82f,
                                                0.0f, 1.0f);
                glm::vec3 smokeAt = center + dir * (radius * 0.85f *
                    (0.55f + 0.55f * expand)) +
                    glm::vec3(0.0f, radius * 0.45f * smokeT, 0.0f);
                const glm::vec3 smokeColor = glm::mix(deep * 0.7f, smokeDark,
                                                      smokeT);
                submitPuff(smokeAt, radius * (0.34f + 0.22f * rnd(state)) *
                           (0.7f + 0.6f * smokeT), smokeColor,
                           0.26f * smokeT * (1.0f - 0.55f * t) *
                               std::min(1.0f, fade + 0.15f));
            }
        }

        // Expanding shockwave haze: a flat ring of faint puffs near the base.
        if (t < 0.48f) {
            const float shockT = t / 0.48f;
            const float shockR = radius * (0.35f + 1.15f * shockT);
            const float shockFade = (1.0f - shockT);
            for (int k = 0; k < 12; ++k) {
                const float a = 6.2831853f * static_cast<float>(k) / 12.0f +
                                e.seed * 6.0f;
                const glm::vec3 at = center +
                    glm::vec3(std::cos(a) * shockR, radius * 0.06f,
                              std::sin(a) * shockR);
                const glm::vec3 shockColor = emp
                    ? glm::mix(empBlue, empHot, 0.45f)
                    : glm::mix(orange, smokeDark, 0.55f);
                submitPuff(at, radius * (0.22f + 0.10f * shockT),
                           shockColor, 0.12f * shockFade);
            }
        }

        // Fast bright sparks / embers shooting outward.
        if (t < 0.62f) {
            const int sparks = emp ? 14 : 24;
            for (int s = 0; s < sparks; ++s) {
                const float z = 2.0f * rnd(state) - 1.0f;
                const float ring = std::sqrt(std::max(0.0f, 1.0f - z * z));
                const float a = 6.2831853f * rnd(state);
                const glm::vec3 dir(std::cos(a) * ring, z,
                                    std::sin(a) * ring);
                const float dist = radius * (0.25f + 1.55f * t) *
                                   (0.65f + 0.7f * rnd(state));
                const float fadeSpark = (1.0f - t / 0.62f);
                const glm::vec3 sparkColor = emp
                    ? glm::mix(empBlue, empHot, rnd(state))
                    : glm::mix(hot, orange, rnd(state));
                submitPuff(center + dir * dist,
                           radius * (0.025f + 0.045f * rnd(state)),
                           sparkColor, 0.75f * fadeSpark);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Smoke screens
// ---------------------------------------------------------------------------
namespace {

/// Small, deterministic PRNG so every client builds the same puff layout from
/// a cloud seed (and the layout stays stable while the cloud animates).
float smokeRand(uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>(state >> 8) * (1.0f / 16777216.0f);
}

/// Squared distance from a point to a line segment.
float segmentDistanceSq(const glm::vec3& point, const glm::vec3& a,
                        const glm::vec3& b) {
    const glm::vec3 ab = b - a;
    const float lengthSq = glm::dot(ab, ab);
    const float t = lengthSq > 1.0e-8f
                        ? glm::clamp(glm::dot(point - a, ab) / lengthSq, 0.0f, 1.0f)
                        : 0.0f;
    const glm::vec3 delta = point - (a + ab * t);
    return glm::dot(delta, delta);
}

} // namespace

void Game::spawnGasCloud(const glm::vec3& position) {
    int slot = -1;
    for (int i = 0; i < MAX_GAS_CLOUDS; ++i) {
        if (!gasClouds_[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        float oldest = -1.0f;
        for (int i = 0; i < MAX_GAS_CLOUDS; ++i) {
            if (gasClouds_[i].age > oldest) {
                oldest = gasClouds_[i].age;
                slot = i;
            }
        }
    }
    if (slot < 0) return;
    GasCloud& cloud = gasClouds_[slot];
    cloud = GasCloud{};
    cloud.active = true;
    cloud.position = position;
    cloud.velocity = glm::vec3(0.0f);
    cloud.age = 0.0f;
    cloud.lifetime = 9.0f;
    cloud.tickTimer = 0.0f;
    cloud.radius = 4.2f;
    cloud.height = 3.4f;
    cloud.dps = 14.0f;
    cloud.seed = static_cast<float>((slot + 1) * 131) +
                 position.x * 17.0f + position.z * 11.0f;
    playSoundEffect("flashbang_explode", position, 0.55f, 0.72f);
    std::cout << "Gas cloud released at (" << position.x << ", "
              << position.y << ", " << position.z << ")" << std::endl;
}

void Game::updateGasClouds(float deltaTime) {
    for (GasCloud& cloud : gasClouds_) {
        if (!cloud.active) continue;
        cloud.age += deltaTime;
        // Slow buoyant drift, damped so the cloud stays around the fight.
        cloud.position.y += 0.05f * deltaTime;
        if (glm::dot(cloud.velocity, cloud.velocity) > 1.0e-4f) {
            cloud.position += cloud.velocity * deltaTime;
            cloud.velocity *= std::exp(-2.0f * deltaTime);
        }
        if (cloud.age >= cloud.lifetime) {
            cloud.active = false;
            continue;
        }
        cloud.tickTimer -= deltaTime;
        if (cloud.tickTimer > 0.0f) continue;
        cloud.tickTimer += 0.5f;
        const float tickDamage = cloud.dps * 0.5f;
        for (int j = 0; j < MAX_ENEMIES; ++j) {
            Enemy& enemy = enemies[j];
            if (!enemy.active || !enemy.alive) continue;
            const glm::vec3 enemyFeet(enemy.x, enemy.y, enemy.z);
            const float enemyHeight =
                bodyHeight *
                (isUndeadMode() ? undead::def(enemy.undeadKind).scale : 1.0f) *
                std::max(0.25f, enemy.sizeScale);
            if (distanceToBody(cloud.position, enemyFeet, enemyHeight) < cloud.radius) {
                applyEnemyDamage(enemy, tickDamage);
            }
        }
        if (!isDead && !spectatorMode) {
            const float d = distanceToStanceBody(
                cloud.position, playerPos, camera.Yaw,
                static_cast<uint8_t>(stance_));
            if (d < cloud.radius) {
                damagePlayer(tickDamage, ammo::FMJ, &cloud.position, nullptr,
                             false, false);
            }
        }
        if (localBots_) {
            const auto views = localBots_->views();
            for (const auto& v : views) {
                if (v.isDead) continue;
                const float dist = distanceToStanceBody(
                    cloud.position, v.position, v.yaw, 0);
                if (dist < cloud.radius) damageLocalBot(v.id, tickDamage);
            }
        }
    }
}

void Game::renderGasClouds() {
    // Gas uses the same soft volumetric puff construction as smoke, but with
    // noticeably bigger particles and a sickly green haze.
    constexpr int kPuffs = 220;
    for (const GasCloud& cloud : gasClouds_) {
        if (!cloud.active) continue;
        const float fadeIn = glm::clamp(cloud.age / 0.55f, 0.0f, 1.0f);
        const float fadeOut = glm::clamp((cloud.lifetime - cloud.age) / 2.2f,
                                         0.0f, 1.0f);
        const float fade = std::min(fadeIn, fadeOut);
        if (fade <= 0.002f) continue;
        const float grow = 0.78f + 0.22f * fadeIn;
        const float pulse = 0.90f + 0.10f * std::sin(cloud.age * 3.2f);

        for (int i = 0; i < kPuffs; ++i) {
            uint32_t rng = static_cast<uint32_t>(
                static_cast<int>(cloud.seed * 97.0f) + i * 7919);
            const float r0 = smokeRand(rng);
            const float r1 = smokeRand(rng);
            const float r2 = smokeRand(rng);
            const float r3 = smokeRand(rng);
            const float r4 = smokeRand(rng);

            const float z = 2.0f * r0 - 1.0f;
            const float ring = std::sqrt(std::max(0.0f, 1.0f - z * z));
            const float theta = 6.2831853f * r1;
            // Gas fills a larger, billowing volume with bigger particles.
            const float radial = 0.16f + 0.92f * std::cbrt(r2);
            const glm::vec3 offset(
                std::cos(theta) * ring * cloud.radius * radial,
                z * cloud.height * 0.52f * radial +
                    cloud.height * 0.18f,
                std::sin(theta) * ring * cloud.radius * radial);
            const glm::vec3 center = cloud.position + offset;

            const float rim = glm::clamp((radial - 0.72f) / 0.28f, 0.0f, 1.0f);
            const float edge = 1.0f - rim * rim * (3.0f - 2.0f * rim);
            // Much larger particles than smoke: 1.5..2.4 world units per puff.
            const float puffSize = (1.35f + 0.75f * r3) * grow *
                                   (0.80f + 0.25f * edge);
            const float baseAlpha = fade * (0.30f + 0.16f * edge) * pulse;
            const float heightMix = glm::clamp(z * 0.5f + 0.5f, 0.0f, 1.0f);
            const glm::vec3 shade = glm::mix(
                glm::vec3(0.10f, 0.30f, 0.08f),
                glm::vec3(0.30f, 0.64f, 0.16f),
                heightMix) * (0.72f + 0.25f * r4);

            auto submitPuff = [&](float scale, float alpha, float yaw,
                                  float tilt, float roll) {
                if (alpha <= 0.001f) return;
                glm::mat4 rot(1.0f);
                rot = glm::rotate(rot, glm::radians(yaw), glm::vec3(0.0f, 1.0f, 0.0f));
                rot = glm::rotate(rot, glm::radians(tilt), glm::vec3(1.0f, 0.0f, 0.0f));
                rot = glm::rotate(rot, glm::radians(roll), glm::vec3(0.0f, 0.0f, 1.0f));
                const glm::vec3 ax = glm::vec3(rot[0]) * (puffSize * scale);
                const glm::vec3 ay = glm::vec3(rot[1]) * (puffSize * scale * 0.90f);
                const glm::vec3 az = glm::vec3(rot[2]) * (puffSize * scale);
                renderer.submitOrientedBox(center, ax, ay, az, shade,
                                           BlendMode::Alpha, alpha);
            };
            submitPuff(1.0f, baseAlpha * 0.55f, r1 * 360.0f, r2 * 180.0f,
                       r3 * 360.0f);
            submitPuff(0.76f, baseAlpha * 0.42f, r2 * 360.0f, r3 * 180.0f,
                       r0 * 360.0f);
        }
    }
}

void Game::detonateEmpGrenade(const glm::vec3& position) {
    const float radius = std::max(5.0f, explosionRadius_ * 1.35f);
    const float stunSeconds = 4.0f;
    spawnDroneBangFx(position, AbilityGadget::EMP_DRONE, true);
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy& enemy = enemies[i];
        if (!enemy.active || !enemy.alive) continue;
        if (glm::length(glm::vec3(enemy.x, enemy.y, enemy.z) - position) >
            radius + 0.5f) continue;
        enemy.flashTimer = std::max(enemy.flashTimer, stunSeconds);
    }
    if (localBots_) {
        localBots_->applyEmpInRadius(position, radius, stunSeconds,
                                     playerTeam & 1);
    }
    for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
        RemotePlayer& remote = remotePlayers[i];
        if (!remote.active || remote.isDead) continue;
        if (glm::length(remote.position - position) > radius) continue;
        remote.anim.damage = std::max(remote.anim.damage, 0.6f);
        addTracerReveal(remote.position, remote.id, remote.team, 2.0f);
    }
    // EMP also scrambles nearby vehicles' electronics.
    for (int i = 0; i < vehicleCount_; ++i) {
        vehicles::Vehicle& v = vehicleList_[i];
        if (!v.active || v.destroyed) continue;
        if (glm::length(v.position - position) > radius) continue;
        applyVehicleDamage(i, 18.0f, ammo::FMJ, position,
                           v.position + glm::vec3(0.0f, 0.6f, 0.0f),
                           v.position - position, false, 1);
    }
    std::cout << "EMP grenade detonated at (" << position.x << ", "
              << position.y << ", " << position.z << ")" << std::endl;
}

void Game::spawnSmokeCloud(const glm::vec3& position) {
    // Prefer an unused slot; when all are busy, recycle the oldest cloud so a
    // long round cannot exhaust the pool.
    int slot = -1;
    for (int i = 0; i < MAX_SMOKE_CLOUDS; ++i) {
        if (!smokeClouds[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        float oldest = -1.0f;
        for (int i = 0; i < MAX_SMOKE_CLOUDS; ++i) {
            if (smokeClouds[i].age > oldest) {
                oldest = smokeClouds[i].age;
                slot = i;
            }
        }
    }
    if (slot < 0) return;

    SmokeCloud& cloud = smokeClouds[slot];
    cloud.position = position + glm::vec3(0.0f, kSmokeCloudHeight * 0.28f, 0.0f);
    cloud.velocity = glm::vec3(0.0f);
    cloud.radius = kSmokeCloudRadius;
    cloud.height = kSmokeCloudHeight;
    cloud.age = 0.0f;
    cloud.lifetime = kSmokeCloudLifetime;
    cloud.seed = static_cast<float>((slot + 1) * 97) +
                 position.x * 13.0f + position.z * 7.0f;
    cloud.active = true;
    for (SmokeHole& hole : cloud.holes) hole.life = 0.0f;
    cloud.nextHole = 0;

    std::cout << "Smoke cloud started at (" << cloud.position.x << ", "
              << cloud.position.y << ", " << cloud.position.z << ")" << std::endl;
}

void Game::updateSmokeClouds(float deltaTime) {
    for (SmokeCloud& cloud : smokeClouds) {
        if (!cloud.active) continue;

        cloud.age += deltaTime;

        // Blast push: drift away, then settle. Damping is exponential so the
        // cloud keeps moving for a moment instead of snapping back.
        if (glm::dot(cloud.velocity, cloud.velocity) > 1.0e-4f) {
            cloud.position += cloud.velocity * deltaTime;
            cloud.velocity *= std::exp(-2.2f * deltaTime);
        } else {
            cloud.velocity = glm::vec3(0.0f);
        }

        for (SmokeHole& hole : cloud.holes) {
            if (hole.life > 0.0f) hole.life -= deltaTime;
        }

        if (cloud.age >= cloud.lifetime) {
            cloud.active = false;
        }
    }
}

void Game::carveSmokeHoles(const glm::vec3& from, const glm::vec3& to,
                           float holeRadius) {
    for (SmokeCloud& cloud : smokeClouds) {
        if (!cloud.active) continue;

        // Only carve when the bullet segment actually enters the cloud volume.
        // Compare in an ellipsoid-normalised space so the vertical extent is
        // respected (a shot over the top leaves no hole).
        const float invRadius = 1.0f / std::max(0.1f, cloud.radius);
        const float invHeight = 1.0f / std::max(0.1f, cloud.height);
        const glm::vec3 a((from.x - cloud.position.x) * invRadius,
                          (from.y - cloud.position.y) * invHeight,
                          (from.z - cloud.position.z) * invRadius);
        const glm::vec3 b((to.x - cloud.position.x) * invRadius,
                          (to.y - cloud.position.y) * invHeight,
                          (to.z - cloud.position.z) * invRadius);
        const float distanceSq = segmentDistanceSq(glm::vec3(0.0f), a, b);
        if (distanceSq > 1.0f) continue;

        SmokeHole& hole = cloud.holes[cloud.nextHole];
        cloud.nextHole = (cloud.nextHole + 1) % SmokeCloud::kMaxHoles;
        hole.start = from;
        hole.end = to;
        hole.maxLife = 1.6f;
        hole.life = hole.maxLife;
        (void)holeRadius;
    }
}

void Game::pushSmokeFromBlast(const glm::vec3& position, float radius,
                              float strength) {
    if (radius <= 0.0f) return;
    for (SmokeCloud& cloud : smokeClouds) {
        if (!cloud.active) continue;
        const glm::vec3 delta = cloud.position - position;
        const float distance = glm::length(delta);
        if (distance > radius + cloud.radius) continue;

        // Closer blasts push harder. Directly centred blasts shove the cloud
        // upward/sideways so it does not divide by zero.
        float falloff = 1.0f - glm::clamp(distance / radius, 0.0f, 1.0f);
        glm::vec3 direction = distance > 0.05f
                                  ? delta / distance
                                  : glm::vec3(0.0f, 1.0f, 0.0f);
        direction.y = std::max(direction.y, 0.18f);
        direction = glm::normalize(direction);

        cloud.velocity += direction * (strength * falloff);
        cloud.position += direction * (strength * falloff * 0.05f);
    }
}

void Game::renderSmokeClouds() {
    // The cloud is a cluster of soft translucent puffs rather than one cube.
    //
    // A textured billboard would be the usual way to draw smoke, but the
    // renderer only has flat-shaded geometry. So the volume is faked with a
    // large number of small, low-alpha boxes scattered evenly through an
    // ellipsoid: the many overlapping faces read as a soft grey mass, and the
    // silhouette stays round because each box is much smaller than the cloud.
    // Every puff is drawn twice at different angles to break up its outline.
    constexpr int kPuffs = 480;
    for (const SmokeCloud& cloud : smokeClouds) {
        if (!cloud.active) continue;

        const float fadeIn = glm::clamp(cloud.age / 0.9f, 0.0f, 1.0f);
        const float fadeOut = glm::clamp((cloud.lifetime - cloud.age) / 3.0f,
                                         0.0f, 1.0f);
        const float fade = std::min(fadeIn, fadeOut);
        if (fade <= 0.001f) continue;
        // The cloud swells a little as it forms.
        const float grow = 0.82f + 0.18f * fadeIn;

        for (int i = 0; i < kPuffs; ++i) {
            uint32_t rng = static_cast<uint32_t>(
                static_cast<int>(cloud.seed * 101.0f) + i * 7919);
            const float r0 = smokeRand(rng);
            const float r1 = smokeRand(rng);
            const float r2 = smokeRand(rng);
            const float r3 = smokeRand(rng);
            const float r4 = smokeRand(rng);

            // Uniform point in a unit ball: z uniform, radius cbrt-uniform,
            // azimuth uniform. Filling the ellipsoid evenly keeps the puffs
            // from clumping on a shell (which read as grey shards).
            const float z = 2.0f * r0 - 1.0f;
            const float ring = std::sqrt(std::max(0.0f, 1.0f - z * z));
            const float theta = 6.2831853f * r1;
            const float radial = 0.20f + 0.80f * std::cbrt(r2);
            const glm::vec3 offset(
                std::cos(theta) * ring * cloud.radius * radial,
                z * cloud.height * 0.46f * radial,
                std::sin(theta) * ring * cloud.radius * radial);
            const glm::vec3 center = cloud.position + offset;

            // Bullet tunnels fade the puffs whose centres lie on the path.
            float holeOcclusion = 0.0f;
            for (const SmokeHole& hole : cloud.holes) {
                if (hole.life <= 0.0f) continue;
                const float distanceSq =
                    segmentDistanceSq(center, hole.start, hole.end);
                const float holeR = 0.95f;
                if (distanceSq >= holeR * holeR) continue;
                const float proximity = 1.0f - std::sqrt(distanceSq) / holeR;
                const float strength = hole.life / std::max(0.01f, hole.maxLife);
                holeOcclusion = std::max(holeOcclusion,
                                         glm::clamp(proximity * strength * 2.2f,
                                                    0.0f, 1.0f));
            }
            if (holeOcclusion >= 0.995f) continue;

            // Smaller, fainter puffs near the rim keep the silhouette soft.
            const float rim = glm::clamp((radial - 0.72f) / 0.28f, 0.0f, 1.0f);
            const float edge = 1.0f - rim * rim * (3.0f - 2.0f * rim);
            const float puffSize = (0.58f + 0.42f * r3) * grow *
                                   (0.78f + 0.22f * edge);
            // 5x base alpha for a very dense, vision-blocking cloud.
            const float baseAlpha = fade * (1.0f - holeOcclusion) *
                                    (0.90f + 0.10f * edge);
            // Much darker shade so the cloud is nearly opaque.
            const float heightMix = glm::clamp(z * 0.5f + 0.5f, 0.0f, 1.0f);
            const glm::vec3 shade =
                glm::mix(glm::vec3(0.12f, 0.13f, 0.15f),
                         glm::vec3(0.22f, 0.24f, 0.26f),
                         heightMix) * (0.75f + 0.20f * r4);

            auto submitPuff = [&](float scale, float alpha, float yaw, float tilt,
                                  float roll) {
                if (alpha <= 0.001f) return;
                glm::mat4 rot(1.0f);
                rot = glm::rotate(rot, glm::radians(yaw), glm::vec3(0.0f, 1.0f, 0.0f));
                rot = glm::rotate(rot, glm::radians(tilt), glm::vec3(1.0f, 0.0f, 0.0f));
                rot = glm::rotate(rot, glm::radians(roll), glm::vec3(0.0f, 0.0f, 1.0f));
                const glm::vec3 ax = glm::vec3(rot[0]) * (puffSize * scale);
                const glm::vec3 ay = glm::vec3(rot[1]) * (puffSize * scale * 0.92f);
                const glm::vec3 az = glm::vec3(rot[2]) * (puffSize * scale);
                renderer.submitOrientedBox(center, ax, ay, az, shade,
                                           BlendMode::Alpha, alpha);
            };

            // Outer haze plus a denser, smaller core at another angle.
            // Half the alpha (2x more transparent), but 5x more particles.
            submitPuff(1.0f, baseAlpha * 0.25f, r1 * 360.0f, r2 * 180.0f,
                       r3 * 360.0f);
            submitPuff(0.70f, baseAlpha * 0.35f, r2 * 360.0f, r3 * 180.0f,
                       r0 * 360.0f);
        }
    }
}

void Game::renderFlameProjectiles() {
    for (const Projectile& p : projectiles) {
        if (!p.active || p.type != 9) continue;
        const float life = std::max(0.01f, p.flameLife);
        const float t = glm::clamp(p.age / life, 0.0f, 1.0f);
        const float ignite = glm::clamp(p.age / (flamethrower::kIgnitionDelay + 0.03f),
                                       0.0f, 1.0f);
        const float fade = ignite * std::pow(glm::clamp(1.0f - t, 0.0f, 1.0f), 0.75f);
        if (fade <= 0.002f) continue;

        const float radius = p.radius > 0.001f
                                 ? p.radius
                                 : glm::mix(flamethrower::kStartRadius,
                                            flamethrower::kEndRadius, std::sqrt(t));
        const float yawDeg = p.seed * 360.0f + t * 65.0f;
        const float pitchDeg = std::sin(p.seed * 31.0f + p.age * 13.0f) * 28.0f;
        const float rollDeg = p.seed * 210.0f + p.age * 35.0f;
        glm::mat4 rot(1.0f);
        rot = glm::rotate(rot, glm::radians(yawDeg), glm::vec3(0.0f, 1.0f, 0.0f));
        rot = glm::rotate(rot, glm::radians(pitchDeg), glm::vec3(1.0f, 0.0f, 0.0f));
        rot = glm::rotate(rot, glm::radians(rollDeg), glm::vec3(0.0f, 0.0f, 1.0f));

        const glm::vec3 hot(1.00f, 0.95f, 0.66f);
        const glm::vec3 mid(1.00f, 0.43f, 0.06f);
        const glm::vec3 cool(0.30f, 0.045f, 0.015f);
        const glm::vec3 color = t < 0.22f
            ? glm::mix(hot, mid, t / 0.22f)
            : glm::mix(mid, cool, (t - 0.22f) / 0.78f);

        auto submit = [&](float scale, const glm::vec3& shade, float alpha) {
            const glm::vec3 ax = glm::vec3(rot[0]) * (radius * scale * 2.0f);
            const glm::vec3 ay = glm::vec3(rot[1]) * (radius * scale * 1.75f);
            const glm::vec3 az = glm::vec3(rot[2]) * (radius * scale * 2.0f);
            renderer.submitOrientedBox(p.position, ax, ay, az, shade,
                                       BlendMode::Alpha, glm::clamp(alpha, 0.0f, 1.0f));
        };
        // A darker, wider outer flame volume around a hot inner core.
        submit(1.35f, color * 0.60f, fade * 0.28f);
        submit(0.78f, color + (hot - color) * (1.0f - t) * 0.35f, fade * 0.62f);
    }
}

void Game::renderFirePatches() {
    auto fract = [](float v) { return v - std::floor(v); };
    for (const FirePatch& patch : firePatches) {
        if (!patch.active) continue;
        const float fadeIn = glm::clamp(patch.age / 0.12f, 0.0f, 1.0f);
        const float fadeOut = glm::clamp((patch.lifetime - patch.age) / 0.55f,
                                         0.0f, 1.0f);
        const float fade = std::min(fadeIn, fadeOut);
        if (fade <= 0.002f) continue;

        // Warm glow on the surface under the flames.
        const float glowR = patch.radius * (0.72f + 0.06f * std::sin(
            patch.age * 8.0f + patch.seed * 12.0f));
        renderer.submitOrientedBox(
            patch.position + glm::vec3(0.0f, 0.01f, 0.0f),
            glm::vec3(glowR * 2.0f, 0.0f, 0.0f),
            glm::vec3(0.0f, 0.025f, 0.0f),
            glm::vec3(0.0f, 0.0f, glowR * 2.0f),
            glm::vec3(0.55f, 0.12f, 0.02f), BlendMode::Alpha, fade * 0.30f);

        constexpr int kTongues = 8;
        for (int s = 0; s < kTongues; ++s) {
            const float r0 = fract(std::sin(patch.seed * 91.7f + s * 12.31f) * 43758.5f);
            const float r1 = fract(std::sin(patch.seed * 37.1f + s * 7.73f) * 17321.7f);
            const float r2 = fract(std::sin(patch.seed * 53.9f + s * 19.17f) * 29411.3f);
            const float r3 = fract(std::sin(patch.seed * 71.3f + s * 5.19f) * 11317.9f);
            const float angle = r0 * 6.2831853f;
            const float radial = std::sqrt(r1) * patch.radius * 0.78f;
            const float flicker = 0.70f + 0.30f * std::sin(
                patch.age * (13.0f + r2 * 7.0f) + patch.seed * 41.0f + s * 2.17f);
            const float height = (0.28f + 0.34f * r2) * fade * flicker;
            const float width = (0.13f + 0.10f * r3) * (0.65f + 0.35f * fade);
            const float yaw = angle + patch.seed * 90.0f;
            const glm::vec3 center(patch.position.x + std::cos(angle) * radial,
                                   patch.position.y + 0.06f + height * 0.45f,
                                   patch.position.z + std::sin(angle) * radial);
            const glm::vec3 xAxis(std::cos(yaw) * width * 2.0f, 0.0f,
                                  std::sin(yaw) * width * 2.0f);
            const glm::vec3 zAxis(-std::sin(yaw) * width * 2.0f, 0.0f,
                                  std::cos(yaw) * width * 2.0f);
            const glm::vec3 yAxis(0.0f, height, 0.0f);
            const glm::vec3 hot(1.0f, 0.78f, 0.20f);
            const glm::vec3 red(0.95f, 0.22f, 0.03f);
            const glm::vec3 flameColor = glm::mix(hot, red,
                                                  glm::clamp(1.0f - flicker, 0.0f, 1.0f));
            renderer.submitOrientedBox(center, xAxis, yAxis, zAxis, flameColor,
                                       BlendMode::Alpha,
                                       fade * (0.32f + 0.28f * r3) * flicker);
        }
    }
}

void Game::renderTracerReveals() {
    for (const TracerReveal& reveal : tracerReveals) {
        if (!reveal.active) continue;
        const float fade = reveal.maxLife > 0.0f
                               ? glm::clamp(reveal.life / reveal.maxLife, 0.0f, 1.0f)
                               : 1.0f;
        // A thin glowing column marks the shooter's muzzle. It fades out
        // over the marker's lifetime instead of popping off.
        glm::mat4 model = glm::translate(
            glm::mat4(1.0f), reveal.position + glm::vec3(0.0f, 0.65f, 0.0f));
        model = glm::scale(model, glm::vec3(0.07f, 1.3f * fade + 0.1f, 0.07f));
        renderer.drawCube(model, glm::vec3(1.0f, 0.55f + 0.35f * fade,
                                           0.10f + 0.10f * fade));
    }
}

float Game::wallThicknessBetween(const glm::vec3& from,
                                 const glm::vec3& to) const {
    if (!currentMap) return 0.0f;
    const glm::vec3 segment = to - from;
    const float length = glm::length(segment);
    if (length < 0.001f) return 0.0f;
    const glm::vec3 dir = segment / length;

    float total = 0.0f;
    for (const MapBlock& block : currentMap->getCollisionBlocks()) {
        if (!block.solid) continue;
        const MapBlockRayHit hit = intersectMapBlockRay(block, from, dir, length);
        if (!hit.hit || hit.distance < 0.05f) continue;
        total += std::max(0.0f, std::min(hit.exitDistance, length) - hit.distance);
    }
    return total;
}

bool Game::projectileWallBetween(Projectile& projectile, const glm::vec3& from,
                                 const glm::vec3& to) {
    if (!currentMap) return false;
    const glm::vec3 segment = to - from;
    const float length = glm::length(segment);
    if (length < 0.001f) return false;
    const glm::vec3 dir = segment / length;

    float totalCost = 0.0f;
    int walls = 0;
    for (const MapBlock& block : currentMap->getCollisionBlocks()) {
        if (!block.solid) continue;
        const MapBlockRayHit hit = intersectMapBlockRay(block, from, dir, length);
        if (!hit.hit || hit.distance < 0.05f) continue;
        const float exit = std::min(hit.exitDistance, length);
        const float thickness = std::max(0.01f, exit - hit.distance);
        const float cosAngle = std::abs(glm::dot(dir, hit.normal));
        float cost = weapon_defs::wallResistance(block.textureId) * thickness;
        if (cosAngle < 0.35f) cost *= 1.0f + (0.35f - cosAngle) * 1.5f;
        totalCost += cost;
        ++walls;
    }

    if (walls == 0) return false;
    if (projectile.wallPower >= totalCost) {
        projectile.wallPower -= totalCost;
        projectile.damageScale *= weapon_defs::wallDamageRetention(totalCost);
        projectile.wallsPenetrated += walls;
        std::cout << "Wall-bang hit through " << walls << " block(s), power left "
                  << projectile.wallPower << std::endl;
        return false;
    }
    return true;
}

bool Game::checkProjectileCollision(Projectile& projectile) {
    // Use the map's real extent (plus a small margin) instead of a fixed box;
    // on the larger maps a fixed boundary cut bullets short in open air.
    const glm::vec3 mapHalf = currentMap ? currentMap->getDimensions() * 0.5f
                                         : glm::vec3(50.0f);
    const float boundX = mapHalf.x + 2.0f;
    const float boundZ = mapHalf.z + 2.0f;
    const float maxY = std::max(20.0f, mapHalf.y * 2.0f + 5.0f);

    // A locally-fired projectile starts at the camera. Ignore geometry only
    // for that first step, so the gun cannot hit the wall the player is
    // standing next to. Bullets from other actors must always collide: using
    // the local camera distance for them let bot/remote rounds tunnel through
    // floors and the player and trail away into the air.
    const bool localShot = projectile.owner == 0;
    const float distanceFromPlayer = glm::length(projectile.position - camera.Position);
    if (!localShot || distanceFromPlayer > 1.0f) {
        if (std::abs(projectile.position.x) >= boundX ||
            std::abs(projectile.position.z) >= boundZ ||
            projectile.position.y <= -10.0f ||
            projectile.position.y >= maxY) {
            return true;
        }
    }

    // Check collision with map blocks if map is loaded
    if (currentMap && (!localShot || distanceFromPlayer > 0.5f)) {
        const std::vector<MapBlock>& blocks = currentMap->getCollisionBlocks();

        // Use class-member tracking instead of statics so slot-reuse doesn't
        // cause stale prev-positions from a previous projectile on this slot.
        int projIndex = -1;
        for (int i = 0; i < MAX_PROJECTILES; i++) {
            if (&projectiles[i] == &projectile) {
                projIndex = i;
                break;
            }
        }

        glm::vec3 prevPos;
        if (projIndex >= 0 && projectilePrevPosInitialized[projIndex]) {
            prevPos = projectilePrevPos[projIndex];
        } else {
            prevPos = projectile.position;
            if (projIndex >= 0) {
                projectilePrevPosInitialized[projIndex] = true;
            }
        }

        glm::vec3 currPos = projectile.position;
        const glm::vec3 segment = currPos - prevPos;
        const float rayLength = glm::length(segment);

        // Swept collision against the blocks' oriented boxes. Only blocks the
        // shot actually crosses are candidates; the nearest impact wins so the
        // bullet stops on the surface instead of at its end-of-frame position
        // (which can be inside or behind the wall). Rotated blocks are tested
        // on their real faces, not their larger axis-aligned bounds.
        if (rayLength > 0.1f) {
            const glm::vec3 rayDir = segment / rayLength;

            float nearestT = std::numeric_limits<float>::infinity();
            glm::vec3 impactPoint = currPos;
            MapBlockRayHit nearestHit;
            const MapBlock* hitBlock = nullptr;

            for (const MapBlock& block : blocks) {
                if (!block.solid) continue;

                const MapBlockRayHit hit =
                    intersectMapBlockRay(block, prevPos, rayDir, rayLength);
                if (hit.hit && hit.distance < nearestT) {
                    nearestT = hit.distance;
                    impactPoint = hit.point;
                    nearestHit = hit;
                    hitBlock = &block;
                }
            }

            if (nearestT <= rayLength && hitBlock) {
                // Wall-bang: bullets can punch through cover if their remaining
                // power covers the material, thickness and angle. The ray path
                // through the box already grows at oblique angles; a grazing
                // hit adds an extra penalty.
                const bool isBullet = projectile.type == 0 ||
                                      projectile.type == 3 ||
                                      projectile.type == 4 ||
                                      projectile.type == 6;
                const float thickness = std::max(
                    0.01f, nearestHit.exitDistance - nearestHit.distance);
                const float cosAngle = std::abs(glm::dot(rayDir, nearestHit.normal));
                float cost = weapon_defs::wallResistance(hitBlock->textureId) *
                             thickness;
                if (cosAngle < 0.35f) {
                    cost *= 1.0f + (0.35f - cosAngle) * 1.5f;
                }

                if (isBullet && cosAngle > 0.10f &&
                    projectile.wallPower >= cost) {
                    projectile.wallPower -= cost;
                    projectile.damageScale *= weapon_defs::wallDamageRetention(cost);
                    ++projectile.wallsPenetrated;
                    projectile.position = impactPoint + rayDir * (thickness + 0.02f);
                    createBulletHole(impactPoint, nearestHit.normal);
                    playSoundEffect("bullet_impact", impactPoint, 0.5f);
                    if (projIndex >= 0) {
                        projectilePrevPos[projIndex] = projectile.position;
                        projectilePrevPosInitialized[projIndex] = true;
                    }
                    std::cout << "Wall-bang through " << weapon_defs::wallMaterialName(hitBlock->textureId)
                              << " (cost " << cost << ", power left "
                              << projectile.wallPower << ")" << std::endl;
                    return false;   // keep the bullet flying
                }

                projectile.position = impactPoint;
                // Clamp the travelled distance to the surface impact so range
                // falloff does not count the unused part of the frame step.
                projectile.distanceTravelled = std::max(
                    0.0f, projectile.distanceTravelled -
                              glm::length(currPos - impactPoint));
                return true;
            }
        }

        // Store current position for next frame (only if no collision)
        if (projIndex >= 0) {
            projectilePrevPos[projIndex] = currPos;
        }
    }

    return false;
}

void Game::createBulletHole(const glm::vec3& position, const glm::vec3& normal) {
    // Find an inactive bullet hole slot or replace oldest
    int index = -1;
    
    // First, try to find an inactive slot
    for (int i = 0; i < MAX_BULLET_HOLES; i++) {
        if (bulletHoles[i].lifetime <= 0.0f) {
            index = i;
            break;
        }
    }
    
    // If no inactive slot, replace the oldest
    if (index == -1) {
        index = 0;
        for (int i = 0; i < MAX_BULLET_HOLES; i++) {
            if (bulletHoles[i].lifetime < bulletHoles[index].lifetime) {
                index = i;
            }
        }
    }
    
    // Update bullet hole count if we're using a new slot
    if (index >= bulletHoleCount && bulletHoleCount < MAX_BULLET_HOLES) {
        bulletHoleCount = index + 1;
    }
    
    // Create bullet hole
    bulletHoles[index].position = position;
    bulletHoles[index].normal = normal;
    bulletHoles[index].size = 0.2f;
    bulletHoles[index].lifetime = 30.0f; // 30 seconds lifetime
    
    std::cout << "Created bullet hole at: (" << position.x << ", " << position.y << ", " << position.z << ")" << std::endl;
}

void Game::renderBulletHoles() {
    for (int i = 0; i < bulletHoleCount; i++) {
        if (bulletHoles[i].lifetime > 0.0f) {
            // Create a small dark quad for the bullet hole
            glm::mat4 model = glm::mat4(1.0f);
            model = glm::translate(model, bulletHoles[i].position);
            model = glm::scale(model, glm::vec3(bulletHoles[i].size, bulletHoles[i].size, bulletHoles[i].size));
            
            // Dark color for bullet hole
            renderer.drawCube(model, glm::vec3(0.1f, 0.1f, 0.1f));
        }
    }
}

void Game::killEnemy(Enemy& enemy) {
    if (!enemy.alive) return;
    const bool undead = isUndeadMode() || enemy.undeadActor;
    // When the co-op host applies a peer's hit action, the peer gets credit
    // (and local drops); the host only runs the shared death consequences.
    const bool remoteCredit = undead && undeadApplyingRemoteDamage_;
    // The peer that landed the killing blow gets optimistic local feedback,
    // while the host owns the authoritative explosion / gas hazards.
    const bool peerClient = undead && networkClient && networkClient->isConnected() &&
                            !undeadIsHost();
    // Leave the slot active for a moment so the body can collapse visibly;
    // updateEnemies() retires it after deathTimer reaches zero.
    enemy.alive = false;
    enemy.anim.death = 0.0f;
    enemy.deathTimer = 2.8f;
    if (!remoteCredit) ++kills_;
    if (undead) {
        const undead::Kind kind = undead::validKind(static_cast<int>(enemy.undeadKind))
                                      ? enemy.undeadKind
                                      : undead::WALKER;
        const int reward = undead::def(kind).reward;
        if (isUndeadMode()) {
            if (!remoteCredit) {
                money_ = std::min(economy::kMaxMoney, money_ + reward);
                maybeDropUndeadAmmo(enemy);
            }
            ++undeadWaveKilled_;
        }
        const glm::vec3 deathPos(enemy.x, enemy.y + 1.0f, enemy.z);
        if (kind == undead::BOSS) {
            playSoundEffect("undead_boss_roar", deathPos, 0.95f);
        } else {
            playSoundEffect("undead_death", deathPos, 0.68f,
                            0.94f + static_cast<float>(std::rand() % 12) * 0.01f);
            // Layer the kind's own dying voice over the generic collapse.
            playSoundEffect(undeadVoiceSound(kind), deathPos, 0.80f, 0.74f);
        }
        if (!remoteCredit) {
            std::cout << "Undead " << undead::name(kind) << " defeated";
            if (isUndeadMode()) std::cout << " (+$" << reward << ")";
            std::cout << std::endl;
        }
        const undead::Def& def = undead::def(kind);
        const float abilityDamage =
            def.damage * undead::damageScale(undeadWave_);
        if (!peerClient && kind == undead::BLOATER) {
            playSoundEffect("undead_bloater_burst", deathPos, 0.95f);
            detonateUndeadBlast(enemy, 3.5f, abilityDamage, true);
        } else if (!peerClient && kind == undead::SCREAMER &&
                   enemy.fuseTimer > 0.0f) {
            detonateUndeadBlast(enemy, 3.0f, abilityDamage, true);
        } else if (!peerClient && kind == undead::GAS_GHOUL) {
            spawnUndeadGasCloud(glm::vec3(enemy.x, enemy.y, enemy.z),
                                2.4f, 5.0f, abilityDamage * 1.5f);
        }
    }
    if (!remoteCredit) playUiSound("kill_bling");
    std::cout << "Enemy defeated!" << std::endl;
}

void Game::spawnEnemy(const glm::vec3& position) {
    // Find an inactive enemy slot
    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!enemies[i].active) {
            // Spawn with the feet on a real surface: the body model and its
            // hit zones start at the feet, so a target buried in the floor
            // would be invisible and impossible to headshot.
            glm::vec3 feet = position;
            placeAtSafePosition(feet);

            enemies[i].x = feet.x;
            enemies[i].y = feet.y;
            enemies[i].z = feet.z;
            enemies[i].health = 50.0f;
            enemies[i].maxHealth = 50.0f;
            enemies[i].active = true;
            enemies[i].alive = true;
            enemies[i].yaw = 0.0f;
            enemies[i].pitch = 0.0f;
            enemies[i].weaponId = static_cast<uint8_t>(PISTOL);
            enemies[i].deathTimer = 0.0f;
            enemies[i].anim = humanoid::Anim{};
            enemies[i].burnTime = 0.0f;
            enemies[i].burnDps = 0.0f;
            enemies[i].undeadKind = undead::WALKER;
            enemies[i].undeadActor = false;
            enemies[i].attackCooldown = 0.0f;
            enemies[i].navPath.clear();
            enemies[i].navIndex = 0;
            enemies[i].verticalVelocity = 0.0f;
            enemies[i].stuckTimer = 0.0f;
            enemies[i].revealAnchor = feet;
            enemies[i].revealStationaryTime = 0.0f;
            enemies[i].revealBlinkTime = -1.0f;
            enemies[i].wanderTimer = 0.0f;
            enemies[i].wanderSide = 1.0f;
            enemies[i].specialTimer = 0.0f;
            enemies[i].fuseTimer = 0.0f;
            enemies[i].sprintTimer = 0.0f;
            enemies[i].forcedRevealTimer = 0.0f;
            enemies[i].exposedTimer = 0.0f;
            enemies[i].airborne = false;
            enemies[i].thrownAirborne = false;
            enemies[i].airHitUsed = false;
            enemies[i].airVelocity = glm::vec3(0.0f);
            enemies[i].airTime = 0.0f;
            lastSpawnedEnemy_ = i;
            activeEnemies++;

            std::cout << "Spawned enemy at: (" << enemies[i].x << ", " << enemies[i].y << ", " << enemies[i].z << ")" << std::endl;
            break;
        }
    }

    if (activeEnemies >= MAX_ENEMIES) {
        std::cout << "Max enemies reached!" << std::endl;
    }
}

float Game::ammoDamage(const Projectile& projectile, float zoneMultiplier) const {
    if (projectile.isShrapnel) {
        return projectile.shrapnelDamage * projectile.damageScale * zoneMultiplier;
    }
    const float range = ammo::rangeScale(projectile.ammoType,
                                         projectile.distanceTravelled);
    return humanoid::projectileBaseDamage(projectile.type) *
           ammo::spec(projectile.ammoType).unarmoredScale *
           projectile.damageScale * range * zoneMultiplier;
}

void Game::applyFragmentationCone(Projectile& projectile, const glm::vec3& impact,
                                  const glm::vec3& direction,
                                  int excludeEnemy, int excludeRemote) {
    const float frag = ammo::fragmentation(projectile.ammoType);
    if (frag <= 0.0f || projectile.isFragment) return;
    if (glm::length(direction) < 0.0001f) return;
    const glm::vec3 dir = glm::normalize(direction);
    constexpr float kRange = 3.5f;
    constexpr float kConeDot = 0.573576f; // cos(55 degrees)
    const float baseDamage = ammoDamage(projectile, 1.0f) * frag;

    auto inCone = [&](const glm::vec3& centre, float& factor) {
        const glm::vec3 to = centre - impact;
        const float distance = glm::length(to);
        if (distance < 0.01f || distance > kRange) return false;
        if (glm::dot(to / distance, dir) < kConeDot) return false;
        factor = 0.35f + 0.65f * (1.0f - distance / kRange);
        return true;
    };

    // Practice targets / undead.
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (i == excludeEnemy) continue;
        Enemy& enemy = enemies[i];
        if (!enemy.active || !enemy.alive) continue;
        const float scale =
            (isUndeadMode() ? undead::def(enemy.undeadKind).scale : 1.0f) *
            std::max(0.25f, enemy.sizeScale);
        float factor = 0.0f;
        if (!inCone(glm::vec3(enemy.x, enemy.y + 0.9f * scale, enemy.z), factor)) continue;
        applyEnemyDamage(enemy, baseDamage * factor);
    }

    // Remote bodies this client owns (networked teammates/enemies or bots).
    for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
        if (i == excludeRemote) continue;
        RemotePlayer& remote = remotePlayers[i];
        if (!remote.active || remote.isDead) continue;
        float factor = 0.0f;
        if (!inCone(remote.position + glm::vec3(0.0f, 0.9f, 0.0f), factor)) continue;
        const float damage = baseDamage * factor;
        if (damage <= 0.5f) continue;
        if (networkClient && networkClient->isConnected()) {
            networkClient->sendPlayerDamage(remote.id,
                                            static_cast<uint16_t>(damage),
                                            static_cast<uint8_t>(projectile.type),
                                            static_cast<uint8_t>(projectile.ammoType));
        } else {
            damageLocalBot(remote.id, damage);
        }
        remote.anim.damage = 1.0f;
    }

    // Visible fragment burst: small, short-lived shards flying out of the
    // impact. They are cosmetic (isFragment + no damage in the hit paths) so
    // one shrapnel round cannot cascade into more fragmentation.
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    glm::vec3 right = glm::cross(dir, up);
    if (glm::length(right) < 0.0001f) right = glm::vec3(1.0f, 0.0f, 0.0f);
    right = glm::normalize(right);
    const glm::vec3 up2 = glm::normalize(glm::cross(right, dir));
    const int shards = 5;
    for (int s = 0; s < shards; ++s) {
        const float a = static_cast<float>(std::rand()) / RAND_MAX;
        const float b = static_cast<float>(std::rand()) / RAND_MAX;
        const float spread = 0.55f;
        glm::vec3 shardDir = glm::normalize(dir +
            right * ((a * 2.0f - 1.0f) * spread) +
            up2 * ((b * 2.0f - 1.0f) * spread));
        const glm::vec3 velocity = shardDir * (14.0f + a * 10.0f);
        if (createProjectile(impact, velocity, 0.22f, 0u, 3, ammo::FMJ)) {
            const int slot = lastCreatedProjectile_;
            if (slot >= 0) {
                // Cosmetic shard: visible, but it cannot hurt or re-fragment.
                projectiles[slot].isFragment = true;
                projectiles[slot].damageScale = 0.0f;
            }
        }
    }
}

void Game::applyBurnToEnemy(Enemy& enemy, float dps, float duration) {
    enemy.burnTime = std::max(enemy.burnTime, duration);
    enemy.burnDps = std::max(enemy.burnDps, dps);
    // Fire/light briefly exposes bullet-resistant undead such as Wraiths.
    if (dps > 0.0f && duration > 0.0f)
        enemy.exposedTimer = std::max(enemy.exposedTimer, 4.0f);
}

void Game::applyBurnToPlayer(float dps, float duration) {
    if (isDead || spawnProtectionTimer_ > 0.0f) return;
    playerBurnTime_ = std::max(playerBurnTime_, duration);
    playerBurnDps_ = std::max(playerBurnDps_, dps);
}

void Game::updateBurns(float deltaTime) {
    // Practice targets.
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy& enemy = enemies[i];
        if (!enemy.active || !enemy.alive || enemy.burnTime <= 0.0f) continue;
        const float step = std::min(deltaTime, enemy.burnTime);
        applyEnemyDamage(enemy, enemy.burnDps * step);
        enemy.burnTime = std::max(0.0f, enemy.burnTime - deltaTime);
        if (enemy.burnTime <= 0.0f) enemy.burnDps = 0.0f;
    }

    // Remote bodies / offline bots owned by this client.
    for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
        RemoteBurn& burn = remoteBurns_[i];
        if (burn.time <= 0.0f) continue;
        RemotePlayer& remote = remotePlayers[i];
        if (!remote.active || remote.isDead) { burn = RemoteBurn{}; continue; }
        const float step = std::min(deltaTime, burn.time);
        burn.time = std::max(0.0f, burn.time - deltaTime);
        burn.tickAccum += step;
        // Apply in 0.2 s ticks so a long burn does not send a packet per frame.
        // Flush the final partial tick when the burn expires so its last
        // sliver of duration still deals damage.
        if (burn.tickAccum >= 0.2f || burn.time <= 0.0f) {
            const float damage = burn.dps * burn.tickAccum;
            burn.tickAccum = 0.0f;
            if (networkClient && networkClient->isConnected()) {
                // Server owns online health; the burn is client-visual only
                // there (a damage packet per tick would be mistaken for hits).
            } else {
                damageLocalBot(remote.id, damage);
            }
            remote.anim.damage = 1.0f;
        }
        if (burn.time <= 0.0f) burn = RemoteBurn{};
    }

    // Local player.
    if (playerBurnTime_ > 0.0f && !isDead) {
        const float step = std::min(deltaTime, playerBurnTime_);
        if (opInfiniteHealth_) {
            playerHealth = playerMaxHealth;
        } else {
            playerHealth -= playerBurnDps_ * step;
        }
        playerBurnTime_ = std::max(0.0f, playerBurnTime_ - deltaTime);
        if (playerBurnTime_ <= 0.0f) playerBurnDps_ = 0.0f;
        damageEffectTime = std::max(damageEffectTime, 0.25f);
        if (playerHealth <= 0.0f && !opInfiniteHealth_) {
            playerHealth = 0.0f;
            dieLocally();
        }
    }
}

void Game::addTracerReveal(const glm::vec3& origin, uint32_t owner, uint8_t team,
                           float lifetime) {
    TracerReveal* slot = nullptr;
    for (TracerReveal& reveal : tracerReveals) {
        if (!reveal.active) { slot = &reveal; break; }
    }
    if (!slot) {
        // Reuse the marker that is closest to expiring.
        slot = &tracerReveals[0];
        for (TracerReveal& reveal : tracerReveals) {
            if (reveal.life < slot->life) slot = &reveal;
        }
    }
    slot->position = origin;
    slot->life = lifetime;
    slot->maxLife = lifetime;
    slot->owner = owner;
    slot->team = team;
    slot->active = true;
}

void Game::updateTracerReveals(float deltaTime) {
    for (TracerReveal& reveal : tracerReveals) {
        if (!reveal.active) continue;
        reveal.life -= deltaTime;
        if (reveal.life <= 0.0f) reveal.active = false;
    }
}

bool Game::checkProjectileEnemyCollision(Projectile& projectile) {
    // Test the whole step (last checked position -> current position), not just
    // the end point. At high bullet speeds the end point can already be behind
    // the target, which is exactly how hits used to get lost.
    const glm::vec3 from = projectileSegmentStart(projectile);

    int bestIndex = -1;
    ProjectileSweepHit best;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!enemies[i].active || !enemies[i].alive) continue;

        // Enemies stand with their feet on their spawn position.
        const glm::vec3 enemyFeet(enemies[i].x, enemies[i].y, enemies[i].z);
        const float enemyHeight =
            bodyHeight *
            (isUndeadMode() ? undead::def(enemies[i].undeadKind).scale : 1.0f) *
            std::max(0.25f, enemies[i].sizeScale);
        const ProjectileSweepHit hit = sweepProjectileAgainstBody(
            from, projectile.position, enemyFeet, bodyHitSlack, enemyHeight);
        if (hit.hit && (!best.hit || hit.t < best.t)) {
            best = hit;
            bestIndex = i;
        }
    }

    if (bestIndex < 0) {
        return false; // No body on the path
    }

    Enemy& target = enemies[bestIndex];
    const glm::vec3 enemyFeet(target.x, target.y, target.z);

    const glm::vec3 endPos = projectile.position;
    projectile.position = best.point;
    // Range falloff must use the real impact distance, not the whole frame's
    // end position (which can overshoot a fast round deep behind the body).
    projectile.distanceTravelled = std::max(
        0.0f, projectile.distanceTravelled - glm::length(endPos - best.point));

    // Grenades/flashbangs do not deal their bullet damage on contact: the
    // throwable branch detonates them, and the blast applies its own fixed
    // damage.
    if (projectile.type == 1 || projectile.type == 2) {
        return true;
    }
    // A cosmetic shrapnel shard stops at the body but deals no damage.
    if (projectile.isFragment) {
        projectile.active = false;
        activeProjectiles--;
        return true;
    }

    // Cover between the muzzle and the body: only a bullet with enough
    // remaining penetration power can reach the target.
    if (projectileWallBetween(projectile, from, best.point)) {
        return false;
    }
    // Local explosive shell: leave it active so updateProjectiles() detonates
    // it at the impact point for splash damage (same as a wall/vehicle hit).
    if (projectile.type == 5 && projectile.owner == 0) {
        return true;
    }

    const humanoid::HitZone zone =
        humanoid::hitZone(best.point, enemyFeet, target.yaw);
    float damage = ammoDamage(projectile,
                              humanoid::damageMultiplier(zone));
    if (isUndeadMode() || target.undeadActor) {
        damage *= undeadIncomingDamageScale(
            target, UNDEAD_DMG_BULLET, projectile.velocity,
            zone == humanoid::HitZone::Head, &best.point, projectile.ammoType);
    }
    if (damage <= 0.0f) {
        // Shielder absorbed a frontal body shot: the round still stops.
        playSoundEffect("bullet_impact", best.point, 0.6f);
        projectile.active = false;
        activeProjectiles--;
        return true;
    }
    applyEnemyDamage(target, damage);

    // Incendiary rounds keep burning after the hit.
    if (ammo::burnDps(projectile.ammoType) > 0.0f) {
        applyBurnToEnemy(target, ammo::burnDps(projectile.ammoType),
                         ammo::burnDuration(projectile.ammoType));
    }
    // Shrapnel / frangible rounds spray a forward cone around the impact.
    // The directly hit target already took the bullet damage, so skip it in
    // the cone (otherwise one shot would double-hit the primary target).
    applyFragmentationCone(projectile, best.point, projectile.velocity,
                           bestIndex, -1);

    playSoundEffect("hit_flesh", best.point, 0.8f);
    playUiSound("hitmarker");
    std::cout << "Enemy hit (" << humanoid::hitZoneName(zone) << ", x"
              << humanoid::damageMultiplier(zone) << ")! Health: "
              << target.health << std::endl;

    // applyEnemyDamage() already routed the kill to killEnemy().
    // Bullets stop at the body they hit (throwables are handled above and must
    // stay active until the caller detonates them).
    projectile.active = false;
    activeProjectiles--;
    return true; // Hit detected
}

void Game::updateEnemies(float deltaTime) {
    if (isUndeadMode()) {
        updateUndeadEnemies(deltaTime);
        updateUndeadMode(deltaTime);
        return;
    }
    // Undead spawned through the console in a normal mode keep their own
    // undead AI (walking, specials, thread/leap logic) and are skipped by the
    // legacy practice-target loop below.
    bool hasUndeadActors = false;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (enemies[i].active && enemies[i].undeadActor) {
            hasUndeadActors = true;
            break;
        }
    }
    bool hasUndeadFx = false;
    for (const EnemyProjectile& p : enemyProjectiles)
        if (p.active) { hasUndeadFx = true; break; }
    for (const UndeadHazard& h : undeadHazards)
        if (h.active) { hasUndeadFx = true; break; }
    if (hasUndeadActors) updateUndeadEnemies(deltaTime);
    if (hasUndeadActors || hasUndeadFx) updateUndeadEffects(deltaTime);
    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!enemies[i].active) continue;
        if (enemies[i].undeadActor) continue;

        if (enemies[i].alive) {
            // Calculate direction to player, or to the nearest Saboteur decoy
            // when one is broadcasting a false position.
            glm::vec3 enemyPos(enemies[i].x, enemies[i].y, enemies[i].z);
            glm::vec3 targetPos = playerPos;
            float bestDecoyDist = glm::length(playerPos - enemyPos);
            for (const AbilityGadget& gadget : abilityGadgets_) {
                if (!gadget.active || gadget.kind != AbilityGadget::DECOY) continue;
                const float d = glm::length(gadget.position - enemyPos);
                if (d < bestDecoyDist) {
                    bestDecoyDist = d;
                    targetPos = gadget.position;
                }
            }
            glm::vec3 direction = targetPos - enemyPos;
            float distance = glm::length(direction);

            float vx = 0.0f, vy = 0.0f, vz = 0.0f;
            if (distance > 0.1f) { // Avoid division by zero
                // Normalize direction and move towards player (2.0 units per second)
                direction = glm::normalize(direction);
                vx = direction.x * 2.0f;
                vy = direction.y * 2.0f;
                vz = direction.z * 2.0f;
                enemies[i].x += vx * deltaTime;
                enemies[i].y += vy * deltaTime;
                enemies[i].z += vz * deltaTime;
                // Face the direction of travel (camera-yaw convention).
                if (std::abs(vx) + std::abs(vz) > 0.01f) {
                    enemies[i].yaw = glm::degrees(std::atan2(vz, vx));
                }
                // Aim the held weapon at the target's chest so its barrel
                // visibly points where the target is attacking.
                const glm::vec3 eye = enemyPos + glm::vec3(0.0f, 1.4f, 0.0f);
                const glm::vec3 target = targetPos + glm::vec3(0.0f, 1.1f, 0.0f);
                const glm::vec3 look = target - eye;
                const float lookLength = glm::length(look);
                if (lookLength > 0.001f) {
                    enemies[i].pitch = glm::degrees(
                        std::asin(glm::clamp(look.y / lookLength, -1.0f, 1.0f)));
                }
            }
            // Practice targets walk on the floor; the animation still reacts to
            // their own movement speed and direction.
            enemies[i].anim.advance(deltaTime, vx, 0.0f, vz, true);
        } else {
            // Dead: collapse onto the floor, then free the slot.
            enemies[i].anim.death = std::min(1.0f, enemies[i].anim.death + deltaTime * 4.5f);
            enemies[i].deathTimer -= deltaTime;
            if (enemies[i].deathTimer <= 0.0f) {
                enemies[i].active = false;
                enemies[i].alive = false;
                enemies[i].anim.death = 0.0f;
                if (activeEnemies > 0) activeEnemies--;
            }
        }
    }
}

bool Game::checkProjectilePlayerBody(Projectile& projectile) {
    // Hits are resolved once, by the shooter's client (or the bot AI), and
    // must not apply a second copy of the damage here. In singleplayer there
    // is no network client, but bot rounds still need to visibly stop on the
    // player's body instead of flying through and leaving a trail in the air.
    if (projectile.owner == 0) return false; // Skip own projectiles

    if (projectile.type == 1 || projectile.type == 2) {
        // Relayed grenade/flashbang: the blast is resolved by the thrower
        // (damage) or applies its own local flash effect.
        return false;
    }

    // A relayed bullet ends where it visibly hits this body, but the damage
    // packet comes from the shooter via the server. Sweep the step so a fast
    // relayed bullet cannot fly through us between two frames.
    const glm::vec3 from = projectileSegmentStart(projectile);
    const ProjectileSweepHit hit = sweepProjectileAgainstStanceBody(
        from, projectile.position, playerPos, camera.Yaw, bodyHitSlack,
        static_cast<uint8_t>(stance_));
    if (!hit.hit) return false;

    projectile.position = hit.point;
    projectile.active = false;
    activeProjectiles--;
    return true;
}

void Game::damagePlayer(float damage, ammo::Type ammoType,
                        const glm::vec3* sourcePos, const glm::vec3* hitPoint,
                        bool melee, bool shieldBlockable, int projectileType) {
    if (isDead || spawnProtectionTimer_ > 0.0f) return; // Dead or spawn-protected
    if (opInfiniteHealth_) {
        playerHealth = playerMaxHealth;
        return;
    }
    if (activeVehicle_ >= 0 && activeVehicle_ < vehicleCount_ &&
        vehiclesAvailable() && !melee) {
        const vehicles::Vehicle& v = vehicleList_[activeVehicle_];
        const glm::vec3 source = sourcePos ? *sourcePos
                                           : v.position + vehicles::forwardDir(v.yaw) * 10.0f;
        const glm::vec3 impact = hitPoint ? *hitPoint
                                          : vehicleImpactPointFromSource(activeVehicle_, source);
        glm::vec3 dir = impact - source;
        if (glm::length(dir) < 1e-4f) dir = glm::vec3(0.0f, 0.0f, -1.0f);
        applyVehicleDamage(activeVehicle_, damage, ammoType, source, impact,
                           glm::normalize(dir), false, projectileType);
        return;
    }
    if (shieldBlockable) {
        damage = shieldApplyIncomingDamage(damage, ammoType, sourcePos, hitPoint,
                                           melee);
        if (damage <= 0.0f) return;
    }
    
    if (!isConnectedToServer()) absorbArmor(damage, ammoType);
    damage *= roleIncomingDamageScale();
    if (damage <= 0.0f) return;
    registerSuppression(std::min(0.45f, 0.15f + damage * 0.004f +
                                           ammo::suppression(ammoType)));
    if (ammo::burnDps(ammoType) > 0.0f) {
        applyBurnToPlayer(ammo::burnDps(ammoType),
                          ammo::burnDuration(ammoType));
    }
    playerHealth -= damage;
    if (playerHealth < 0.0f) playerHealth = 0.0f;
    
    damageEffectTime = 1.0f; // Screen effect
    playerDamageCooldown = 1.0f; // 1 second immunity
    
    std::cout << "Player hit! Health: " << playerHealth << "/" << playerMaxHealth << std::endl;
    playSoundEffect("player_damage", playerPos + glm::vec3(0.0f, currentEyeHeight(), 0.0f), 0.9f);
    reportLocalDamage(damage);
    
    if (playerHealth <= 0.0f) {
        dieLocally();
    }
}

// ---------------------------------------------------------------------------
// Remote players: our own shots against them, relayed blasts on them, and
// their death state.
//
// The client that shot knows exactly where its shot went, so its own hits are
// authoritative and sent to the server (PACKET_PLAYER_DAMAGE). Everything is
// checked against the same body box the remote player is drawn with, so a hit
// no longer depends on a floating point far above or below the model.
// ---------------------------------------------------------------------------

bool Game::checkProjectileRemoteCollision(Projectile& projectile) {
    // Sweep this frame's whole step so fast shots cannot pass through a body.
    const glm::vec3 from = projectileSegmentStart(projectile);

    RemotePlayer* nearest = nullptr;
    int nearestIndex = -1;
    ProjectileSweepHit best;

    for (int i = 0; i < MAX_REMOTE_PLAYERS; i++) {
        RemotePlayer& remote = remotePlayers[i];
        if (!remote.active || remote.isDead) continue;
        if (networkClient && remote.id == networkClient->getClientId()) continue; // never shoot ourselves
        if (remoteIdInVehicle(remote.id)) continue; // vehicle collision handles occupants

        // Remote positions travel as feet positions. The box follows the
        // remote player's stance (standing / crouching / prone) and facing.
        const ProjectileSweepHit hit = sweepProjectileAgainstStanceBody(
            from, projectile.position, remote.position, remote.yaw,
            bodyHitSlack, remote.stance);
        if (!hit.hit) continue;
        if (!best.hit || hit.t < best.t) {
            best = hit;
            nearest = &remote;
            nearestIndex = i;
        }
    }

    if (!nearest) {
        return false;
    }

    const glm::vec3 endPos = projectile.position;
    projectile.position = best.point;
    // Use the exact impact distance for range falloff (see enemy hit path).
    projectile.distanceTravelled = std::max(
        0.0f, projectile.distanceTravelled - glm::length(endPos - best.point));

    if (projectile.type == 1 || projectile.type == 2) {
        // Our grenade/flashbang hit a body: the thrower resolves the
        // blast here, and the relayed copy (owner != 0) only draws it on
        // the other clients.
        return true;
    }
    if (projectile.isFragment) {
        projectile.active = false;
        activeProjectiles--;
        return true;
    }

    if (projectileWallBetween(projectile, from, best.point)) {
        return false;
    }
    if (projectile.type == 5 && projectile.owner == 0) {
        // Explosive shell: detonate in updateProjectiles() for splash damage.
        return true;
    }

    // Hit zone: head 2x, torso 1x, arms/legs/feet 0.5x. The multiplier is
    // applied by the shooter, so the server and the victim receive the
    // final damage exactly as resolved here.
    const humanoid::HitZone zone =
        humanoid::hitZone(best.point, nearest->position, nearest->yaw,
                          nearest->stance);
    const float damage = ammoDamage(projectile,
                                    humanoid::damageMultiplier(zone));

    // Incendiary rounds start a burn on a remote body this client owns.
    // The server never simulates burns, so online it stays a local visual.
    if (ammo::burnDps(projectile.ammoType) > 0.0f) {
        for (int b = 0; b < MAX_REMOTE_PLAYERS; ++b) {
            if (&remotePlayers[b] != nearest) continue;
            remoteBurns_[b].time = std::max(remoteBurns_[b].time,
                                            ammo::burnDuration(projectile.ammoType));
            remoteBurns_[b].dps = std::max(remoteBurns_[b].dps,
                                           ammo::burnDps(projectile.ammoType));
            break;
        }
    }
    applyFragmentationCone(projectile, best.point, projectile.velocity,
                           -1, nearestIndex);

    // A shotgun blast hits one target with several pellets per frame: the
    // pellets are separate damage, not a duplicate hit.
    if (networkClient && networkClient->isConnected()) {
        networkClient->sendPlayerDamage(nearest->id,
                                        static_cast<uint16_t>(damage),
                                        static_cast<uint8_t>(projectile.type),
                                        static_cast<uint8_t>(projectile.ammoType));
    } else {
        // Offline bot: the local host owns the body health and respawn.
        damageLocalBot(nearest->id, damage);
    }
    PvpRemote& book = pvpRemotes_[nearestIndex];
    book.lastHitTime = static_cast<float>(glfwGetTime());
    book.health = std::max(0.0f, book.health - damage);
    book.damageSent += static_cast<int>(damage);
    book.pending = true;
    book.sentAt  = std::chrono::steady_clock::now();
    nearest->anim.damage = 1.0f;
    if (roleSelectionEnabled() && localRole_ == roles::RECON) {
        addTracerReveal(nearest->position, nearest->id, nearest->team, 2.4f);
    }

    playSoundEffect("hit_flesh", best.point, 0.8f);
    playUiSound("hitmarker");
    if (book.health <= 0.0f && !book.killSoundPlayed) {
        book.killSoundPlayed = true;
        playUiSound("kill_bling");
    }
    std::cout << "Hit remote player " << nearest->id << " (" << humanoid::hitZoneName(zone)
              << ", x" << humanoid::damageMultiplier(zone) << ")"
              << " for " << damage << std::endl;

    projectile.active = false;
    activeProjectiles--;
    return true;
}

void Game::checkExplosionRemoteCollision(const glm::vec3& position, float radius,
                                          float damage, ammo::Type ammoType) {
    if (localBots_) {
        localBots_->explode(position, radius, damage, playerTeam & 1);
        return;
    }
    if (!networkClient || !networkClient->isConnected()) return;

    for (int i = 0; i < MAX_REMOTE_PLAYERS; i++) {
        RemotePlayer& remote = remotePlayers[i];
        if (!remote.active || remote.isDead) continue;
        if (remote.id == networkClient->getClientId()) continue;
        if (remoteIdInVehicle(remote.id)) continue;

        // Blasts are measured to the body box (feet position, any height
        // within the stance), so a grenade at the enemy's feet always connects
        // and lying behind cover is harder to hit.
        float distance = distanceToStanceBody(position, remote.position,
                                              remote.yaw, remote.stance);
        if (distance >= radius) continue;

        // Explosions do not fall off with distance: any body the blast reaches
        // takes the full explosion damage.
        const float amount = damage;
        networkClient->sendPlayerDamage(remote.id, static_cast<uint16_t>(amount), 1,
                                        static_cast<uint8_t>(ammoType));
        PvpRemote& book = pvpRemotes_[i];
        book.lastHitTime = static_cast<float>(glfwGetTime());
        book.health = std::max(0.0f, book.health - amount);
        book.damageSent += static_cast<int>(amount);
        book.pending = true;
        book.sentAt  = std::chrono::steady_clock::now();
        playUiSound("hitmarker");
        if (book.health <= 0.0f && !book.killSoundPlayed) {
            book.killSoundPlayed = true;
            playUiSound("kill_bling");
        }
        std::cout << "Blast hit remote player " << remote.id << " for " << amount << std::endl;
    }
}

void Game::updateRemotePlayerDeath(float deltaTime) {
    if (!networkClient || !networkClient->isConnected()) return;

    for (int i = 0; i < MAX_REMOTE_PLAYERS; i++) {
        RemotePlayer& remote = remotePlayers[i];
        if (!remote.active) continue;

        // Death and respawn are authoritative on the server: the body is just
        // hidden while isDead, and comes back with the respawn packet.

        PvpRemote& book = pvpRemotes_[i];
        if (!book.pending) continue;

        const float since = std::chrono::duration<float>(
            std::chrono::steady_clock::now() - book.sentAt).count();

        if (remote.isDead) {
            // The server has killed this player: everything we claimed is
            // settled. If one of our hits landed shortly before the death,
            // credit the kill on the local HUD (the server has no scoreboard
            // yet; this is the shooter's view of the exchange).
            const float sinceHit = static_cast<float>(glfwGetTime()) - book.lastHitTime;
            if (book.lastHitTime > 0.0f && sinceHit >= 0.0f && sinceHit < 3.0f) {
                kills_++;
                if (currentGameMode == TEAM_VS_TEAM &&
                    remote.team != static_cast<uint8_t>(playerTeam & 1)) {
                    if (playerTeam == 0) ++teamAScore_;
                    else                 ++teamBScore_;
                }
                if (!book.killSoundPlayed) {
                    playUiSound("kill_bling");
                }
                checkMatchEnd();
                std::cout << "Player " << remote.id << " eliminated - kill credited" << std::endl;
            }
            book = PvpRemote{};
            continue;
        }

        // No authoritative state after the hit: the packet (or its relay)
        // was lost. Re-send the damage we reported, so hits are not silently
        // dropped.
        if (since > pvpReportReconcileWindow) {
            const int missing = std::min(book.damageSent, 100);
            if (missing > 0) {
                std::cout << "Re-sending " << missing << " damage for player "
                          << remote.id << std::endl;
                networkClient->sendPlayerDamage(remote.id, static_cast<uint16_t>(missing), 0);
            }
            book.pending = false;
        }
    }
}

void Game::updateRemoteAnimations(float deltaTime) {
    for (int i = 0; i < MAX_REMOTE_PLAYERS; i++) {
        RemotePlayer& remote = remotePlayers[i];
        if (!remote.active) continue;

        if (remote.isDead) {
            // Advance the collapse; dead bodies stay on the map until the
            // server respawns the player at the next round.
            remote.anim.death = std::min(1.0f, remote.anim.death + deltaTime * 4.5f);
            remote.anim.advance(deltaTime, 0.0f, 0.0f, 0.0f, true);
            continue;
        }
        remote.anim.death = 0.0f;

        // Positions arrive at the packet rate, not every frame. A change in
        // height marks a jump/fall and keeps the air pose alive briefly, so
        // walking on an elevated platform is not mistaken for falling (the
        // server's velY is not reliable ground information there).
        if (!remote.anim.hasLastY) {
            remote.anim.lastY = remote.position.y;
            remote.anim.hasLastY = true;
        }
        const float dy = remote.position.y - remote.anim.lastY;
        remote.anim.lastY = remote.position.y;
        if (std::abs(dy) > 0.002f) {
            remote.anim.airHold = 0.25f;
        } else {
            remote.anim.airHold = std::max(0.0f, remote.anim.airHold - deltaTime);
        }
        const bool grounded = remote.anim.airHold <= 0.0f;
        remote.anim.advance(deltaTime, remote.velocity.x, remote.velocity.y,
                            remote.velocity.z, grounded);
    }
}

void Game::renderThermalEnemies(const glm::mat4& view, const glm::mat4& projection) {
    if (!playerModel_) return;

    // Reuse the viewmodel pass: it clears depth before drawing, which is
    // exactly the X-ray behaviour thermal needs. The viewmodel camera is the
    // world camera, so the white bodies land on their real screen positions.
    renderer.setViewmodelCamera(view, projection);

    auto drawBody = [&](GltfInstance& instance, const glm::vec3& feet,
                        float yaw, const humanoid::Anim& anim, uint8_t stance) {
        if (!instance.valid()) return;
        const float wall = wallThicknessBetween(
            camera.Position, feet + glm::vec3(0.0f, bodyCenterHeight, 0.0f));
        // Thermal radiation is blocked by cover: 0.5 m of wall is the limit.
        if (wall >= 0.5f) return;

        const float fade = 1.0f - wall / 0.5f;
        // A clear body is pushed into saturation (bright white); thicker cover
        // fades through gray until it disappears at the 0.5 m limit.
        const float tint = 1.0f + 10.0f * fade;
        posePlayerInstance(instance, anim, stance);
        const glm::mat4 root = humanoid::rootTransform(feet, yaw);
        renderer.submitViewModelModel(playerModel_.get(), &instance, root,
                                      glm::vec3(tint));
        // The held weapon is deliberately omitted: its emissive materials
        // would reintroduce a non-grayscale colour in the thermal view.
    };

    for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
        const RemotePlayer& remote = remotePlayers[i];
        if (!remote.active) continue;
        drawBody(remoteModelAnims[i], remote.renderPosition, remote.yaw,
                 remote.anim, remote.isDead ? 0 : remote.stance);
    }
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (!enemies[i].active) continue;
        drawBody(enemyModelAnims[i],
                 glm::vec3(enemies[i].x, enemies[i].y, enemies[i].z),
                 enemies[i].yaw, enemies[i].anim, 0);
    }
}

void Game::renderRemotePlayers() {
    for (int i = 0; i < MAX_REMOTE_PLAYERS; i++) {
        RemotePlayer& remote = remotePlayers[i];
        // Dead players are rendered too: their body collapses and stays on
        // the ground until the server respawns them next round.
        if (!remote.active) continue;
        // A remote player manning a vehicle is represented by that vehicle.
        if (remoteIdInVehicle(remote.id)) continue;

        // Smooth out the network rate: converge on the latest position. The
        // height follows exactly (a body never slides vertically between the
        // floor it stands on and the one behind), only X/Z are smoothed: a
        // stale height made the remote body float while its hits used the
        // real one.
        if (glm::length(remote.renderPosition - glm::vec3(0.0f)) < 0.001f) {
            remote.renderPosition = remote.position;
        } else {
            const float interpolationFactor = 0.2f;
            remote.renderPosition.x += (remote.position.x - remote.renderPosition.x) * interpolationFactor;
            remote.renderPosition.z += (remote.position.z - remote.renderPosition.z) * interpolationFactor;
            remote.renderPosition.y = remote.position.y;
        }

        // Team modes: teammates are blue, enemies red. Free-for-all modes
        // have no teammates, so everybody else is red.
        const bool teamMode = (currentGameMode == TEAM_VS_TEAM ||
                               currentGameMode == BOMB_DEFUSAL);
        const bool teammate = teamMode && (remote.team == playerTeam);
        const glm::vec3 color = teammate
                              ? glm::vec3(0.15f, 0.4f, 1.0f)   // blue
                              : glm::vec3(1.0f, 0.15f, 0.15f); // red

        const float healthPct = remote.isDead
                                    ? 0.0f
                                    : glm::clamp(remote.health / 100.0f, 0.0f, 1.0f);
        const uint8_t renderStance = remote.isDead ? 0 : remote.stance;
        const glm::mat4 actorRoot =
            humanoid::rootTransform(remote.renderPosition, remote.yaw);
        if (playerModel_ && remoteModelAnims[i].valid()) {
            posePlayerInstance(remoteModelAnims[i], remote.anim, renderStance);
            renderer.submitModel(playerModel_.get(), &remoteModelAnims[i],
                                 actorRoot, color);
            // Show the weapon they actually carry, aimed along their view;
            // a drone pilot stands still holding the handheld remote instead.
            if (!remote.isDead) {
                if (remote.pilotingDrone) {
                    renderActorDroneRemote(actorRoot, remoteModelAnims[i],
                                           remote.yaw, 0.0f, color, false);
                } else {
                    renderActorWeapon(actorRoot, remoteModelAnims[i], remote.weaponId,
                                      remote.yaw, remote.pitch);
                }
            }
        } else {
            humanoid::render(renderer, remote.renderPosition, remote.yaw, color,
                             healthPct, remote.anim, remote.pitch, !remote.isDead,
                             renderStance);
        }
    }
}

void Game::renderActorDroneRemote(const glm::mat4& actorRoot,
                                  GltfInstance& actorPose, float yaw,
                                  float pitch, const glm::vec3& tint,
                                  bool viewmodelPass) {
    (void)viewmodelPass;
    (void)pitch;
    if (playerHandRNode_ < 0 || !actorPose.valid()) return;
    const glm::mat4 handLocal = actorPose.globalTransform(playerHandRNode_);

    // actorPose.globalTransform is actor-space; transform via actorRoot for
    // the world-space hand position and orient the remote with the body.
    const glm::mat4 handWorldMat = actorRoot *
        glm::translate(glm::mat4(1.0f), glm::vec3(handLocal[3]));
    const glm::vec3 handPos = glm::vec3(handWorldMat[3]);

    const float yawRad = glm::radians(yaw);
    const glm::vec3 aim(std::cos(yawRad), 0.0f, std::sin(yawRad));
    glm::vec3 right = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), aim);
    if (glm::length(right) < 1e-4f) right = glm::vec3(1.0f, 0.0f, 0.0f);
    right = glm::normalize(right);
    const glm::vec3 up(0.0f, 1.0f, 0.0f);

    glm::mat4 remoteMat(1.0f);
    remoteMat[0] = glm::vec4(right, 0.0f);
    remoteMat[1] = glm::vec4(up, 0.0f);
    remoteMat[2] = glm::vec4(aim, 0.0f);
    remoteMat[3] = glm::vec4(handPos + aim * 0.16f - up * 0.04f, 1.0f);

    auto box = [&](const glm::vec3& localCentre, const glm::vec3& size,
                   const glm::vec3& color) {
        glm::mat4 m = remoteMat *
            glm::translate(glm::mat4(1.0f), localCentre) *
            glm::scale(glm::mat4(1.0f), size);
        renderer.drawCube(m, color * tint);
    };

    // Handheld controller: dark body, bright screen, two sticks, antenna.
    box(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.25f, 0.13f, 0.055f),
        glm::vec3(0.10f, 0.11f, 0.13f));
    box(glm::vec3(0.0f, 0.018f, 0.032f), glm::vec3(0.15f, 0.062f, 0.012f),
        glm::vec3(0.15f, 0.55f, 0.75f));
    box(glm::vec3(-0.075f, -0.035f, 0.035f), glm::vec3(0.035f, 0.035f, 0.025f),
        glm::vec3(0.04f, 0.045f, 0.05f));
    box(glm::vec3(0.075f, -0.035f, 0.035f), glm::vec3(0.035f, 0.035f, 0.025f),
        glm::vec3(0.04f, 0.045f, 0.05f));
    box(glm::vec3(0.10f, 0.11f, -0.01f), glm::vec3(0.012f, 0.13f, 0.012f),
        glm::vec3(0.08f, 0.09f, 0.10f));
    box(glm::vec3(0.10f, 0.18f, -0.01f), glm::vec3(0.025f, 0.025f, 0.025f),
        glm::vec3(0.95f, 0.22f, 0.16f));
}

void Game::renderLocalPilotBody() {
    if (!pilotingDrone() || isDead || !playerModel_ || !localPlayerBodyAnim_.valid())
        return;
    localPlayerBodyAnimState_ = humanoid::Anim{};
    const glm::vec3 color(0.70f, 0.82f, 1.0f);
    const glm::mat4 actorRoot = humanoid::rootTransform(playerPos, preDroneYaw_);
    posePlayerInstance(localPlayerBodyAnim_, localPlayerBodyAnimState_, 0);
    renderer.submitModel(playerModel_.get(), &localPlayerBodyAnim_, actorRoot,
                         color);
    renderActorDroneRemote(actorRoot, localPlayerBodyAnim_, preDroneYaw_,
                           0.0f, color, false);
}

// Bomb Defusal Mode Functions
void Game::updateBomb(float deltaTime) {
    if (!bombDefusalMode) return;

    // Elapsed round time drives the HUD in local play (and the server-owned
    // path keeps it in sync as a fallback between state packets).
    if (roundActive) roundTime += deltaTime;

    // Multiplayer: the dedicated server owns planting, defusing, the fuse and
    // the round result (see ServerBombManager). The client only advances the
    // visual countdown between state packets and plays the beeps; it must not
    // plant/defuse/explode locally or clients would disagree.
    const bool serverOwned = networkClient && networkClient->isConnected();
    if (serverOwned) {
        if (roundActive) {
            // The server broadcasts the authoritative clock; interpolate
            // between packets for a smooth HUD. Once planted, the bomb timer
            // replaces it.
            if (!bomb.planted) {
                roundTimeLeft = std::max(0.0f, roundTimeLeft - deltaTime);
            }
        }
        if (bomb.planted && !bomb.defused && roundActive) {
            const float before = bomb.plantTime;
            bomb.plantTime += deltaTime;
            if (bomb.plantTime > bomb.explodeTime) bomb.plantTime = bomb.explodeTime;
            const float remaining = bomb.explodeTime - bomb.plantTime;
            const float beepInterval = remaining <= 5.0f ? 0.5f : 1.0f;
            if (std::floor(before / beepInterval) != std::floor(bomb.plantTime / beepInterval)) {
                playSoundEffect("bomb_beep", bomb.position, remaining <= 5.0f ? 1.0f : 0.7f);
            }
        }

        // UDP is lossy: while an interaction is active keep telling the
        // server so a dropped request cannot leave the player "planting"
        // forever on their own screen. The server expires the intent when
        // these stop, so releasing E also cancels it.
        if (networkClient->isConnected() && (isPlanting || isDefusing)) {
            bombInteractResend_ -= deltaTime;
            if (bombInteractResend_ <= 0.0f) {
                bombInteractResend_ = 0.2f;
                networkClient->sendBombInteract(isPlanting ? BOMB_INTERACT_PLANT
                                                           : BOMB_INTERACT_DEFUSE);
            }
        } else {
            bombInteractResend_ = 0.0f;
        }
        return;
    }

    // Offline round clock: defenders win when it expires before a plant.
    if (roundActive && !bomb.planted) {
        roundTimeLeft = std::max(0.0f, roundTimeLeft - deltaTime);
        if (roundTimeLeft <= 0.0f) {
            endRound(1 - attackingTeam, ROUND_END_TIME_EXPIRED);
        }
    }
    
    // Update bomb timer if planted
    if (bomb.planted && !bomb.defused) {
        const float before = bomb.plantTime;
        bomb.plantTime += deltaTime;

        // Countdown beeps: once per second, twice as fast in the final 5 s.
        const float remaining = bomb.explodeTime - bomb.plantTime;
        const float beepInterval = remaining <= 5.0f ? 0.5f : 1.0f;
        if (std::floor(before / beepInterval) != std::floor(bomb.plantTime / beepInterval)) {
            playSoundEffect("bomb_beep", bomb.position, remaining <= 5.0f ? 1.0f : 0.7f);
        }
        
        // Check if bomb exploded
        if (bomb.plantTime >= bomb.explodeTime) {
            std::cout << "BOMB EXPLODED!" << std::endl;
            // The round-ending detonation is played by endRound() below so
            // every client (including multiplayer) hears the same echo.
            bomb.active = false;
            bomb.planted = false; // Prevent re-triggering
            endRound(bomb.plantingTeam, ROUND_END_BOMB_EXPLODED); // Attackers win
        }
    }
    
    // A round that just ended (time-out or detonation) must not still accept
    // a plant/defuse finish in the same frame.
    if (!roundActive) return;

    // Update planting progress
    if (isPlanting) {
        plantProgress += deltaTime;
        if (plantProgress >= 3.0f) { // 3 seconds to plant
            plantProgress = 0.0f;
            isPlanting = false;
            
            // Plant the bomb
            int siteIndex = getNearbyBombSite();
            if (siteIndex >= 0) {
                bomb.position = bombSites[siteIndex].position;
                bomb.planted = true;
                bomb.active = true;
                bomb.plantTime = 0.0f;
                bomb.plantingTeam = playerTeam;
                bomb.defused = false;
                playSoundEffect("bomb_plant", bomb.position);
                std::cout << "BOMB PLANTED by Team " << playerTeam << "!" << std::endl;
            }
        }
    }
    
    // Update defusing progress. A defuse kit halves the time, like the
    // server-side check (ServerBombManager uses the actor's kit).
    if (isDefusing) {
        const float defuseTime = defuseKit_ ? 2.0f : 4.0f;
        defuseProgress += deltaTime;
        if (defuseProgress >= defuseTime) {
            defuseProgress = 0.0f;
            isDefusing = false;
            
            // Defuse the bomb
            if (bomb.planted && !bomb.defused) {
                bomb.defused = true;
                bomb.active = false;
                playSoundEffect("bomb_defuse", bomb.position);
                std::cout << "BOMB DEFUSED!" << std::endl;
                endRound(1 - bomb.plantingTeam, ROUND_END_BOMB_DEFUSED); // Defenders win
            }
        }
    }

    if (roundActive) checkLocalBombRoundOutcome();
}

void Game::checkLocalBombRoundOutcome() {
    if (!bombDefusalMode || !roundActive || bomb.defused) return;

    // Count every participant on each team: the local player and the offline
    // bots. A team with no participants at all must not instantly lose.
    int present[2] = {0, 0};
    int alive[2] = {0, 0};

    const int localTeam = playerTeam & 1;
    present[localTeam] = 1;
    if (!isDead && !spectatorMode) alive[localTeam] = 1;

    if (localBots_) {
        for (const LocalBotHost::View& view : localBots_->views()) {
            const int team = view.team & 1;
            ++present[team];
            if (!view.isDead) ++alive[team];
        }
    }

    const int attackers = attackingTeam & 1;
    const int defenders = 1 - attackers;

    // Defenders eliminated: attackers win, with or without the bomb planted.
    if (present[defenders] > 0 && alive[defenders] == 0) {
        endRound(attackers, ROUND_END_DEFENDERS_ELIMINATED);
        return;
    }

    // Attackers eliminated before a plant: defenders win. After a plant the
    // defenders still have to defuse, exactly like the server rules.
    if (!bomb.planted && present[attackers] > 0 && alive[attackers] == 0) {
        endRound(defenders, ROUND_END_ATTACKERS_ELIMINATED);
    }
}

void Game::startPlanting() {
    if (!bombDefusalMode || bomb.planted || isPlanting) return;
    
    // Only attacking team can plant
    if (playerTeam != attackingTeam) return;
    
    int siteIndex = getNearbyBombSite();
    if (siteIndex >= 0) {
        isPlanting = true;
        plantProgress = 0.0f;
        playSoundEffect("bomb_plant", playerPos);
        // The server validates the site/team again and advances the timer.
        if (networkClient && networkClient->isConnected()) {
            networkClient->sendBombInteract(BOMB_INTERACT_PLANT);
        }
    }
}

void Game::startDefusing() {
    if (!bombDefusalMode || !bomb.planted || bomb.defused || isDefusing) return;
    
    // Only defending team can defuse
    if (playerTeam == bomb.plantingTeam) return;
    
    if (isNearBomb()) {
        isDefusing = true;
        defuseProgress = 0.0f;
        playSoundEffect("bomb_defuse", playerPos);
        if (networkClient && networkClient->isConnected()) {
            networkClient->sendBombInteract(BOMB_INTERACT_DEFUSE);
        }
    }
}

int Game::getNearbyBombSite() {
    // Match the server's use range (ServerBombManager::Config::useRange).
    // Horizontal distance is what matters; a site on a small platform must
    // still be usable when the player stands at a slightly different height.
    constexpr float kUseRange = 2.5f;
    constexpr float kUseHeight = 2.5f;
    for (int i = 0; i < activeBombSites; i++) {
        if (!bombSites[i].active) continue;

        const glm::vec3 delta = playerPos - bombSites[i].position;
        const float horizontal = std::sqrt(delta.x * delta.x + delta.z * delta.z);
        if (horizontal < kUseRange && std::abs(delta.y) < kUseHeight) {
            return i;
        }
    }
    return -1;
}

bool Game::isNearBomb() {
    if (!bomb.planted || bomb.defused || !bomb.active) return false;

    constexpr float kUseRange = 2.5f;
    constexpr float kUseHeight = 2.5f;
    const glm::vec3 delta = playerPos - bomb.position;
    const float horizontal = std::sqrt(delta.x * delta.x + delta.z * delta.z);
    return horizontal < kUseRange && std::abs(delta.y) < kUseHeight;
}

void Game::endRound(int winner, RoundEndReason reason) {
    // Prevent re-entry if round already ended
    if (roundEndTimer > 0.0f) return;
    
    roundActive = false;
    roundWinner = winner;
    roundEndReason = reason;
    // CS-style post-round window: players can keep moving for a few seconds
    // while the result popup is up, then the next round starts. Bomb defusal
    // uses the short 3 s window requested for the blast result.
    roundEndTimer = (currentGameMode == BOMB_DEFUSAL) ? 3.0f : 5.0f;
    if (winner == 0)      teamAScore_++;
    else if (winner == 1) teamBScore_++;
    // Offline economy: the round result pays the local player. Online the
    // dedicated server pays every participant and sends EconomyStatePacket.
    if (!isConnectedToServer() && isEconomyMode()) awardRoundMoney(winner);
    playUiSound("round_end");
    
    if (winner == 0) {
        std::cout << "ROUND OVER: Team A (Red) wins!" << std::endl;
    } else if (winner == 1) {
        std::cout << "ROUND OVER: Team B (Blue) wins!" << std::endl;
    } else {
        std::cout << "ROUND OVER: Draw!" << std::endl;
    }
    
    // Side switch schedule. Free play keeps the old round-by-round swap;
    // normal games switch once after round 12, swift games after round 6.
    bool swapSides = true;
    if (currentGameMode == BOMB_DEFUSAL && matchFormat_ != MATCH_FREE_PLAY) {
        const int played = roundNumber_;
        if (matchFormat_ == MATCH_NORMAL) {
            swapSides = (played == 12);
        } else if (matchFormat_ == MATCH_SWIFT) {
            swapSides = (played == 6);
        }
    }
    if (swapSides) attackingTeam = 1 - attackingTeam;

    // A round win can finish the match (13/7 round formats).
    checkMatchEnd();
    
    // Create a big explosion only when the bomb actually detonated. A defuse
    // or an elimination round end while the bomb is planted must not look
    // like a detonation.
    const bool bombExploded = reason == ROUND_END_BOMB_EXPLODED ||
                              (reason == ROUND_END_NONE && (bomb.planted || bomb.active));
    if (bombExploded) {
        // 2D/global sound: the detonation is heard across the whole map, not
        // attenuated by the listener's distance, and carries the echo baked
        // into bomb_explode_echo.wav.
        playUiSound("bomb_explode_echo");
    }
    if (bombExploded) {
        // Create a massive explosion
        for (int i = 0; i < MAX_EXPLOSIONS; i++) {
            if (!explosions[i].active) {
                explosions[i].position = bomb.position;
                explosions[i].scale = 0.5f;
                explosions[i].maxScale = 8.0f;  // Huge explosion!
                explosions[i].lifetime = 2.0f;  // 2 seconds duration
                explosions[i].active = true;
                explosions[i].color = glm::vec3(1.0f, 0.6f, 0.0f);  // Orange-red
                break;
            }
        }
        // Create a second overlapping explosion for more effect
        for (int i = 0; i < MAX_EXPLOSIONS; i++) {
            if (!explosions[i].active) {
                explosions[i].position = bomb.position + glm::vec3(1.0f, 0.0f, 1.0f);
                explosions[i].scale = 0.3f;
                explosions[i].maxScale = 6.0f;
                explosions[i].lifetime = 1.5f;
                explosions[i].active = true;
                explosions[i].color = glm::vec3(1.0f, 0.2f, 0.0f);  // Red
                break;
            }
        }
        // Third explosion for dramatic effect
        for (int i = 0; i < MAX_EXPLOSIONS; i++) {
            if (!explosions[i].active) {
                explosions[i].position = bomb.position + glm::vec3(-1.0f, 0.5f, -0.5f);
                explosions[i].scale = 0.4f;
                explosions[i].maxScale = 5.0f;
                explosions[i].lifetime = 1.8f;
                explosions[i].active = true;
                explosions[i].color = glm::vec3(1.0f, 0.8f, 0.0f);  // Yellow
                break;
            }
        }
    }
    
    // Also damage/kill the player if near the bomb explosion. In multiplayer
    // the server applies the blast to everyone (including us) and reports the
    // authoritative health; applying it here as well would double the damage.
    const bool serverOwnedBlast = networkClient && networkClient->isConnected();
    if (!serverOwnedBlast && bombExploded) {
        float distToBomb = glm::length(playerPos - bomb.position);
        if (distToBomb < 12.0f) {
            // A blast that reaches the body always deals the full damage; it
            // does not taper off towards the edge of the radius.
            damagePlayer(100.0f, ammo::FMJ, nullptr, nullptr, false, false);
        }
    }
}

void Game::updateRoundEndTimer(float deltaTime) {
    if (roundEndTimer > 0.0f) {
        roundEndTimer -= deltaTime;
        if (roundEndTimer <= 0.0f) {
            roundEndTimer = 0.0f;
            if (bombDefusalMode && networkClient && networkClient->isConnected()) {
                // The server owns the bomb-round intermission and starts the
                // next round itself. In a menu the new BombState parks the
                // local reset until the return; outside a menu it resets at
                // once. Never start the round from here (that raced the
                // server and respawned the player twice).
            } else if (isInMatchMenu()) {
                // Do not start the next round (and respawn everyone) while
                // the player is browsing a menu: hold it until the return.
                pendingRoundStart_ = true;
            } else if (!matchOver_) {
                startRound();
            }
        }
    }
}

void Game::startRound() {
    roundActive = true;
    roundTime = 0.0f;
    roundTimeLeft = kLocalBombRoundTime;
    buyTimeLeft_ = freezeTime_ + economy::kBuyGraceSeconds;
    roundAge_ = 0.0f;
    buyWindowClosed_ = false;
    roundNumber_++;
    teamADeaths = 0;
    teamBDeaths = 0;
    
    // Reset bomb
    bomb.planted = false;
    bomb.defused = false;
    bomb.active = false;
    bomb.plantTime = 0.0f;
    serverPlantActor_ = 0;
    serverDefuseActor_ = 0;
    
    // Reset players (a new round is also a respawn: one second of protection)
    resetGame();
    spawnProtectionTimer_ = kSpawnProtectionSeconds;

    // Single-player bomb defusal: bots that died in the previous round come
    // back at the same time as the player.
    if (localBots_) localBots_->startNewRound(attackingTeam);

    // Round-based multiplayer: tell the server so it revives the bots together
    // with the human players at the start of the next round.
    if (networkClient && networkClient->isConnected()) {
        networkClient->sendRoundStart(static_cast<uint8_t>(currentGameMode),
                                      static_cast<uint8_t>(attackingTeam & 1),
                                      static_cast<uint8_t>(matchFormat_));
    }

    playUiSound("round_start");
    std::cout << "NEW ROUND STARTED! Attacking Team: " << (attackingTeam == 0 ? "Team A (Red)" : "Team B (Blue)") << std::endl;

    // Class-based matches reopen the pick board before every round.
    if (roleSelectionEnabled() && !matchOver_) openClassSelect();
}

void Game::beginServerRound() {
    // The server already reset the round/bomb and revived everyone; this is
    // only the local side: take a fresh life at a spawn point. Never send a
    // round-start packet from here, or the server would restart the round.
    pendingRoundStart_ = false;
    pendingRoundStartFromServer_ = false;
    roundNumber_++;
    roundTime = 0.0f;
    roundActive = true;
    roundEndTimer = 0.0f;
    buyTimeLeft_ = freezeTime_ + economy::kBuyGraceSeconds;
    roundAge_ = 0.0f;
    buyWindowClosed_ = false;
    roundWinner = -1;
    roundEndReason = ROUND_END_NONE;
    serverRoundEnded = false;
    teamADeaths = 0;
    teamBDeaths = 0;

    resetGame();
    spawnProtectionTimer_ = kSpawnProtectionSeconds;
    playUiSound("round_start");
    std::cout << "NEW ROUND STARTED! Attacking Team: "
              << (attackingTeam == 0 ? "Team A (Red)" : "Team B (Blue)") << std::endl;

    if (roleSelectionEnabled() && !matchOver_) openClassSelect();
}

void Game::updateSpectator(float deltaTime) {
    if (!spectatorMode) return;

    // Free-flying camera, like the map editor: no gravity, no collision.
    // A spectator who died should be able to look around the map while the
    // round continues, not fall to the floor as a body.
    const float spectatorSpeed = 15.0f;
    glm::vec3 moveDir(0.0f);

    if (keyDown(keyBindings.forward))  moveDir += camera.Front;
    if (keyDown(keyBindings.backward)) moveDir -= camera.Front;
    if (keyDown(keyBindings.left))     moveDir -= camera.Right;
    if (keyDown(keyBindings.right))    moveDir += camera.Right;
    if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS)       moveDir += glm::vec3(0.0f, 1.0f, 0.0f);
    if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
        glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS) moveDir -= glm::vec3(0.0f, 1.0f, 0.0f);

    if (glm::length(moveDir) > 0.0001f) {
        moveDir = glm::normalize(moveDir);
        camera.Position += moveDir * spectatorSpeed * deltaTime;
    }

    // Keep the stored body position in sync with the free camera. It is not
    // used for collision (the body is dead) but keeps the network input
    // interesting position sensible.
    playerPos = camera.Position - glm::vec3(0.0f, currentEyeHeight(), 0.0f);
    playerVelocity = glm::vec3(0.0f);
    camera.updateCameraVectors();
}

// ---------------------------------------------------------------------------
// Single-player bots
// ---------------------------------------------------------------------------

int Game::debugLocalBotCount() const {
    return localBots_ ? localBots_->botCount() : 0;
}

int Game::debugLocalBotBlindedCountForTest() const {
    return localBots_ ? localBots_->blindedCount() : 0;
}

int Game::setupBotsTeamA() const {
    // Deathmatch has a single bot pool; the bot AI ignores team sides in that
    // mode, so all of them go on side A.
    return matchUsesTeamScore() ? std::max(0, botSetupTeamA_)
                                : std::max(0, botSetupBots_);
}

int Game::setupBotsTeamB() const {
    return matchUsesTeamScore() ? std::max(0, botSetupTeamB_) : 0;
}

void Game::startLocalBots() {
    stopLocalBots();
    if (multiplayerMode || activeMapFile_.empty() || isUndeadMode()) return;
    if (setupBotsTeamA() <= 0 && setupBotsTeamB() <= 0) return;

    LocalBotHost::Config config;
    config.mapPath = "assets/maps/" + activeMapFile_;
    config.mapName = activeMapFile_;
    config.gameMode = static_cast<int>(currentGameMode);
    config.matchFormat = static_cast<int>(matchFormat_);
    config.attackingTeam = attackingTeam & 1;
    config.botsTeamA = setupBotsTeamA();
    config.botsTeamB = setupBotsTeamB();
    config.accuracy = static_cast<float>(botSetupAccuracy_) / 100.0f;
    config.friendlyFire = false;

    auto host = std::make_unique<LocalBotHost>();
    if (!host->init(config)) {
        std::cerr << "[LocalBots] Init failed" << std::endl;
        return;
    }
    localBots_ = std::move(host);
}

void Game::stopLocalBots() {
    if (!localBots_) return;
    const uint32_t firstId = LocalBotHost::kFirstBotId;
    for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
        if (remotePlayers[i].active && remotePlayers[i].id >= firstId) {
            remotePlayers[i].active = false;
            remotePlayers[i].isDead = true;
            pvpRemotes_[i] = PvpRemote{};
        }
    }
    localBots_.reset();
}

void Game::updateLocalBots(float deltaTime) {
    if (!localBots_) return;

    const bool playerAlive = !isDead && !spectatorMode && gameState == PLAYING;
    const bool playerArmored = activeVehicle_ >= 0 && activeVehicle_ < vehicleCount_ &&
                               vehiclesAvailable() && !vehicleList_[activeVehicle_].destroyed;
    localBots_->update(
        deltaTime, playerPos, playerTeam & 1, playerAlive, playerArmored,
        [this](float damage, const glm::vec3& source, uint8_t projectileType) {
            // Anti-armour riflemen fire AP rifle rounds (projectile type 4)
            // when the player is in a vehicle; ordinary pistol/shotgun FMJ
            // rounds cannot penetrate vehicle armour.
            const ammo::Type ammoType =
                (projectileType == 4) ? ammo::AP : ammo::FMJ;
            damagePlayer(damage, ammoType, &source, nullptr, false, true,
                         static_cast<int>(projectileType));
        },
        [this](const glm::vec3& origin, const glm::vec3& velocity, uint8_t type) {
            // Visible tracer round. Damage is already applied by the bot AI,
            // but the round still travels from the muzzle, collides with the
            // player/map and stops there (see updateProjectiles).
            const ammo::Type visAmmo = (type == 4) ? ammo::AP : ammo::FMJ;
            createProjectile(origin, velocity, 1.2f, 1u, static_cast<int>(type),
                             visAmmo);
        });

    // Copy bodies into the existing remote-player slots so rendering,
    // hit detection and animations work exactly like networked players.
    const std::vector<LocalBotHost::View> views = localBots_->views();
    for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
        if (i >= static_cast<int>(views.size())) {
            if (remotePlayers[i].active && remotePlayers[i].id >= LocalBotHost::kFirstBotId) {
                remotePlayers[i].active = false;
                remotePlayers[i].isDead = true;
                pvpRemotes_[i] = PvpRemote{};
            }
            continue;
        }

        const LocalBotHost::View& view = views[static_cast<size_t>(i)];
        const bool isNew = !remotePlayers[i].active || remotePlayers[i].id != view.id;
        const bool respawned = !isNew && remotePlayers[i].isDead && !view.isDead;
        if (isNew || respawned) {
            remotePlayers[i].anim = humanoid::Anim{};
            pvpRemotes_[i] = PvpRemote{};
            remotePlayers[i].renderPosition = view.position;
        }
        remotePlayers[i].id       = view.id;
        remotePlayers[i].position = view.position;
        remotePlayers[i].velocity = view.velocity;
        remotePlayers[i].yaw      = view.yaw;
        remotePlayers[i].pitch    = view.pitch;
        remotePlayers[i].health   = view.health;
        remotePlayers[i].isDead   = view.isDead;
        remotePlayers[i].active   = true;
        remotePlayers[i].team     = view.team;
        remotePlayers[i].stance   = 0;   // bot AI never crouches or goes prone
        remotePlayers[i].weaponId = view.weaponId;
        // A fresh shot starts the firing pose/flash and plays the gunshot
        // once per trigger (the AI reports every pellet, but the pose timer
        // only resets once between bursts).
        const bool newBotShot = view.shooting && remotePlayers[i].anim.shoot < 0.5f;
        if (view.shooting) remotePlayers[i].anim.shoot = 1.0f;
        if (newBotShot) {
            const char* sound = view.weaponId == 1 ? "shotgun_fire"
                              : view.weaponId == 2 ? "sniper_fire"
                                                   : "pistol_fire";
            playSoundEffect(sound, view.position + glm::vec3(0.0f, 1.3f, 0.0f), 0.8f);
        }
    }

    // The host is the scoreboard in single player.
    kills_ = localBots_->playerKills();
    if (currentGameMode == TEAM_VS_TEAM) {
        teamAScore_ = localBots_->teamAKills();
        teamBScore_ = localBots_->teamBKills();
    }
    checkMatchEnd();
}

bool Game::damageLocalBot(uint32_t id, float damage) {
    if (!localBots_) return false;
    const int killsBefore = localBots_->playerKills();
    const bool hit = localBots_->damageBot(id, damage, playerTeam & 1);
    if (hit) {
        kills_ = localBots_->playerKills();
        if (kills_ > killsBefore) awardKillMoney();
        if (currentGameMode == TEAM_VS_TEAM) {
            teamAScore_ = localBots_->teamAKills();
            teamBScore_ = localBots_->teamBKills();
        }
        checkMatchEnd();
    }
    return hit;
}

// ---------------------------------------------------------------------------
// Match length / win conditions
// ---------------------------------------------------------------------------

int Game::matchKillTarget() const {
    if (matchFormat_ == MATCH_NORMAL) return 50;
    if (matchFormat_ == MATCH_SWIFT) return 25;
    return 0;
}

int Game::matchRoundTarget() const {
    if (matchFormat_ == MATCH_NORMAL) return 13;
    if (matchFormat_ == MATCH_SWIFT) return 7;
    return 0;
}

bool Game::matchUsesTeamScore() const {
    return currentGameMode == TEAM_VS_TEAM || currentGameMode == BOMB_DEFUSAL;
}

void Game::checkMatchEnd() {
    if (matchOver_ || matchFormat_ == MATCH_FREE_PLAY) return;

    if (currentGameMode == BOMB_DEFUSAL) {
        // First to the format's round target wins (13 normal, 7 swift).
        // There is no win-by-two overtime: 12-12 is decided by the next round.
        const int target = matchRoundTarget();
        const int best = std::max(teamAScore_, teamBScore_);
        if (best < target) return;
        matchOver_ = true;
        matchWinner_ = teamAScore_ > teamBScore_ ? 0 : 1;
        playUiSound("round_end");
        std::cout << "MATCH OVER: Team " << (matchWinner_ == 0 ? "A" : "B")
                  << " wins " << teamAScore_ << ":" << teamBScore_ << std::endl;
        return;
    }

    const int target = matchKillTarget();
    if (target <= 0) return;

    if (currentGameMode == TEAM_VS_TEAM) {
        if (teamAScore_ < target && teamBScore_ < target) return;
        matchOver_ = true;
        matchWinner_ = teamAScore_ >= target ? 0 : 1;
    } else {
        if (kills_ < target) return;
        matchOver_ = true;
        matchWinner_ = 2;   // the local player
    }
    playUiSound("round_end");
    std::cout << "MATCH OVER: " << (matchWinner_ == 2
                                        ? std::string("player")
                                        : "Team " + std::string(matchWinner_ == 0 ? "A" : "B"))
              << " reached " << target << " kills" << std::endl;
}

void Game::restartMatch() {
    matchOver_ = false;
    matchWinner_ = -1;
    attackingTeam = 0;
    roundNumber_ = 1;
    teamAScore_ = 0;
    teamBScore_ = 0;
    refreshBombSitesForMode();
    resetGame();
    if (!multiplayerMode && (setupBotsTeamA() > 0 || setupBotsTeamB() > 0)) {
        startLocalBots();
    }
}

