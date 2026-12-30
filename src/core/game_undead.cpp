/**
 * @file game_undead.cpp
 * @brief Undead survival mode: wave director, enemy AI, cargo drops and co-op.
 *
 * Offline the local client owns the whole simulation. Online, the lowest-id
 * human on the map hosts the wave/enemy simulation and broadcasts snapshots
 * through the dedicated server; peers send hits back to the host and resolve
 * shared enemy projectiles / hazards against their own body. It reuses the
 * existing Enemy slots (so shooting, melee, explosions, fire and the HUD keep
 * working) and the normal player damage / economy helpers.
 */

#include "game.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numeric>
#include <queue>
#include <glm/gtc/matrix_transform.hpp>

namespace {

float horizontalDistance(const glm::vec3& a, const glm::vec3& b) {
    const float dx = a.x - b.x;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}

float random01() {
    return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
}

constexpr float kUndeadNavCell = 1.0f;
constexpr float kUndeadNavHalf = 0.42f;
constexpr float kUndeadNavHeight = 1.80f;
constexpr float kUndeadNavDrop = 2.40f;
constexpr float kUndeadAttackVerticalReach = 1.0f;
constexpr float kSupplyCrateIdleSeconds = 180.0f;
constexpr float kSupplyCrateOpenFadeSeconds = 1.4f;
constexpr float kSupplyCrateInteractRange = 2.6f;
constexpr uint8_t kBossFlagHitApplied = 1u << 0;
constexpr uint8_t kBossFlagIntroDone = 1u << 2;
constexpr uint8_t kBossFlagPendingTransition = 1u << 3;

bool undeadBoxBlocked(const Map& map, float x, float feetY, float z,
                      float half, float height) {
    const glm::vec3 mn(x - half, feetY + 0.05f, z - half);
    const glm::vec3 mx(x + half, feetY + height, z + half);
    return map.boxOverlapsBlock(mn, mx);
}

} // namespace

/// Each undead kind has its own creature voice so a horde reads as distinct
/// creatures rather than one shared groan bank.
const char* Game::undeadVoiceSound(undead::Kind kind) const {
    switch (kind) {
        case undead::WALKER:     return "undead_walker_voice";
        case undead::RUNNER:     return "undead_runner_screech";
        case undead::BRUTE:      return "undead_brute_roar";
        case undead::BOSS:       return "undead_boss_roar";
        case undead::CRAWLER:    return "undead_crawler_chitter";
        case undead::SPITTER:    return "undead_spitter_hiss";
        case undead::BLOATER:    return "undead_bloater_gurgle";
        case undead::STALKER:    return "undead_stalker_hiss";
        case undead::SHIELDER:   return "undead_shielder_grumble";
        case undead::HOWLER:     return "undead_howler_howl";
        case undead::WRAITH:     return "undead_wraith_wail";
        case undead::SCREAMER:   return "undead_screamer";
        case undead::JUGGERNAUT: return "undead_juggernaut_roar";
        case undead::NECROMANCER:return "undead_necromancer_chant";
        case undead::HOUND:      return "undead_hound_bark";
        case undead::GAS_GHOUL:  return "undead_gas_ghoul_hiss";
        case undead::BANSHEE:    return "undead_banshee_scream";
        case undead::BEHEMOTH:   return "undead_behemoth_roar";
        case undead::THROWER:    return "undead_thrower_growl";
        case undead::GHOST_LADY: return "undead_ghost_lady_voice";
        case undead::PHIL_THE_STICK: return "undead_phil_voice";
        default:                 return "undead_groan_1";
    }
}

/// Per-kind attack cue. Special attacks have dedicated effects layered in
/// their own ability branches; this covers the melee / generic swing voice.
const char* Game::undeadAttackSound(undead::Kind kind) const {
    switch (kind) {
        case undead::BRUTE:      return "undead_brute_roar";
        case undead::BOSS:       return "undead_boss_roar";
        case undead::CRAWLER:    return "undead_crawler_chitter";
        case undead::SHIELDER:   return "undead_shielder_grumble";
        case undead::HOWLER:     return "undead_howler_howl";
        case undead::WRAITH:     return "undead_wraith_wail";
        case undead::SCREAMER:   return "undead_screamer";
        case undead::JUGGERNAUT: return "undead_juggernaut_roar";
        case undead::NECROMANCER:return "undead_necromancer_chant";
        case undead::HOUND:      return "undead_hound_bark";
        case undead::GAS_GHOUL:  return "undead_gas_ghoul_hiss";
        case undead::BANSHEE:    return "undead_banshee_scream";
        case undead::BEHEMOTH:   return "undead_behemoth_roar";
        case undead::THROWER:    return "undead_thrower_growl";
        case undead::SPITTER:    return "undead_spitter_spit";
        case undead::BLOATER:    return "undead_bloater_burst";
        case undead::STALKER:    return "undead_stalker_dash";
        case undead::RUNNER:     return "undead_runner_screech";
        case undead::GHOST_LADY: return "undead_ghost_lady_lunge";
        case undead::PHIL_THE_STICK: return "undead_phil_attack";
        default:                 return "undead_attack";
    }
}

float Game::undeadVoiceVolume(undead::Kind kind) const {
    const undead::Def& def = undead::def(kind);
    if (def.boss) return 0.95f;
    switch (kind) {
        case undead::BRUTE:
        case undead::JUGGERNAUT:
        case undead::BEHEMOTH:
            return 0.86f;
        case undead::CRAWLER:
        case undead::HOUND:
        case undead::RUNNER:
            return 0.58f;
        case undead::PHIL_THE_STICK:
            return 0.78f;
        default:
            return 0.66f;
    }
}


// ---------------------------------------------------------------------------
// Wave director
// ---------------------------------------------------------------------------

void Game::resetUndeadRun() {
    undeadWave_ = 0;
    for (int& count : undeadSpawnQueue_) count = 0;
    undeadSpawnsRemaining_ = 0;
    undeadWaveTotal_ = 0;
    undeadWaveKilled_ = 0;
    undeadSpawnTimer_ = 0.0f;
    undeadIntermission_ = undead::firstWaveDelaySeconds();
    undeadWaveActive_ = false;
    undeadIntroKinds_.clear();
    undeadWaveIntroTimer_ = 0.0f;
    undeadSeenKindsMask_ = 0;
    undeadPathSearches_ = 0;
    undeadNetSendTimer_ = 0.0f;
    undeadGroanTimer_ = 1.5f + random01() * 2.0f;
    undeadOrderFlash_ = 0.0f;

    for (SupplyDrop& drop : supplyDrops) drop = SupplyDrop{};
    supplyPlane_ = SupplyPlane{};
    for (EnemyProjectile& p : enemyProjectiles) p = EnemyProjectile{};
    for (UndeadHazard& h : undeadHazards) h = UndeadHazard{};
}

void Game::startUndeadWave() {
    if (!isUndeadMode() || !currentMap) return;

    ++undeadWave_;
    const undead::WaveComposition plan = undead::composition(undeadWave_);
    const int counts[undead::KIND_COUNT] = {
        plan.walkers, plan.runners, plan.brutes, plan.bosses,
        plan.crawlers, plan.spitters, plan.bloaters, plan.stalkers,
        plan.shielders, plan.howlers, plan.wraiths, plan.screamers,
        plan.juggernauts, plan.necromancers, plan.hounds, plan.gasGhouls,
        plan.banshees, plan.behemoths, plan.throwers, plan.ghostLadies,
        plan.phils
    };
    undeadIntroKinds_.clear();
    for (int k = 0; k < undead::KIND_COUNT; ++k) {
        undeadSpawnQueue_[k] = counts[k];
        if (counts[k] <= 0) continue;
        const uint32_t bit = 1u << k;
        if ((undeadSeenKindsMask_ & bit) == 0u) {
            undeadSeenKindsMask_ |= bit;
            undeadIntroKinds_.push_back(static_cast<undead::Kind>(k));
        }
    }
    undeadWaveIntroTimer_ = undeadIntroKinds_.empty()
                                ? 0.0f
                                : kUndeadWaveIntroSeconds;
    undeadSpawnsRemaining_ = plan.total();
    undeadWaveTotal_ = plan.total();
    undeadWaveKilled_ = 0;
    undeadSpawnTimer_ = 0.35f;
    undeadWaveActive_ = true;

    std::cout << "[Undead] Wave " << undeadWave_ << " incoming: "
              << plan.total() << " undead (" << plan.walkers << " walkers, "
              << plan.runners << " runners, " << plan.brutes << " brutes, "
              << plan.bosses << " boss(es), " << plan.ghostLadies
              << " ghost lady, " << plan.phils << " phil)";
    if (undeadWave_ == 5 || undeadWave_ == 10) std::cout << " - BOSS WAVE";
    std::cout << std::endl;
    playUiSound("round_start");
}

glm::vec3 Game::pickUndeadSpawnPosition() const {
    if (!currentMap) return playerPos + glm::vec3(10.0f, 0.0f, 0.0f);

    const auto& spawns = currentMap->getSpawnPoints();
    if (!spawns.empty()) {
        for (int attempt = 0; attempt < 24; ++attempt) {
            const SpawnPoint& spawn = spawns[static_cast<size_t>(
                std::rand() % static_cast<int>(spawns.size()))];
            const float dist = horizontalDistance(spawn.position, playerPos);
            // Prefer points out of immediate sight; near the end of the
            // retries accept any authored point so small maps still spawn.
            if (dist < 6.5f && attempt < 16) continue;
            glm::vec3 feet = spawn.position;
            if (placeAtSafePosition(feet, 2.0f) && undeadSameAreaAsPlayer(feet))
                return feet;
        }
    }

    // Maps without authored spawns: pick a ring around the player.
    for (int attempt = 0; attempt < 32; ++attempt) {
        const float angle = random01() * 6.2831853f;
        const float radius = 9.0f + random01() * 7.0f;
        glm::vec3 feet = playerPos + glm::vec3(std::cos(angle) * radius, 0.0f,
                                               std::sin(angle) * radius);
        if (placeAtSafePosition(feet, 2.5f) && undeadSameAreaAsPlayer(feet))
            return feet;
    }

    // Last resort: a nearby ring around the player.
    for (int attempt = 0; attempt < 16; ++attempt) {
        const float angle = random01() * 6.2831853f;
        const float radius = 4.0f + random01() * 4.0f;
        glm::vec3 feet = playerPos + glm::vec3(std::cos(angle) * radius, 0.0f,
                                               std::sin(angle) * radius);
        if (placeAtSafePosition(feet, 2.0f)) return feet;
    }
    SpawnPoint fallback = currentMap->getRandomSpawnPoint();
    glm::vec3 feet = fallback.position;
    placeAtSafePosition(feet, 2.0f);
    return feet;
}

void Game::spawnUndead(undead::Kind kind, const glm::vec3& position) {
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (enemies[i].active) continue;

        const undead::Def& def = undead::def(kind);
        glm::vec3 feet = position;
        placeAtSafePosition(feet, 2.0f);

        enemies[i].x = feet.x;
        enemies[i].y = feet.y;
        enemies[i].z = feet.z;
        float sizeScale = 1.0f;
        if (kind == undead::PHIL_THE_STICK) {
            const float u = std::clamp(random01(), 0.0f, 1.0f);
            sizeScale = undead::kPhilMinSizeScale +
                        (undead::kPhilMaxSizeScale - undead::kPhilMinSizeScale) * u;
        }
        enemies[i].sizeScale = sizeScale;
        enemies[i].maxHealth = def.health * undead::healthScale(undeadWave_) *
                               (kind == undead::PHIL_THE_STICK
                                    ? undead::philSizeHealthMult(sizeScale)
                                    : 1.0f);
        enemies[i].health = enemies[i].maxHealth;
        enemies[i].active = true;
        enemies[i].alive = true;
        enemies[i].yaw = 0.0f;
        enemies[i].pitch = 0.0f;
        enemies[i].weaponId = static_cast<uint8_t>(KNIFE);
        enemies[i].deathTimer = 0.0f;
        enemies[i].anim = humanoid::Anim{};
        enemies[i].burnTime = 0.0f;
        enemies[i].burnDps = 0.0f;
        enemies[i].undeadKind = kind;
        enemies[i].undeadActor = true;
        enemies[i].attackCooldown = 0.4f + random01() * 0.6f;
        enemies[i].navPath.clear();
        enemies[i].navIndex = 0;
        enemies[i].navGoal = feet;
        enemies[i].navRepathTimer = 0.0f;
        enemies[i].verticalVelocity = 0.0f;
        enemies[i].stuckTimer = 0.0f;
        enemies[i].revealAnchor = feet;
        enemies[i].revealStationaryTime = 0.0f;
        enemies[i].revealBlinkTime = -1.0f;
        enemies[i].wanderTimer = 0.0f;
        enemies[i].wanderSide = random01() < 0.5f ? -1.0f : 1.0f;
        enemies[i].specialTimer = 0.4f + random01() * 0.6f;
        enemies[i].fuseTimer = 0.0f;
        enemies[i].sprintTimer = 0.0f;
        enemies[i].forcedRevealTimer = 0.0f;
        enemies[i].exposedTimer = 0.0f;
        enemies[i].flashTimer = 0.0f;
        enemies[i].shieldFeatures = weapon_defs::UPG_SHIELD_WINDOW;
        enemies[i].shieldWindowHits = weapon_defs::kShieldWindowMaxHits;
        enemies[i].shieldAbilityCooldown = 0.0f;
        if (kind == undead::SHIELDER) {
            // The undead Shielder always carries the bulletproof window and
            // has a 5% chance for each other shield feature.
            if (random01() < 0.05f)
                enemies[i].shieldFeatures |= weapon_defs::UPG_SHIELD_FLASH;
            if (random01() < 0.05f)
                enemies[i].shieldFeatures |= weapon_defs::UPG_SHIELD_SIDEARM;
            if (random01() < 0.05f)
                enemies[i].shieldFeatures |= weapon_defs::UPG_SHIELD_SPIKES;
        }
        enemies[i].airborne = false;
        enemies[i].thrownAirborne = false;
        enemies[i].airHitUsed = false;
        enemies[i].airVelocity = glm::vec3(0.0f);
        enemies[i].airTime = 0.0f;
        enemies[i].bossAnim = undead::BossAnim::Idle;
        enemies[i].bossAnimTime = 0.0f;
        enemies[i].bossActionTimer = 0.0f;
        enemies[i].bossActionDuration = 0.0f;
        enemies[i].bossActionCooldown = 0.6f;
        enemies[i].bossTurnCooldown = 0.0f;
        enemies[i].bossPhase = 0;
        enemies[i].bossMode = 0;
        enemies[i].bossAction = 0;
        enemies[i].bossPending = 0;
        enemies[i].bossFlags = 0;
        enemies[i].showBossBar =
            isUndeadMode() &&
            ((kind == undead::GHOST_LADY && undeadWave_ == 10) ||
             (kind == undead::PHIL_THE_STICK && undeadWave_ == 5));
        if (kind == undead::THROWER) enemies[i].specialTimer = 0.45f;
        if (kind == undead::CRAWLER) enemies[i].specialTimer = 0.35f;
        if (kind == undead::NECROMANCER) enemies[i].specialTimer = 0.35f;
        if (kind == undead::HOWLER) enemies[i].specialTimer = 0.8f;
        lastSpawnedEnemy_ = i;
        activeEnemies++;
        playSoundEffect(undeadVoiceSound(kind),
                        feet + glm::vec3(0.0f, 0.9f, 0.0f),
                        undeadVoiceVolume(kind),
                        0.93f + random01() * 0.12f);
        break;
    }
}

void Game::applyEnemyDamage(Enemy& enemy, float damage) {
    if (!enemy.active || !enemy.alive || damage <= 0.0f) return;
    if (isUndeadMode() && networkClient && networkClient->isConnected() &&
        !undeadIsHost()) {
        const int slot = static_cast<int>(&enemy - enemies);
        if (slot >= 0 && slot < MAX_ENEMIES) {
            // Optimistic local hit feedback; the host applies the authoritative
            // hit and the next snapshot confirms health / death.
            networkClient->sendUndeadAction(static_cast<uint8_t>(slot), damage);
        }
    }
    enemy.health -= damage;
    enemy.anim.damage = 1.0f;
    // Recon passive: enemies the class damages are marked for the team.
    if (roleSelectionEnabled() && localRole_ == roles::RECON) {
        enemy.forcedRevealTimer = std::max(enemy.forcedRevealTimer, 3.0f);
        if (enemy.revealBlinkTime < 0.0f) enemy.revealBlinkTime = 0.0f;
    }
    if (enemy.health <= 0.0f) {
        killEnemy(enemy);
    } else if (enemy.undeadKind == undead::PHIL_THE_STICK &&
               enemy.bossAction == 0 && enemy.bossTurnCooldown <= 0.0f) {
        startUndeadStickAction(enemy, undead::StickAnim::Damage);
        enemy.bossTurnCooldown = 3.6f;
    }
}

void Game::updateUndeadReveals(float deltaTime) {
    if (!isUndeadMode() || deltaTime <= 0.0f) return;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy& enemy = enemies[i];
        if (!enemy.active || !enemy.alive) {
            enemy.revealStationaryTime = 0.0f;
            enemy.revealBlinkTime = -1.0f;
            continue;
        }
        const glm::vec3 position(enemy.x, enemy.y, enemy.z);
        if (enemy.forcedRevealTimer > 0.0f) {
            // Banshee / Stalker reveal ignores movement and runs one full
            // 3-blink sequence.
            enemy.forcedRevealTimer = std::max(0.0f, enemy.forcedRevealTimer - deltaTime);
            if (enemy.revealBlinkTime < 0.0f) enemy.revealBlinkTime = 0.0f;
            enemy.revealBlinkTime += deltaTime;
            if (enemy.revealBlinkTime >= undead::kRevealBlinkDuration ||
                enemy.forcedRevealTimer <= 0.0f) {
                enemy.revealBlinkTime = -1.0f;
                enemy.forcedRevealTimer = 0.0f;
                enemy.revealStationaryTime = 0.0f;
                enemy.revealAnchor = position;
            }
            continue;
        }
        const float moved = glm::length(position - enemy.revealAnchor);

        if (enemy.revealBlinkTime >= 0.0f) {
            // Moving cancels a reveal; just standing still lets the 3 blinks
            // finish, then the 5-second wait starts again.
            if (moved > 0.45f) {
                enemy.revealBlinkTime = -1.0f;
                enemy.revealStationaryTime = 0.0f;
                enemy.revealAnchor = position;
                continue;
            }
            enemy.revealBlinkTime += deltaTime;
            if (enemy.revealBlinkTime >= undead::kRevealBlinkDuration) {
                enemy.revealBlinkTime = -1.0f;
                enemy.revealStationaryTime = 0.0f;
                enemy.revealAnchor = position;
            }
            continue;
        }

        if (moved > 0.45f) {
            enemy.revealAnchor = position;
            enemy.revealStationaryTime = 0.0f;
        } else {
            enemy.revealStationaryTime += deltaTime;
            if (enemy.revealStationaryTime >= undead::kRevealStationarySeconds) {
                enemy.revealStationaryTime = 0.0f;
                enemy.revealBlinkTime = 0.0f;
            }
        }
    }
}

void Game::updateUndeadMode(float deltaTime) {
    if (!isUndeadMode() || !currentMap) return;

    updateSupplyDrops(deltaTime);
    if (undeadOrderFlash_ > 0.0f) {
        undeadOrderFlash_ = std::max(0.0f, undeadOrderFlash_ - deltaTime);
    }

    // A non-host peer receives enemy state from the host; only its own
    // supply drops and synced projectiles/hazards are simulated locally.
    if (!undeadIsHost()) {
        updateUndeadEffects(deltaTime);
        return;
    }

    updateUndeadReveals(deltaTime);
    updateUndeadEffects(deltaTime);
    if (undeadWaveIntroTimer_ > 0.0f) {
        undeadWaveIntroTimer_ = std::max(0.0f, undeadWaveIntroTimer_ - deltaTime);
    }

    // Occasional distant groan from a living undead keeps the horde audible.
    undeadGroanTimer_ -= deltaTime;
    if (undeadGroanTimer_ <= 0.0f) {
        undeadGroanTimer_ = 2.4f + random01() * 3.2f;
        int candidates = 0;
        for (int i = 0; i < MAX_ENEMIES; ++i)
            if (enemies[i].active && enemies[i].alive) ++candidates;
        if (candidates > 0) {
            int pick = std::rand() % candidates;
            for (int i = 0; i < MAX_ENEMIES; ++i) {
                if (!enemies[i].active || !enemies[i].alive) continue;
                if (pick-- != 0) continue;
                const undead::Kind kind = enemies[i].undeadKind;
                playSoundEffect(undeadVoiceSound(kind),
                                glm::vec3(enemies[i].x, enemies[i].y + 1.0f,
                                          enemies[i].z),
                                kind == undead::BOSS ? 0.55f : 0.44f,
                                0.90f + random01() * 0.16f);
                break;
            }
        }
    }

    if (isDead || matchOver_) {
        updateUndeadNetwork(deltaTime);
        return;
    }

    if (!undeadWaveActive_) {
        undeadIntermission_ = std::max(0.0f, undeadIntermission_ - deltaTime);
        if (undeadIntermission_ <= 0.0f) startUndeadWave();
        updateUndeadNetwork(deltaTime);
        return;
    }

    int activeBodies = 0;
    for (int i = 0; i < MAX_ENEMIES; ++i)
        if (enemies[i].active) ++activeBodies;

    undeadSpawnTimer_ = std::max(0.0f, undeadSpawnTimer_ - deltaTime);
    if (undeadSpawnsRemaining_ > 0 && undeadSpawnTimer_ <= 0.0f &&
        activeBodies < MAX_ENEMIES) {
        // Bosses and heavies arrive first so the wave ramps up around them.
        undead::Kind kind = undead::WALKER;
        for (int k = undead::KIND_COUNT - 1; k >= 0; --k) {
            if (undeadSpawnQueue_[k] <= 0) continue;
            kind = static_cast<undead::Kind>(k);
            --undeadSpawnQueue_[k];
            break;
        }
        spawnUndead(kind, pickUndeadSpawnPosition());
        --undeadSpawnsRemaining_;
        undeadSpawnTimer_ = kind == undead::BOSS ? 1.3f : 0.55f;
    }

    // Re-count after spawning: the last queued enemy may have arrived this
    // frame, so the wave is not clear until the live count really reaches 0.
    if (undeadSpawnsRemaining_ <= 0) {
        int aliveNow = 0;
        for (int i = 0; i < MAX_ENEMIES; ++i)
            if (enemies[i].active && enemies[i].alive) ++aliveNow;
        if (aliveNow == 0) {
            undeadWaveActive_ = false;
            const int bonus = undead::waveClearReward(undeadWave_);
            money_ = std::min(economy::kMaxMoney, money_ + bonus);
            playerHealth = std::min(playerMaxHealth, playerHealth + 20.0f);
            undeadIntermission_ = undead::intermissionSeconds();
            std::cout << "[Undead] Wave " << undeadWave_ << " cleared (+$"
                      << bonus << ")" << std::endl;
            playUiSound("round_end");
        }
    }
    updateUndeadNetwork(deltaTime);
}

// ---------------------------------------------------------------------------
// Co-op / network sync
// ---------------------------------------------------------------------------

bool Game::undeadNetworkActive() const {
    return isUndeadMode() && networkClient && networkClient->isConnected();
}

uint32_t Game::undeadHostId() const {
    if (!networkClient || !networkClient->isConnected()) return 0;
    uint32_t host = networkClient->getClientId();
    for (const RemotePlayer& remote : remotePlayers) {
        if (!remote.active || remote.id == 0) continue;
        if (remote.id < host) host = remote.id;
    }
    return host;
}

bool Game::undeadIsHost() const {
    if (!undeadNetworkActive()) return true;
    return undeadHostId() == networkClient->getClientId();
}

void Game::updateUndeadHuntTarget(const Enemy& enemy) {
    undeadTargetIsLocal_ = !isDead && !spectatorMode;
    undeadTargetAlive_ = undeadTargetIsLocal_;
    undeadTargetId_ = (networkClient && networkClient->isConnected())
                          ? networkClient->getClientId()
                          : 0;
    undeadTargetPos_ = playerPos;
    float bestDist = undeadTargetAlive_
                         ? horizontalDistance(glm::vec3(enemy.x, enemy.y, enemy.z),
                                              undeadTargetPos_)
                         : 1.0e30f;

    if (!networkClient || !networkClient->isConnected()) return;
    for (const RemotePlayer& remote : remotePlayers) {
        if (!remote.active || remote.isDead || remote.id == 0) continue;
        const float d = horizontalDistance(glm::vec3(enemy.x, enemy.y, enemy.z),
                                           remote.position);
        if (d < bestDist) {
            bestDist = d;
            undeadTargetIsLocal_ = false;
            undeadTargetAlive_ = true;
            undeadTargetId_ = remote.id;
            undeadTargetPos_ = remote.position;
        }
    }
}

void Game::damageUndeadHuntTarget(float damage, const glm::vec3& sourcePos,
                                  bool melee) {
    if (damage <= 0.0f || !undeadTargetAlive_) return;
    if (undeadTargetIsLocal_ || !networkClient || !networkClient->isConnected()) {
        damagePlayer(damage, ammo::FMJ, &sourcePos, nullptr, melee);
        return;
    }
    // Host reports melee/special damage against a peer to the server, which
    // applies it to the victim's authoritative health.
    if (undeadTargetId_ != 0) {
        const uint16_t packetDamage = static_cast<uint16_t>(
            std::min(65535.0f, std::max(1.0f, std::round(damage))));
        networkClient->sendPlayerDamage(undeadTargetId_, packetDamage, 5,
                                        static_cast<uint8_t>(ammo::FMJ));
        for (RemotePlayer& remote : remotePlayers) {
            if (remote.active && remote.id == undeadTargetId_) {
                remote.anim.damage = 1.0f;
                break;
            }
        }
    }
}

void Game::updateUndeadNetwork(float deltaTime) {
    if (!undeadNetworkActive() || !undeadIsHost()) return;
    undeadNetSendTimer_ -= deltaTime;
    if (undeadNetSendTimer_ <= 0.0f) {
        undeadNetSendTimer_ = 0.05f;
        sendUndeadNetworkSnapshot();
    }
}

void Game::sendUndeadNetworkSnapshot() {
    if (!networkClient || !networkClient->isConnected() || !isUndeadMode() ||
        !undeadIsHost()) {
        return;
    }

    UndeadStatePacket state{};
    state.hostId = networkClient->getClientId();
    state.wave = undeadWave_;
    state.spawnsRemaining = undeadSpawnsRemaining_;
    state.waveTotal = undeadWaveTotal_;
    state.waveKilled = undeadWaveKilled_;
    state.intermission = undeadIntermission_;
    state.spawnTimer = undeadSpawnTimer_;
    state.introTimer = undeadWaveIntroTimer_;
    state.seenKindsMask = undeadSeenKindsMask_;
    uint32_t introMask = 0;
    for (undead::Kind kind : undeadIntroKinds_) {
        const int index = static_cast<int>(kind);
        if (index >= 0 && index < undead::KIND_COUNT)
            introMask |= 1u << index;
    }
    state.introMask = introMask;
    state.waveActive = undeadWaveActive_ ? 1 : 0;

    uint8_t count = 0;
    for (int i = 0; i < MAX_ENEMIES && count < MAX_UNDEAD_NET_ENEMIES; ++i) {
        const Enemy& enemy = enemies[i];
        if (!enemy.active) continue;
        UndeadEnemyNetState& out = state.enemies[count++];
        out.slot = static_cast<uint8_t>(i);
        out.kind = static_cast<uint8_t>(enemy.undeadKind);
        out.alive = enemy.alive ? 1 : 0;
        out.flags = 1;   // active
        if (enemy.airborne) out.flags |= 2;
        if (enemy.thrownAirborne) out.flags |= 4;
        if (enemy.fuseTimer > 0.0f) out.flags |= 8;
        if (enemy.showBossBar) out.flags |= 16;
        out.x = enemy.x; out.y = enemy.y; out.z = enemy.z;
        out.yaw = enemy.yaw; out.pitch = enemy.pitch;
        out.health = enemy.health; out.maxHealth = enemy.maxHealth;
        out.walkPhase = enemy.anim.walkPhase;
        out.walkBlend = enemy.anim.walkBlend;
        out.death = enemy.anim.death;
        out.shoot = enemy.anim.shoot;
        out.damage = enemy.anim.damage;
        out.fuseTimer = enemy.fuseTimer;
        out.forcedRevealTimer = enemy.forcedRevealTimer;
        out.revealBlinkTime = enemy.revealBlinkTime;
        out.burnTime = enemy.burnTime;
        out.burnDps = enemy.burnDps;
        out.bossAnim = static_cast<uint8_t>(enemy.bossAnim);
        out.bossAnimTime = enemy.bossAnimTime;
        out.sizeScale = enemy.sizeScale;
    }
    state.enemyCount = count;
    networkClient->sendUndeadState(state);

    UndeadFxPacket fx{};
    fx.hostId = networkClient->getClientId();
    for (int i = 0; i < MAX_ENEMY_PROJECTILES &&
                    fx.projectileCount < MAX_UNDEAD_NET_PROJECTILES; ++i) {
        const EnemyProjectile& p = enemyProjectiles[i];
        if (!p.active) continue;
        UndeadProjectileNetState& out =
            fx.projectiles[fx.projectileCount++];
        out.x = p.position.x; out.y = p.position.y; out.z = p.position.z;
        out.vx = p.velocity.x; out.vy = p.velocity.y; out.vz = p.velocity.z;
        out.radius = p.radius;
        out.lifetime = p.lifetime;
        out.kind = static_cast<uint8_t>(p.kind);
    }
    for (int i = 0; i < MAX_UNDEAD_HAZARDS &&
                    fx.hazardCount < MAX_UNDEAD_NET_HAZARDS; ++i) {
        const UndeadHazard& h = undeadHazards[i];
        if (!h.active) continue;
        UndeadHazardNetState& out = fx.hazards[fx.hazardCount++];
        out.x = h.position.x; out.y = h.position.y; out.z = h.position.z;
        out.radius = h.radius;
        out.remaining = h.remaining;
        out.dps = h.dps;
    }
    networkClient->sendUndeadFx(fx);
}

void Game::applyUndeadNetworkState(const UndeadStatePacket& packet) {
    if (!isUndeadMode()) return;
    const int previousWave = undeadWave_;
    const bool wasActive = undeadWaveActive_;
    const bool waveChanged = packet.wave != previousWave;

    undeadWave_ = std::max(0, packet.wave);
    undeadSpawnsRemaining_ = std::max(0, packet.spawnsRemaining);
    undeadWaveTotal_ = std::max(0, packet.waveTotal);
    undeadWaveKilled_ = std::max(0, packet.waveKilled);
    undeadIntermission_ = std::max(0.0f, packet.intermission);
    undeadSpawnTimer_ = std::max(0.0f, packet.spawnTimer);
    undeadWaveIntroTimer_ = std::max(0.0f, packet.introTimer);
    undeadSeenKindsMask_ = packet.seenKindsMask;
    undeadWaveActive_ = packet.waveActive != 0;

    if (waveChanged || undeadIntroKinds_.empty()) {
        undeadIntroKinds_.clear();
        for (int k = 0; k < undead::KIND_COUNT; ++k) {
            if (packet.introMask & (1u << k))
                undeadIntroKinds_.push_back(static_cast<undead::Kind>(k));
        }
    }

    // Keep local burn timers for the same enemy kind; everything else follows
    // the host snapshot exactly.
    float preservedBurnTime[MAX_ENEMIES] = {};
    float preservedBurnDps[MAX_ENEMIES] = {};
    int preservedKind[MAX_ENEMIES];
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        preservedKind[i] = enemies[i].active
                               ? static_cast<int>(enemies[i].undeadKind)
                               : -1;
        preservedBurnTime[i] = enemies[i].burnTime;
        preservedBurnDps[i] = enemies[i].burnDps;
        enemies[i].active = false;
        enemies[i].alive = false;
        enemies[i].undeadActor = false;
        enemies[i].navPath.clear();
        enemies[i].navIndex = 0;
    }
    activeEnemies = 0;

    const int count = std::min<int>(packet.enemyCount, MAX_ENEMIES);
    for (int i = 0; i < count; ++i) {
        const UndeadEnemyNetState& in = packet.enemies[i];
        if (in.slot >= MAX_ENEMIES || (in.flags & 1u) == 0u) continue;
        Enemy& enemy = enemies[in.slot];
        enemy.undeadActor = true;
        enemy.undeadKind = undead::validKind(in.kind)
                               ? static_cast<undead::Kind>(in.kind)
                               : undead::WALKER;
        enemy.active = true;
        enemy.alive = in.alive != 0;
        enemy.x = in.x; enemy.y = in.y; enemy.z = in.z;
        enemy.yaw = in.yaw; enemy.pitch = in.pitch;
        enemy.maxHealth = std::max(1.0f, in.maxHealth);
        enemy.health = in.health;
        enemy.sizeScale = std::clamp(in.sizeScale > 0.0f ? in.sizeScale : 1.0f,
                                     0.25f, 3.0f);
        enemy.anim = humanoid::Anim{};
        enemy.anim.walkPhase = in.walkPhase;
        enemy.anim.walkBlend = in.walkBlend;
        enemy.anim.death = in.death;
        enemy.anim.shoot = in.shoot;
        enemy.anim.damage = in.damage;
        enemy.fuseTimer = in.fuseTimer;
        enemy.forcedRevealTimer = in.forcedRevealTimer;
        enemy.revealBlinkTime = in.revealBlinkTime;
        enemy.revealAnchor = glm::vec3(in.x, in.y, in.z);
        enemy.revealStationaryTime = 0.0f;
        enemy.airborne = (in.flags & 2u) != 0u;
        enemy.thrownAirborne = (in.flags & 4u) != 0u;
        enemy.showBossBar = (in.flags & 16u) != 0u;
        enemy.deathTimer = enemy.alive ? 0.0f : 2.8f;
        enemy.burnTime = in.burnTime;
        enemy.burnDps = in.burnDps;
        enemy.bossAnim = static_cast<int>(in.bossAnim) <
                                 static_cast<int>(undead::BossAnim::Count)
                             ? static_cast<undead::BossAnim>(in.bossAnim)
                             : undead::BossAnim::Idle;
        enemy.bossAnimTime = in.bossAnimTime;
        if (preservedKind[in.slot] == static_cast<int>(enemy.undeadKind) &&
            preservedBurnTime[in.slot] > enemy.burnTime) {
            enemy.burnTime = preservedBurnTime[in.slot];
            enemy.burnDps = preservedBurnDps[in.slot];
        }
        ++activeEnemies;
    }

    if (wasActive && !undeadWaveActive_ && !waveChanged && undeadWave_ > 0) {
        // Peer-side wave-clear reward mirrors the host's local award.
        const int bonus = undead::waveClearReward(undeadWave_);
        money_ = std::min(economy::kMaxMoney, money_ + bonus);
        playerHealth = std::min(playerMaxHealth, playerHealth + 20.0f);
        playUiSound("round_end");
    }
    if (waveChanged && undeadWaveActive_) {
        undeadWaveIntroTimer_ = std::max(undeadWaveIntroTimer_, 0.0f);
        playUiSound("round_start");
    }
}

void Game::applyUndeadNetworkAction(const UndeadActionPacket& packet) {
    if (!isUndeadMode() || !undeadIsHost()) return;
    if (packet.action != UNDEAD_ACTION_DAMAGE) return;
    if (packet.slot >= MAX_ENEMIES) return;
    Enemy& enemy = enemies[packet.slot];
    if (!enemy.active || !enemy.alive) return;
    const float damage = glm::clamp(packet.damage, 0.0f, 5000.0f);
    if (damage <= 0.0f) return;
    undeadApplyingRemoteDamage_ = true;
    applyEnemyDamage(enemy, damage);
    undeadApplyingRemoteDamage_ = false;
}

void Game::applyUndeadNetworkFx(const UndeadFxPacket& packet) {
    if (!isUndeadMode()) return;
    for (EnemyProjectile& p : enemyProjectiles) p = EnemyProjectile{};
    for (UndeadHazard& h : undeadHazards) h = UndeadHazard{};

    const int projectiles = std::min<int>(packet.projectileCount,
                                           MAX_ENEMY_PROJECTILES);
    for (int i = 0; i < projectiles; ++i) {
        const UndeadProjectileNetState& in = packet.projectiles[i];
        EnemyProjectile& p = enemyProjectiles[i];
        p.active = true;
        p.position = glm::vec3(in.x, in.y, in.z);
        p.velocity = glm::vec3(in.vx, in.vy, in.vz);
        p.radius = in.radius;
        p.lifetime = in.lifetime;
        p.kind = in.kind;
        p.color = in.kind == 0 ? glm::vec3(0.55f, 0.90f, 0.22f)
                               : glm::vec3(1.0f, 0.82f, 0.45f);
    }
    const int hazards = std::min<int>(packet.hazardCount, MAX_UNDEAD_HAZARDS);
    for (int i = 0; i < hazards; ++i) {
        const UndeadHazardNetState& in = packet.hazards[i];
        UndeadHazard& h = undeadHazards[i];
        h.active = true;
        h.position = glm::vec3(in.x, in.y, in.z);
        h.radius = in.radius;
        h.remaining = in.remaining;
        h.dps = in.dps;
        h.tickTimer = 0.0f;
    }
}

// ---------------------------------------------------------------------------
// Undead AI
// ---------------------------------------------------------------------------

void Game::ensureUndeadNavigation() {
    if (!isUndeadMode() || !currentMap) return;
    if (undeadNav_ && undeadNav_->map == currentMap && undeadNav_->ready) return;
    buildUndeadNavigation();
}

void Game::buildUndeadNavigation() {
    undeadNav_ = std::make_unique<UndeadNav>();
    UndeadNav& nav = *undeadNav_;
    nav.map = currentMap;
    if (!currentMap) return;

    const glm::vec3 dims = currentMap->getDimensions();
    const float cell = kUndeadNavCell;
    nav.cellSize = cell;
    nav.cellsX = std::max(1, static_cast<int>(std::ceil(dims.x / cell)));
    nav.cellsZ = std::max(1, static_cast<int>(std::ceil(dims.z / cell)));
    nav.origin = glm::vec3(-dims.x * 0.5f, 0.0f, -dims.z * 0.5f);
    const int cellCount = nav.cellsX * nav.cellsZ;
    nav.cellNodes.assign(static_cast<size_t>(cellCount), {});
    if (dims.x <= 0.0f || dims.z <= 0.0f) {
        nav.ready = true;
        return;
    }

    auto cellIndex = [&](int cx, int cz) { return cz * nav.cellsX + cx; };
    std::vector<std::vector<float>> candidates(static_cast<size_t>(cellCount));

    // Collect candidate surface heights from every solid block whose world
    // bounds cover a cell. The actual height is then resolved with the map's
    // oriented raycast, so yawed and pitched blocks produce their real surface
    // instead of a conservative AABB.
    for (const MapBlock& block : currentMap->getCollisionBlocks()) {
        if (!block.solid) continue;
        glm::vec3 bmn, bmx;
        block.worldBounds(bmn, bmx);

        const int x0 = std::max(0, static_cast<int>(std::ceil(
            (bmn.x - nav.origin.x) / cell - 0.5f)));
        const int x1 = std::min(nav.cellsX - 1, static_cast<int>(std::floor(
            (bmx.x - nav.origin.x) / cell - 0.5f)));
        const int z0 = std::max(0, static_cast<int>(std::ceil(
            (bmn.z - nav.origin.z) / cell - 0.5f)));
        const int z1 = std::min(nav.cellsZ - 1, static_cast<int>(std::floor(
            (bmx.z - nav.origin.z) / cell - 0.5f)));
        if (x0 > x1 || z0 > z1) continue;

        const float top = bmx.y + 0.15f;
        for (int cz = z0; cz <= z1; ++cz) {
            for (int cx = x0; cx <= x1; ++cx) {
                candidates[static_cast<size_t>(cellIndex(cx, cz))].push_back(top);
            }
        }
    }

    for (int cz = 0; cz < nav.cellsZ; ++cz) {
        for (int cx = 0; cx < nav.cellsX; ++cx) {
            const int ci = cellIndex(cx, cz);
            std::vector<float>& heights = candidates[static_cast<size_t>(ci)];
            if (heights.empty()) continue;
            std::sort(heights.begin(), heights.end(), std::greater<float>());

            const float x = nav.origin.x + (static_cast<float>(cx) + 0.5f) * cell;
            const float z = nav.origin.z + (static_cast<float>(cz) + 0.5f) * cell;
            for (float candidate : heights) {
                const Map::GroundHit hit = currentMap->groundSurfaceAt(
                    x, z, candidate, 2.6f);
                if (!hit.hit) continue;
                if (hit.normal.y < kMaxWalkableSlopeCos) continue;

                // Resolve support over the whole body footprint: this also
                // puts the feet on the high side of a ramp so the collision
                // box clears the sloped surface.
                float support = hit.height;
                glm::vec3 supportNormal = hit.normal;
                const glm::vec3 smn(x - kUndeadNavHalf, hit.height, z - kUndeadNavHalf);
                const glm::vec3 smx(x + kUndeadNavHalf,
                                    hit.height + kUndeadNavHeight,
                                    z + kUndeadNavHalf);
                if (!groundSurfaceUnderBox(smn, smx, 0.55f, 0.55f,
                                           support, supportNormal)) {
                    continue;
                }
                if (!isWalkableSlope(supportNormal)) continue;
                if (std::abs(support - hit.height) > 0.65f) continue;

                // A body must fit standing at this node.
                if (undeadBoxBlocked(*currentMap, x, support + 0.02f, z,
                                     kUndeadNavHalf, kUndeadNavHeight)) {
                    continue;
                }

                bool duplicate = false;
                for (int existing : nav.cellNodes[static_cast<size_t>(ci)]) {
                    if (std::abs(nav.nodes[static_cast<size_t>(existing)].feet.y -
                                 support) < 0.08f) {
                        duplicate = true;
                        break;
                    }
                }
                if (duplicate) continue;

                UndeadNavNode node;
                node.feet = glm::vec3(x, support, z);
                const int index = static_cast<int>(nav.nodes.size());
                nav.nodes.push_back(std::move(node));
                nav.cellNodes[static_cast<size_t>(ci)].push_back(index);
            }
        }
    }

    // Link 8-neighbour cells when the body can traverse the segment and the
    // height change is a walkable step / drop.
    for (size_t i = 0; i < nav.nodes.size(); ++i) {
        UndeadNavNode& node = nav.nodes[i];
        const int cx = glm::clamp(static_cast<int>(
            std::floor((node.feet.x - nav.origin.x) / cell)), 0, nav.cellsX - 1);
        const int cz = glm::clamp(static_cast<int>(
            std::floor((node.feet.z - nav.origin.z) / cell)), 0, nav.cellsZ - 1);

        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dz == 0) continue;
                const int nx = cx + dx;
                const int nz = cz + dz;
                if (nx < 0 || nx >= nav.cellsX || nz < 0 || nz >= nav.cellsZ) continue;
                for (int otherIndex : nav.cellNodes[static_cast<size_t>(cellIndex(nx, nz))]) {
                    if (otherIndex == static_cast<int>(i)) continue;
                    const UndeadNavNode& other =
                        nav.nodes[static_cast<size_t>(otherIndex)];
                    const float dy = other.feet.y - node.feet.y;
                    if (dy > kStepHeight + 0.02f || dy < -kUndeadNavDrop) continue;

                    // Sweep the body along the segment at the higher endpoint
                    // height. Exact oriented-box collision routes paths around
                    // rotated blocks and rejects wall corners.
                    const glm::vec3 delta = other.feet - node.feet;
                    const float horizontal = std::sqrt(delta.x * delta.x +
                                                       delta.z * delta.z);
                    const float sampleY = std::max(node.feet.y, other.feet.y);
                    const int samples = std::max(
                        2, static_cast<int>(std::ceil(horizontal / 0.30f)));
                    bool blocked = false;
                    for (int stepIndex = 1; stepIndex < samples; ++stepIndex) {
                        const float t = static_cast<float>(stepIndex) /
                                        static_cast<float>(samples);
                        const glm::vec3 p = node.feet + delta * t;
                        if (undeadBoxBlocked(*currentMap, p.x, sampleY, p.z,
                                             kUndeadNavHalf, kUndeadNavHeight)) {
                            blocked = true;
                            break;
                        }
                    }
                    if (blocked) continue;
                    node.neighbors.push_back(otherIndex);
                }
            }
        }
    }

    // Undirected connected components (for spawn / recovery filtering).
    const size_t nodeCount = nav.nodes.size();
    std::vector<int> parent(nodeCount);
    std::iota(parent.begin(), parent.end(), 0);
    auto findRoot = [&](int value) {
        int root = value;
        while (parent[static_cast<size_t>(root)] != root)
            root = parent[static_cast<size_t>(root)];
        while (parent[static_cast<size_t>(value)] != value) {
            const int next = parent[static_cast<size_t>(value)];
            parent[static_cast<size_t>(value)] = root;
            value = next;
        }
        return root;
    };
    auto unite = [&](int a, int b) {
        const int ra = findRoot(a);
        const int rb = findRoot(b);
        if (ra != rb) parent[static_cast<size_t>(rb)] = ra;
    };
    for (size_t i = 0; i < nodeCount; ++i) {
        for (int other : nav.nodes[i].neighbors) {
            if (other >= 0 && static_cast<size_t>(other) < nodeCount)
                unite(static_cast<int>(i), other);
        }
    }
    for (size_t i = 0; i < nodeCount; ++i) {
        nav.nodes[i].component = findRoot(static_cast<int>(i));
    }

    nav.ready = true;
    std::size_t links = 0;
    for (const UndeadNavNode& node : nav.nodes) links += node.neighbors.size();
    std::cout << "[Undead] nav: " << nav.nodes.size() << " nodes, "
              << links << " links, " << nodeCount << " levels" << std::endl;
}

int Game::nearestUndeadNavNode(const glm::vec3& position, float maxHorizontal,
                               float maxVertical) const {
    if (!undeadNav_ || !undeadNav_->ready) return -1;
    const UndeadNav& nav = *undeadNav_;
    if (nav.cellsX <= 0 || nav.cellsZ <= 0) return -1;
    const int cx = static_cast<int>(std::floor(
        (position.x - nav.origin.x) / nav.cellSize));
    const int cz = static_cast<int>(std::floor(
        (position.z - nav.origin.z) / nav.cellSize));

    int best = -1;
    float bestScore = std::numeric_limits<float>::max();
    constexpr int kSearchRadius = 2;
    for (int dz = -kSearchRadius; dz <= kSearchRadius; ++dz) {
        for (int dx = -kSearchRadius; dx <= kSearchRadius; ++dx) {
            const int nx = cx + dx;
            const int nz = cz + dz;
            if (nx < 0 || nx >= nav.cellsX || nz < 0 || nz >= nav.cellsZ) continue;
            const size_t cell = static_cast<size_t>(nz * nav.cellsX + nx);
            for (int index : nav.cellNodes[cell]) {
                const UndeadNavNode& node = nav.nodes[static_cast<size_t>(index)];
                const float hx = node.feet.x - position.x;
                const float hz = node.feet.z - position.z;
                const float horizontal = std::sqrt(hx * hx + hz * hz);
                if (horizontal > maxHorizontal) continue;
                const float vertical = std::abs(node.feet.y - position.y);
                if (vertical > maxVertical) continue;
                const float score = horizontal + vertical * 0.75f;
                if (score < bestScore) {
                    bestScore = score;
                    best = index;
                }
            }
        }
    }
    return best;
}

bool Game::findUndeadPath(const glm::vec3& from, const glm::vec3& to,
                          std::vector<glm::vec3>& outPath) const {
    outPath.clear();
    ++undeadPathSearches_;
    if (!undeadNav_ || !undeadNav_->ready) return false;
    const UndeadNav& nav = *undeadNav_;
    const int start = nearestUndeadNavNode(from);
    const int goal = nearestUndeadNavNode(to);
    if (start < 0 || goal < 0) return false;
    if (start == goal) {
        outPath.push_back(nav.nodes[static_cast<size_t>(goal)].feet);
        return true;
    }
    // Different connected walkable areas can never produce a route. Returning
    // before allocating/expanding the A* buffers keeps unreachable players
    // essentially free for every enemy.
    if (nav.nodes[static_cast<size_t>(start)].component !=
        nav.nodes[static_cast<size_t>(goal)].component) {
        return false;
    }

    const size_t count = nav.nodes.size();
    std::vector<float> gScore(count, std::numeric_limits<float>::max());
    std::vector<int> cameFrom(count, -1);
    std::vector<uint8_t> closed(count, 0);
    using QueueItem = std::pair<float, int>;
    std::priority_queue<QueueItem, std::vector<QueueItem>, std::greater<QueueItem>> open;

    gScore[static_cast<size_t>(start)] = 0.0f;
    open.push({glm::length(nav.nodes[static_cast<size_t>(start)].feet -
                           nav.nodes[static_cast<size_t>(goal)].feet), start});

    while (!open.empty()) {
        const QueueItem item = open.top();
        open.pop();
        const int current = item.second;
        if (closed[static_cast<size_t>(current)]) continue;
        closed[static_cast<size_t>(current)] = 1;
        if (current == goal) break;

        const UndeadNavNode& node = nav.nodes[static_cast<size_t>(current)];
        for (int next : node.neighbors) {
            if (closed[static_cast<size_t>(next)]) continue;
            const float stepCost = glm::length(
                nav.nodes[static_cast<size_t>(next)].feet - node.feet);
            const float tentative =
                gScore[static_cast<size_t>(current)] + stepCost;
            if (tentative < gScore[static_cast<size_t>(next)]) {
                gScore[static_cast<size_t>(next)] = tentative;
                cameFrom[static_cast<size_t>(next)] = current;
                const float heuristic = glm::length(
                    nav.nodes[static_cast<size_t>(next)].feet -
                    nav.nodes[static_cast<size_t>(goal)].feet);
                open.push({tentative + heuristic, next});
            }
        }
    }

    if (cameFrom[static_cast<size_t>(goal)] < 0) return false;
    std::vector<int> reversePath;
    for (int at = goal; at >= 0; at = cameFrom[static_cast<size_t>(at)]) {
        reversePath.push_back(at);
        if (at == start) break;
    }
    if (reversePath.empty() || reversePath.back() != start) return false;
    std::reverse(reversePath.begin(), reversePath.end());
    for (size_t i = 1; i < reversePath.size(); ++i) {
        outPath.push_back(nav.nodes[static_cast<size_t>(reversePath[i])].feet);
    }
    if (outPath.empty()) outPath.push_back(nav.nodes[static_cast<size_t>(goal)].feet);
    return true;
}

bool Game::undeadSameAreaAsPlayer(const glm::vec3& feet) const {
    if (!undeadNav_ || !undeadNav_->ready || undeadNav_->nodes.empty()) return true;
    const int node = nearestUndeadNavNode(feet, 2.5f, 2.5f);
    if (node < 0) return false;
    const int playerNode = nearestUndeadNavNode(playerPos, 2.5f, 2.5f);
    if (playerNode < 0) return true;
    return undeadNav_->nodes[static_cast<size_t>(node)].component ==
           undeadNav_->nodes[static_cast<size_t>(playerNode)].component;
}

void Game::moveUndeadBody(Enemy& enemy, const glm::vec3& step, float deltaTime) {
    const undead::Def& def = undead::def(enemy.undeadKind);
    const float bodyScale = def.scale * std::max(0.25f, enemy.sizeScale);
    const float half = 0.32f * bodyScale;
    const float height = 1.72f * bodyScale;
    glm::vec3 feet(enemy.x, enemy.y, enemy.z);

    if (!currentMap) {
        enemy.x += step.x;
        enemy.z += step.z;
        return;
    }

    auto collisionFree = [&](const glm::vec3& f) {
        return !undeadBoxBlocked(*currentMap, f.x, f.y, f.z, half, height);
    };

    // Split long frame steps so a body cannot tunnel through a thin block.
    const int subSteps = glm::clamp(
        static_cast<int>(std::ceil(std::max(std::abs(step.x), std::abs(step.z)) / 0.20f)),
        1, 8);
    const glm::vec3 subStep(step.x / static_cast<float>(subSteps), 0.0f,
                            step.z / static_cast<float>(subSteps));

    for (int sub = 0; sub < subSteps; ++sub) {
        auto tryAxis = [&](int axis, float delta) {
            if (delta == 0.0f) return;
            glm::vec3 candidate = feet;
            candidate[axis] += delta;
            if (collisionFree(candidate)) {
                feet = candidate;
                return;
            }

            // Step up onto stairs / kerbs and pitched ramps: ask the map for
            // the real oriented surface under the moved footprint.
            const glm::vec3 smn(candidate.x - half, feet.y, candidate.z - half);
            const glm::vec3 smx(candidate.x + half, feet.y + height,
                                candidate.z + half);
            float support = 0.0f;
            glm::vec3 normal(0.0f, 1.0f, 0.0f);
            if (!groundSurfaceUnderBox(smn, smx, 0.02f, kStepHeight,
                                       support, normal)) {
                return;
            }
            if (!isWalkableSlope(normal)) return;
            if (support > feet.y + kStepHeight + 0.02f) return;
            const float lift = std::max(0.0f, support - feet.y) + 0.01f;
            glm::vec3 raised = candidate;
            raised.y += lift;
            if (collisionFree(raised)) feet = raised;
        };

        tryAxis(0, subStep.x);
        tryAxis(2, subStep.z);

        // Follow the real surface under the body: small drops follow ramps /
        // descending stairs; larger drops start a gravity fall.
        const glm::vec3 gmn(feet.x - half, feet.y, feet.z - half);
        const glm::vec3 gmx(feet.x + half, feet.y + height, feet.z + half);
        float support = 0.0f;
        glm::vec3 normal(0.0f, 1.0f, 0.0f);
        bool grounded = groundSurfaceUnderBox(gmn, gmx, 0.70f, 0.20f,
                                               support, normal) &&
                        isWalkableSlope(normal);
        if (grounded) {
            feet.y = support + 0.002f;
            enemy.verticalVelocity = 0.0f;
        } else {
            const float oldY = feet.y;
            enemy.verticalVelocity -= 9.8f * deltaTime;
            feet.y += enemy.verticalVelocity * deltaTime;
            // Sweep the fall: do not tunnel through a floor below.
            if (enemy.verticalVelocity < 0.0f) {
                const glm::vec3 fmn(feet.x - half, feet.y, feet.z - half);
                const glm::vec3 fmx(feet.x + half, std::max(oldY, feet.y) + height,
                                    feet.z + half);
                float land = 0.0f;
                glm::vec3 landNormal(0.0f, 1.0f, 0.0f);
                if (groundSurfaceUnderBox(fmn, fmx, oldY - feet.y + 0.05f, 0.0f,
                                          land, landNormal) &&
                    isWalkableSlope(landNormal)) {
                    feet.y = land + 0.002f;
                    enemy.verticalVelocity = 0.0f;
                }
            }
        }

        const glm::vec3 halfDims = currentMap->getDimensions() * 0.5f;
        feet.x = glm::clamp(feet.x, -halfDims.x + half + 0.02f,
                            halfDims.x - half - 0.02f);
        feet.z = glm::clamp(feet.z, -halfDims.z + half + 0.02f,
                            halfDims.z - half - 0.02f);
    }

    enemy.x = feet.x;
    enemy.y = feet.y;
    enemy.z = feet.z;

    if (enemy.y < -25.0f) {
        enemy.active = false;
        enemy.alive = false;
        if (activeEnemies > 0) --activeEnemies;
    }
}

float Game::undeadIncomingDamageScale(const Enemy& enemy,
                                      UndeadDamageSource source,
                                      const glm::vec3& incomingDir,
                                      bool headshot,
                                      const glm::vec3* hitPoint,
                                      ammo::Type ammoType) {
    if (!isUndeadMode() && !enemy.undeadActor) return 1.0f;
    const undead::Kind kind = undead::validKind(static_cast<int>(enemy.undeadKind))
                                  ? enemy.undeadKind
                                  : undead::WALKER;
    if (kind == undead::SHIELDER &&
        source != UNDEAD_DMG_EXPLOSION && source != UNDEAD_DMG_FIRE &&
        source != UNDEAD_DMG_OTHER) {
        // The shield only covers its plate: the top (head/shoulders) and the
        // part underneath (legs/feet) are always hittable.
        const float scale = undead::def(kind).scale;
        if (hitPoint) {
            const float localY = hitPoint->y - enemy.y;
            const float shieldBottom = 0.36f * scale;
            const float shieldTop = 1.74f * scale;
            if (localY < shieldBottom || localY > shieldTop) return 1.0f;
        }
        // Headshots are above the shield plate.
        if (source == UNDEAD_DMG_BULLET && headshot) return 1.0f;

        glm::vec3 dir(incomingDir.x, 0.0f, incomingDir.z);
        const float len = glm::length(dir);
        if (len > 0.001f) {
            dir /= len;
            const float yawRad = glm::radians(enemy.yaw);
            const glm::vec3 forward(std::cos(yawRad), 0.0f, std::sin(yawRad));
            if (glm::dot(dir, forward) >= -0.35f) return 1.0f;   // flank/rear

            // Front plate: every Shielder has the bulletproof window (15
            // normal shots, or 1 AP-style round to break it). Until broken the
            // shield absorbs the hit.
            if (source == UNDEAD_DMG_BULLET) {
                if (enemy.shieldWindowHits > 0) {
                    Enemy& mutableEnemy = const_cast<Enemy&>(enemy);
                    if (weapon_defs::breaksShieldWindow(static_cast<int>(ammoType))) {
                        mutableEnemy.shieldWindowHits = 0;
                    } else {
                        --mutableEnemy.shieldWindowHits;
                    }
                    playSoundEffect("undead_shielder_clang",
                                    glm::vec3(enemy.x, enemy.y + 1.0f, enemy.z),
                                    0.58f, 0.94f + random01() * 0.12f);
                    return 0.0f;
                }
                return 1.0f;
            }
            playSoundEffect("undead_shielder_clang",
                            glm::vec3(enemy.x, enemy.y + 1.0f, enemy.z),
                            0.50f, 0.90f + random01() * 0.12f);
            return 0.0f;   // front melee is stopped by the shield plate
        }
    }
    if (kind == undead::WRAITH && source == UNDEAD_DMG_BULLET) {
        const bool revealed = opThermal_ || enemy.revealBlinkTime >= 0.0f ||
                              enemy.forcedRevealTimer > 0.0f;
        const bool burning = enemy.burnTime > 0.0f || enemy.burnDps > 0.0f ||
                             enemy.exposedTimer > 0.0f;
        if (!revealed && !burning) return 0.25f;
    }
    return 1.0f;
}

void Game::spawnEnemyProjectile(const glm::vec3& from, const glm::vec3& velocity,
                                float damage, int kind, const glm::vec3& color) {
    for (int i = 0; i < MAX_ENEMY_PROJECTILES; ++i) {
        if (enemyProjectiles[i].active) continue;
        EnemyProjectile& p = enemyProjectiles[i];
        p.active = true;
        p.position = from;
        p.velocity = velocity;
        p.damage = damage;
        p.radius = kind == 0 ? 0.22f : 0.35f;
        p.lifetime = 4.0f;
        p.kind = kind;
        p.color = color;
        return;
    }
}

void Game::spawnUndeadGasCloud(const glm::vec3& position, float radius,
                               float duration, float dps) {
    for (int i = 0; i < MAX_UNDEAD_HAZARDS; ++i) {
        if (undeadHazards[i].active) continue;
        UndeadHazard& h = undeadHazards[i];
        h.active = true;
        h.position = position;
        h.radius = radius;
        h.remaining = duration;
        h.tickTimer = 0.0f;
        h.dps = dps;
        return;
    }
}

void Game::detonateUndeadBlast(const Enemy& source, float radius, float damage,
                               bool hurtUndead) {
    const undead::Kind kind = undead::validKind(static_cast<int>(source.undeadKind))
                                  ? source.undeadKind
                                  : undead::WALKER;
    const undead::Def& def = undead::def(kind);
    const glm::vec3 pos(source.x, source.y + 0.55f * def.scale, source.z);
    const float enraged = undeadEnragedByHowler(source) ? 1.25f : 1.0f;

    playSoundEffect("explosion", pos, 1.0f);
    for (int i = 0; i < MAX_EXPLOSIONS; ++i) {
        if (explosions[i].active) continue;
        explosions[i].position = pos;
        explosions[i].scale = 0.4f;
        explosions[i].maxScale = std::max(2.0f, radius);
        explosions[i].lifetime = 0.45f;
        explosions[i].active = true;
        explosions[i].color = glm::vec3(1.0f, 0.45f, 0.12f);
        break;
    }

    if (!isDead && !spectatorMode &&
        distanceToStanceBody(pos, playerPos, camera.Yaw,
                             static_cast<uint8_t>(stance_)) < radius) {
        damagePlayer(damage * enraged, ammo::FMJ, &pos, nullptr, false, false);
    }
    if (networkClient && networkClient->isConnected() && undeadIsHost()) {
        for (const RemotePlayer& remote : remotePlayers) {
            if (!remote.active || remote.isDead) continue;
            const float d = distanceToStanceBody(pos, remote.position,
                                                 remote.yaw, remote.stance);
            if (d < radius) {
                const uint16_t packetDamage = static_cast<uint16_t>(
                    std::min(65535.0f, std::max(1.0f,
                        std::round(damage * enraged))));
                networkClient->sendPlayerDamage(remote.id, packetDamage, 5,
                                                static_cast<uint8_t>(ammo::FMJ));
            }
        }
    }

    if (hurtUndead) {
        const float enemyDamage = damage * 0.5f;
        for (int j = 0; j < MAX_ENEMIES; ++j) {
            Enemy& other = enemies[j];
            if (&other == &source || !other.active || !other.alive) continue;
            const undead::Kind otherKind =
                undead::validKind(static_cast<int>(other.undeadKind))
                    ? other.undeadKind
                    : undead::WALKER;
            const float scale = undead::def(otherKind).scale;
            const float d = distanceToBody(pos,
                                           glm::vec3(other.x, other.y, other.z),
                                           bodyHeight * scale);
            if (d >= radius) continue;
            const float mult = undeadIncomingDamageScale(
                other, UNDEAD_DMG_EXPLOSION, glm::vec3(0.0f));
            applyEnemyDamage(other, enemyDamage * mult);
        }
    }
}

bool Game::undeadEnragedByHowler(const Enemy& enemy) const {
    if (!isUndeadMode()) return false;
    for (int j = 0; j < MAX_ENEMIES; ++j) {
        const Enemy& other = enemies[j];
        if (&other == &enemy || !other.active || !other.alive) continue;
        if (other.undeadKind != undead::HOWLER) continue;
        const float dx = other.x - enemy.x;
        const float dz = other.z - enemy.z;
        if (dx * dx + dz * dz <= 8.0f * 8.0f &&
            std::abs(other.y - enemy.y) < 3.0f) {
            return true;
        }
    }
    return false;
}

void Game::launchCrawlerLeap(Enemy& enemy) {
    const glm::vec3 start(enemy.x, enemy.y, enemy.z);
    glm::vec3 delta = undeadTargetPos_ - start;
    delta.y = 0.0f;
    const float horizontal = glm::length(delta);
    if (horizontal < 0.01f) return;
    const glm::vec3 dir = delta / horizontal;
    const float range = std::min(horizontal, undead::kCrawlerLeapRange);
    glm::vec3 landing = start + dir * range;
    landing.y = undeadTargetPos_.y;
    playSoundEffect("undead_crawler_leap",
                    start + glm::vec3(0.0f, 0.5f, 0.0f), 0.78f,
                    0.95f + random01() * 0.10f);
    // Do not launch beyond the map floor when the player is below a ledge.
    if (currentMap) {
        float floorY = landing.y;
        if (currentMap->getFloorBelow(glm::vec3(landing.x, landing.y + 1.0f,
                                               landing.z), 0.25f, 12.0f, floorY)) {
            landing.y = floorY + 0.02f;
        }
    }
    // Slower, higher arc than a straight walk so the pounce reads clearly.
    const float flight = glm::clamp(range / 9.0f, 0.45f, 1.05f);
    constexpr float kGravity = 15.0f;
    glm::vec3 vel = (landing - start) / flight;
    vel.y = (landing.y - start.y + 0.5f * kGravity * flight * flight) / flight;
    enemy.airborne = true;
    enemy.thrownAirborne = false;
    enemy.airHitUsed = false;
    enemy.airTime = 0.0f;
    enemy.airVelocity = vel;
    enemy.verticalVelocity = 0.0f;
    enemy.navPath.clear();
    enemy.navIndex = 0;
    enemy.anim.shoot = 1.0f;
}

void Game::launchThrownUndead(int throwerIndex, int targetIndex) {
    if (throwerIndex < 0 || throwerIndex >= MAX_ENEMIES ||
        targetIndex < 0 || targetIndex >= MAX_ENEMIES ||
        throwerIndex == targetIndex) return;
    Enemy& target = enemies[targetIndex];
    const undead::Kind targetKind =
        undead::validKind(static_cast<int>(target.undeadKind))
            ? target.undeadKind
            : undead::WALKER;
    if (!undead::throwableByThrower(targetKind)) return;

    const glm::vec3 start(target.x, target.y, target.z);
    glm::vec3 delta = undeadTargetPos_ - start;
    delta.y = 0.0f;
    const float horizontal = glm::length(delta);
    if (horizontal < 0.01f) return;
    const glm::vec3 dir = delta / horizontal;
    const float range = std::min(horizontal, undead::kThrowerThrowRange);
    glm::vec3 landing = start + dir * range;
    float landingY = start.y;
    if (range >= horizontal - 0.01f) {
        landingY = undeadTargetPos_.y;
    } else if (currentMap) {
        float floorY = start.y;
        if (currentMap->getFloorBelow(glm::vec3(landing.x, start.y + 2.0f,
                                               landing.z), 0.25f, 10.0f, floorY)) {
            landingY = floorY + 0.02f;
        }
    }
    landing.y = landingY;
    const float flight = glm::clamp(range / 18.0f, 0.45f, 1.80f);
    constexpr float kGravity = 15.0f;
    glm::vec3 vel = (landing - start) / flight;
    vel.y = (landingY - start.y + 0.5f * kGravity * flight * flight) / flight;

    target.airborne = true;
    target.thrownAirborne = true;
    target.airHitUsed = false;
    target.airTime = 0.0f;
    target.airVelocity = vel;
    target.verticalVelocity = 0.0f;
    target.navPath.clear();
    target.navIndex = 0;
    target.attackCooldown = std::max(target.attackCooldown, 0.5f);
    target.anim.shoot = 1.0f;
    enemies[throwerIndex].anim.shoot = 1.0f;
    const Enemy& thrower = enemies[throwerIndex];
    playSoundEffect("undead_thrower_throw",
                    glm::vec3(thrower.x, thrower.y + 1.1f, thrower.z),
                    0.88f, 0.94f + random01() * 0.10f);
}

void Game::tryNecromancerRaise(Enemy& necromancer) {
    int best = -1;
    float bestDist = 10.0f;
    for (int j = 0; j < MAX_ENEMIES; ++j) {
        Enemy& corpse = enemies[j];
        if (&corpse == &necromancer || !corpse.active || corpse.alive ||
            corpse.airborne || corpse.deathTimer <= 0.0f) {
            continue;
        }
        const undead::Kind kind =
            undead::validKind(static_cast<int>(corpse.undeadKind))
                ? corpse.undeadKind
                : undead::WALKER;
        if (kind != undead::WALKER && kind != undead::RUNNER) continue;
        const glm::vec3 a(corpse.x, corpse.y, corpse.z);
        const glm::vec3 b(necromancer.x, necromancer.y, necromancer.z);
        const float d = horizontalDistance(a, b);
        if (d >= bestDist || std::abs(a.y - b.y) > 3.0f) continue;
        bestDist = d;
        best = j;
    }
    if (best < 0) return;

    Enemy& revived = enemies[best];
    const undead::Kind kind =
        undead::validKind(static_cast<int>(revived.undeadKind))
            ? revived.undeadKind
            : undead::WALKER;
    const undead::Def& def = undead::def(kind);
    revived.alive = true;
    revived.maxHealth = def.health * undead::healthScale(undeadWave_);
    revived.health = revived.maxHealth;
    revived.deathTimer = 0.0f;
    revived.anim = humanoid::Anim{};
    revived.attackCooldown = 0.5f + random01() * 0.4f;
    revived.burnTime = 0.0f;
    revived.burnDps = 0.0f;
    revived.airborne = false;
    revived.thrownAirborne = false;
    revived.airVelocity = glm::vec3(0.0f);
    revived.airTime = 0.0f;
    revived.navPath.clear();
    revived.navIndex = 0;
    revived.navRepathTimer = 0.0f;
    revived.stuckTimer = 0.0f;
    revived.verticalVelocity = 0.0f;
    revived.revealAnchor = glm::vec3(revived.x, revived.y, revived.z);
    revived.revealStationaryTime = 0.0f;
    revived.revealBlinkTime = -1.0f;
    revived.forcedRevealTimer = 0.0f;
    revived.exposedTimer = 0.0f;
    revived.specialTimer = 0.5f;
    revived.fuseTimer = 0.0f;
    revived.sprintTimer = 0.0f;
    playSoundEffect("undead_necromancer_raise",
                    glm::vec3(revived.x, revived.y + 0.8f, revived.z), 0.78f);
}

float Game::undeadStickClipDuration(undead::StickAnim anim) const {
    const auto& model = undeadModels_[undead::PHIL_THE_STICK];
    if (model && model->isLoaded()) {
        const int clip = model->findAnimation(undead::stickAnimName(anim));
        if (clip >= 0) return std::max(0.10f, model->animationDuration(clip));
    }
    switch (anim) {
        case undead::StickAnim::Idle:   return 5.0f;
        case undead::StickAnim::Walk:   return 2.167f;
        case undead::StickAnim::Run:    return 0.917f;
        case undead::StickAnim::Attack: return 2.667f;
        case undead::StickAnim::Damage: return 1.917f;
        default:                        return 1.0f;
    }
}

float Game::undeadStickClipSpeed(undead::StickAnim anim) const {
    switch (anim) {
        case undead::StickAnim::Walk:   return 1.35f;
        case undead::StickAnim::Attack: return 1.70f;
        case undead::StickAnim::Damage: return 1.55f;
        default:                        return 1.0f;
    }
}

void Game::startUndeadStickAction(Enemy& enemy, undead::StickAnim anim) {
    const float full = undeadStickClipDuration(anim);
    const float speed = std::max(0.1f, undeadStickClipSpeed(anim));
    const float duration = std::max(0.10f, full / speed);
    enemy.bossAnim = static_cast<undead::BossAnim>(static_cast<uint8_t>(anim));
    enemy.bossAnimTime = 0.0f;
    enemy.bossActionTimer = duration;
    enemy.bossActionDuration = duration;
    enemy.bossAction = static_cast<uint8_t>(anim) + 1u;
    enemy.bossFlags &= static_cast<uint8_t>(~kBossFlagHitApplied);
    const glm::vec3 voicePos(enemy.x, enemy.y + 1.1f, enemy.z);
    if (anim == undead::StickAnim::Attack) {
        playSoundEffect("undead_phil_attack", voicePos, 0.88f,
                        0.94f + random01() * 0.10f);
    } else if (anim == undead::StickAnim::Damage) {
        playSoundEffect("undead_phil_voice", voicePos, 0.78f,
                        1.10f + random01() * 0.10f);
    }
}

void Game::updatePhilStickEnemy(Enemy& enemy, float deltaTime, bool canHunt,
                                float dist, const glm::vec3& targetPos,
                                float damageMult, bool& locked, bool& holdYaw,
                                float& speedMult) {
    const undead::Kind kind = undead::PHIL_THE_STICK;
    const undead::Def& def = undead::def(kind);
    if (enemy.bossActionCooldown > 0.0f) enemy.bossActionCooldown -= deltaTime;
    if (enemy.bossTurnCooldown > 0.0f) enemy.bossTurnCooldown -= deltaTime;

    auto currentAction = [&]() -> undead::StickAnim {
        if (enemy.bossAction == 0) return undead::StickAnim::Idle;
        const int index = static_cast<int>(enemy.bossAction) - 1;
        if (index < 0 || index >= static_cast<int>(undead::StickAnim::Count))
            return undead::StickAnim::Idle;
        return static_cast<undead::StickAnim>(index);
    };
    auto currentLoop = [&]() -> undead::StickAnim {
        const int index = static_cast<int>(enemy.bossAnim);
        if (index < 0 || index >= static_cast<int>(undead::StickAnim::Count))
            return undead::StickAnim::Idle;
        return static_cast<undead::StickAnim>(index);
    };
    float animSpeed = enemy.bossAction != 0
                          ? undeadStickClipSpeed(currentAction())
                          : undeadStickClipSpeed(currentLoop());
    if (enemy.bossAction == 0) {
        const undead::StickAnim loop = currentLoop();
        if (loop == undead::StickAnim::Walk || loop == undead::StickAnim::Run) {
            animSpeed *= undead::philSizeSpeedMult(enemy.sizeScale);
        }
    }
    enemy.bossAnimTime += deltaTime * animSpeed;

    auto setLoop = [&](undead::StickAnim loopAnim) {
        if (static_cast<undead::StickAnim>(enemy.bossAnim) != loopAnim) {
            enemy.bossAnim = static_cast<undead::BossAnim>(
                static_cast<uint8_t>(loopAnim));
            enemy.bossAnimTime = 0.0f;
        }
    };

    if (enemy.bossAction != 0) {
        const undead::StickAnim action = currentAction();
        locked = true;
        holdYaw = true;
        if (action == undead::StickAnim::Attack &&
            (enemy.bossFlags & kBossFlagHitApplied) == 0u) {
            const float elapsed = enemy.bossActionDuration - enemy.bossActionTimer;
            if (elapsed >= enemy.bossActionDuration * 0.45f) {
                enemy.bossFlags |= kBossFlagHitApplied;
                const glm::vec3 feet(enemy.x, enemy.y, enemy.z);
                if (canHunt && undeadTargetAlive_ &&
                    horizontalDistance(feet, targetPos) <= def.attackRange + 1.0f &&
                    std::abs(enemy.y - targetPos.y) <= 2.6f) {
                    damageUndeadHuntTarget(
                        def.damage * undead::damageScale(undeadWave_) *
                            damageMult * 1.15f *
                            undead::philSizeDamageMult(enemy.sizeScale),
                        feet, true);
                }
            }
        }
        enemy.bossActionTimer -= deltaTime;
        if (enemy.bossActionTimer <= 0.0f) {
            enemy.bossActionTimer = 0.0f;
            enemy.bossAction = 0;
            enemy.bossActionDuration = 0.0f;
            if (action == undead::StickAnim::Attack) {
                enemy.bossActionCooldown = 0.75f;
            }
            setLoop(undead::StickAnim::Idle);
        }
        return;
    }

    if (!canHunt) {
        setLoop(undead::StickAnim::Idle);
        locked = true;
        return;
    }

    if (dist <= def.attackRange + 0.45f) {
        if (enemy.bossActionCooldown <= 0.0f) {
            startUndeadStickAction(enemy, undead::StickAnim::Attack);
        } else {
            setLoop(undead::StickAnim::Idle);
            locked = true;
        }
        return;
    }

    const float fraction =
        enemy.maxHealth > 0.0f ? enemy.health / enemy.maxHealth : 1.0f;
    const bool running = fraction <= 0.45f || dist > 10.0f;
    if (running) {
        setLoop(undead::StickAnim::Run);
        speedMult *= 2.10f;
    } else {
        setLoop(undead::StickAnim::Walk);
        speedMult *= 1.0f;
    }
    speedMult *= undead::philSizeSpeedMult(enemy.sizeScale);
}

float Game::undeadBossClipDuration(undead::BossAnim anim) const {
    const auto& model = undeadModels_[undead::GHOST_LADY];
    if (model && model->isLoaded()) {
        const int clip = model->findAnimation(undead::bossAnimName(anim));
        if (clip >= 0) {
            return std::max(0.10f, model->animationDuration(clip));
        }
    }
    // Fallback durations matching the bundled Ghost Lady GLB clips.
    switch (anim) {
        case undead::BossAnim::Idle:        return 6.0f;
        case undead::BossAnim::Catwalk:     return 1.233f;
        case undead::BossAnim::Turn:        return 2.8f;
        case undead::BossAnim::Beckon:      return 4.0f;
        case undead::BossAnim::Cackle:      return 3.4f;
        case undead::BossAnim::Lunge:       return 3.067f;
        case undead::BossAnim::CrawlAttack: return 0.9f;
        case undead::BossAnim::Run:         return 0.4f;
        case undead::BossAnim::Crawl:       return 2.0f;
        case undead::BossAnim::Rise:        return 3.8f;
        case undead::BossAnim::IdleToCrawl: return 3.8f;
        default:                            return 1.0f;
    }
}

float Game::undeadBossClipSpeed(undead::BossAnim anim) const {
    // Attack clips are played faster so the boss commits to a strike quickly
    // instead of spending several seconds winding up.
    switch (anim) {
        case undead::BossAnim::Lunge:       return 1.55f;
        case undead::BossAnim::CrawlAttack: return 1.15f;
        default:                            return 1.0f;
    }
}

void Game::startUndeadBossAction(Enemy& enemy, undead::BossAnim anim) {
    const float fullDuration = undeadBossClipDuration(anim);
    // The Lunge clip spends its first ~0.7 s just winding up; skip that so
    // the attack starts almost immediately.
    float startOffset = 0.0f;
    if (anim == undead::BossAnim::Lunge)
        startOffset = std::min(0.70f, std::max(0.0f, fullDuration - 0.10f));
    const float speed = std::max(0.1f, undeadBossClipSpeed(anim));
    const float duration = std::max(0.10f, (fullDuration - startOffset) / speed);
    enemy.bossAnim = anim;
    enemy.bossAnimTime = startOffset;
    enemy.bossActionTimer = duration;
    enemy.bossActionDuration = duration;
    enemy.bossAction = static_cast<uint8_t>(anim) + 1u;
    enemy.bossFlags &= static_cast<uint8_t>(~kBossFlagHitApplied);
    enemy.anim.shoot = 1.0f;
    const glm::vec3 voicePos(enemy.x, enemy.y + 1.25f, enemy.z);
    switch (anim) {
        case undead::BossAnim::Cackle:
            playSoundEffect("undead_ghost_lady_cackle", voicePos, 0.94f,
                            0.95f + random01() * 0.10f);
            break;
        case undead::BossAnim::Lunge:
        case undead::BossAnim::CrawlAttack:
            playSoundEffect("undead_ghost_lady_lunge", voicePos, 0.96f,
                            0.94f + random01() * 0.10f);
            break;
        case undead::BossAnim::Beckon:
            playSoundEffect("undead_ghost_lady_voice", voicePos, 0.84f,
                            0.94f + random01() * 0.10f);
            break;
        default:
            break;
    }
}

void Game::updateGhostLadyBoss(Enemy& enemy, float deltaTime, bool canHunt,
                               float dist, const glm::vec3& targetPos,
                               float damageMult, bool& locked, bool& holdYaw,
                               float& speedMult) {
    const undead::Kind kind = undead::GHOST_LADY;
    const undead::Def& def = undead::def(kind);
    if (enemy.bossActionCooldown > 0.0f) enemy.bossActionCooldown -= deltaTime;
    if (enemy.bossTurnCooldown > 0.0f) enemy.bossTurnCooldown -= deltaTime;

    const float healthFrac =
        enemy.maxHealth > 0.0f ? enemy.health / enemy.maxHealth : 1.0f;
    const uint8_t phase = healthFrac <= 0.33f ? 2 : (healthFrac <= 0.66f ? 1 : 0);
    if (phase > enemy.bossPhase) {
        enemy.bossPhase = phase;
        enemy.bossFlags |= kBossFlagPendingTransition;
    }

    const float activeSpeed =
        enemy.bossAction != 0
            ? undeadBossClipSpeed(static_cast<undead::BossAnim>(
                  static_cast<int>(enemy.bossAction) - 1))
            : 1.0f;
    enemy.bossAnimTime += deltaTime * activeSpeed;

    auto setLoop = [&](undead::BossAnim loopAnim) {
        if (enemy.bossAnim != loopAnim) {
            enemy.bossAnim = loopAnim;
            enemy.bossAnimTime = 0.0f;
        }
    };
    auto currentAction = [&]() -> undead::BossAnim {
        if (enemy.bossAction == 0) return undead::BossAnim::Idle;
        const int index = static_cast<int>(enemy.bossAction) - 1;
        if (index < 0 || index >= static_cast<int>(undead::BossAnim::Count))
            return undead::BossAnim::Idle;
        return static_cast<undead::BossAnim>(index);
    };

    if (enemy.bossAction != 0) {
        const undead::BossAnim action = currentAction();
        locked = true;
        holdYaw = true;

        if ((action == undead::BossAnim::Lunge ||
             action == undead::BossAnim::CrawlAttack) &&
            (enemy.bossFlags & kBossFlagHitApplied) == 0u) {
            const float hitFraction =
                action == undead::BossAnim::Lunge ? 0.26f : 0.38f;
            const float hitTime = enemy.bossActionDuration * hitFraction;
            const float elapsed = enemy.bossActionDuration - enemy.bossActionTimer;
            if (elapsed >= hitTime) {
                enemy.bossFlags |= kBossFlagHitApplied;
                const glm::vec3 feet(enemy.x, enemy.y, enemy.z);
                const float reach = def.attackRange +
                    (action == undead::BossAnim::CrawlAttack ? 1.3f : 1.1f);
                if (canHunt && undeadTargetAlive_ &&
                    horizontalDistance(feet, targetPos) <= reach &&
                    std::abs(enemy.y - targetPos.y) <= 2.6f) {
                    damageUndeadHuntTarget(
                        def.damage * undead::damageScale(undeadWave_) *
                            damageMult *
                            (action == undead::BossAnim::CrawlAttack ? 0.95f
                                                                      : 1.15f),
                        feet, true);
                }
            }
        }

        enemy.bossActionTimer -= deltaTime;
        if (enemy.bossActionTimer <= 0.0f) {
            enemy.bossActionTimer = 0.0f;
            enemy.bossAction = 0;
            enemy.bossActionDuration = 0.0f;
            switch (action) {
                case undead::BossAnim::Turn:
                    enemy.yaw = std::fmod(enemy.yaw + 180.0f, 360.0f);
                    if (enemy.yaw < 0.0f) enemy.yaw += 360.0f;
                    enemy.bossTurnCooldown = 5.0f;
                    break;
                case undead::BossAnim::Lunge:
                    enemy.bossActionCooldown = 0.8f;
                    if (enemy.bossPhase == 1 && enemy.bossMode == 0) {
                        enemy.bossPending =
                            static_cast<uint8_t>(undead::BossAnim::IdleToCrawl) + 1u;
                    }
                    break;
                case undead::BossAnim::CrawlAttack:
                    enemy.bossActionCooldown = 0.70f;
                    break;
                case undead::BossAnim::IdleToCrawl:
                    enemy.bossMode = 1;
                    setLoop(undead::BossAnim::Crawl);
                    break;
                case undead::BossAnim::Rise:
                    enemy.bossMode = 0;
                    break;
                case undead::BossAnim::Cackle:
                    if (enemy.bossPhase == 1 && enemy.bossMode == 0) {
                        enemy.bossPending =
                            static_cast<uint8_t>(undead::BossAnim::IdleToCrawl) + 1u;
                    } else if (enemy.bossPhase == 2 && enemy.bossMode == 1) {
                        enemy.bossPending =
                            static_cast<uint8_t>(undead::BossAnim::Rise) + 1u;
                    }
                    break;
                default:
                    break;
            }
            if (enemy.bossPending != 0) {
                const int pendingIndex = static_cast<int>(enemy.bossPending) - 1;
                enemy.bossPending = 0;
                if (pendingIndex >= 0 &&
                    pendingIndex < static_cast<int>(undead::BossAnim::Count)) {
                    startUndeadBossAction(
                        enemy, static_cast<undead::BossAnim>(pendingIndex));
                    return;
                }
            }
        }
        return;
    }

    if (!canHunt) {
        setLoop(undead::BossAnim::Idle);
        locked = true;
        return;
    }

    if ((enemy.bossFlags & kBossFlagIntroDone) == 0u) {
        enemy.bossFlags |= kBossFlagIntroDone;
        startUndeadBossAction(enemy, undead::BossAnim::Beckon);
        return;
    }
    // Cackle is a standing clip: when the enrage phase begins while she is
    // still crawling, stand up first and leave the transition pending so the
    // cackle plays only after Rise finishes.
    if (enemy.bossMode == 0 &&
        (enemy.bossFlags & kBossFlagPendingTransition) != 0u) {
        enemy.bossFlags &= static_cast<uint8_t>(~kBossFlagPendingTransition);
        startUndeadBossAction(enemy, undead::BossAnim::Cackle);
        return;
    }
    if (enemy.bossPhase == 1 && enemy.bossMode == 0) {
        startUndeadBossAction(enemy, undead::BossAnim::IdleToCrawl);
        return;
    }
    if (enemy.bossPhase == 2 && enemy.bossMode == 1) {
        startUndeadBossAction(enemy, undead::BossAnim::Rise);
        return;
    }

    if (enemy.bossMode == 1) {
        if (dist <= def.attackRange + 0.75f &&
            enemy.bossActionCooldown <= 0.0f) {
            startUndeadBossAction(enemy, undead::BossAnim::CrawlAttack);
            return;
        }
        setLoop(undead::BossAnim::Crawl);
        speedMult *= 1.02f;
        return;
    }

    if (dist <= def.attackRange + 0.5f) {
        if (enemy.bossActionCooldown <= 0.0f) {
            startUndeadBossAction(enemy, undead::BossAnim::Lunge);
        } else {
            // Catch her breath in the Idle clip between lunges.
            setLoop(undead::BossAnim::Idle);
            locked = true;
        }
        return;
    }

    if (enemy.bossTurnCooldown <= 0.0f && dist > 0.1f) {
        const float desiredYaw =
            glm::degrees(std::atan2(targetPos.z - enemy.z, targetPos.x - enemy.x));
        float diff = desiredYaw - enemy.yaw;
        while (diff > 180.0f) diff -= 360.0f;
        while (diff < -180.0f) diff += 360.0f;
        if (std::abs(diff) > 120.0f) {
            startUndeadBossAction(enemy, undead::BossAnim::Turn);
            return;
        }
    }

    if (enemy.bossPhase == 2) {
        setLoop(undead::BossAnim::Run);
        speedMult *= 1.65f;
    } else {
        setLoop(undead::BossAnim::Catwalk);
        speedMult *= 0.80f;
    }
}

void Game::updateUndeadEffects(float deltaTime) {
    // Ranged enemy projectiles.
    for (int i = 0; i < MAX_ENEMY_PROJECTILES; ++i) {
        EnemyProjectile& p = enemyProjectiles[i];
        if (!p.active) continue;
        p.lifetime -= deltaTime;
        if (p.lifetime <= 0.0f) { p.active = false; continue; }
        const glm::vec3 prev = p.position;
        p.velocity.y -= 14.0f * deltaTime;
        p.position += p.velocity * deltaTime;

        bool blocked = false;
        if (currentMap) {
            const glm::vec3 r(p.radius, p.radius, p.radius);
            if (currentMap->boxOverlapsBlock(p.position - r, p.position + r)) {
                blocked = true;
            } else {
                float floorY = p.position.y;
                if (currentMap->getFloorBelow(
                        glm::vec3(p.position.x, std::max(prev.y, p.position.y) + 0.2f,
                                  p.position.z),
                        p.radius, 30.0f, floorY) &&
                    p.position.y <= floorY + p.radius) {
                    blocked = true;
                }
            }
        }
        if (blocked) { p.active = false; continue; }

        if (!isDead && !spectatorMode) {
            const float d = distanceToStanceBody(
                p.position, playerPos, camera.Yaw,
                static_cast<uint8_t>(stance_));
            if (d <= p.radius + 0.15f) {
                damagePlayer(p.damage, ammo::FMJ, &p.position, &p.position, false);
                p.active = false;
                continue;
            }
        }
    }

    // Lingering gas clouds.
    for (int i = 0; i < MAX_UNDEAD_HAZARDS; ++i) {
        UndeadHazard& h = undeadHazards[i];
        if (!h.active) continue;
        h.remaining -= deltaTime;
        h.tickTimer -= deltaTime;
        if (h.tickTimer <= 0.0f) {
            h.tickTimer = 0.5f;
            if (!isDead && !spectatorMode) {
                const glm::vec3 d = playerPos - h.position;
                const float horizontal = std::sqrt(d.x * d.x + d.z * d.z);
                if (horizontal <= h.radius && std::abs(d.y) <= 2.2f) {
                    damagePlayer(h.dps * 0.5f, ammo::FMJ, &h.position, nullptr,
                                 false, false);
                }
            }
        }
        if (h.remaining <= 0.0f) h.active = false;
    }
}

void Game::renderUndeadEffects() {
    for (const EnemyProjectile& p : enemyProjectiles) {
        if (!p.active) continue;
        glm::mat4 m = glm::translate(glm::mat4(1.0f), p.position);
        m = glm::scale(m, glm::vec3(p.radius * 2.0f));
        renderer.drawCube(m, p.color);
    }
    for (const UndeadHazard& h : undeadHazards) {
        if (!h.active) continue;
        const float pulse = 0.75f + 0.25f * std::sin(h.remaining * 6.0f);
        glm::mat4 m = glm::translate(glm::mat4(1.0f),
                                     h.position + glm::vec3(0.0f, 0.55f, 0.0f));
        m = glm::scale(m, glm::vec3(h.radius * 1.5f * pulse, 1.1f,
                                    h.radius * 1.5f * pulse));
        renderer.drawCube(m, glm::vec3(0.24f, 0.48f, 0.16f));
    }
}

void Game::updateUndeadEnemies(float deltaTime) {
    // Co-op peers mirror host snapshots instead of running a second AI; keep
    // the synced boss clip clock moving between snapshots.
    if (!undeadIsHost()) {
        for (int i = 0; i < MAX_ENEMIES; ++i) {
            if (enemies[i].active &&
                (enemies[i].undeadKind == undead::GHOST_LADY ||
                 enemies[i].undeadKind == undead::PHIL_THE_STICK)) {
                enemies[i].bossAnimTime += deltaTime;
            }
        }
        return;
    }
    ensureUndeadNavigation();
    // Spread A* work: at most two route searches per frame even when many
    // enemies need a fresh path at the same moment.
    undeadPathBudget_ = 2;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy& enemy = enemies[i];
        if (!enemy.active) continue;
        // In non-Undead modes this AI only drives enemies explicitly spawned
        // as undead (e.g. via /undead spawn); legacy practice targets keep the
        // normal enemy loop.
        if (!isUndeadMode() && !enemy.undeadActor) continue;

        if (!enemy.alive) {
            enemy.anim.death = std::min(1.0f, enemy.anim.death + deltaTime * 4.5f);
            enemy.deathTimer -= deltaTime;
            if (enemy.deathTimer <= 0.0f) {
                enemy.active = false;
                enemy.alive = false;
                enemy.anim.death = 0.0f;
                enemy.navPath.clear();
                enemy.navIndex = 0;
                if (activeEnemies > 0) --activeEnemies;
            }
            continue;
        }

        if (!undead::validKind(static_cast<int>(enemy.undeadKind))) {
            enemy.undeadKind = undead::WALKER;
        }
        const undead::Kind kind = enemy.undeadKind;
        const undead::Def& def = undead::def(kind);
        // Host AI hunts the nearest living human: the local player or a co-op
        // peer's synced body.
        updateUndeadHuntTarget(enemy);
        const glm::vec3 targetPos = undeadTargetPos_;
        // Normal pursuit heads straight for the hunt target; a Thrower with a
        // throwable ally nearby instead approaches that ally so it can grab
        // and hurl it.
        glm::vec3 goalPos = targetPos;
        const float targetCenterY =
            undeadTargetIsLocal_ ? currentBodyCenterHeight() : 0.9f;
        const glm::vec3 before(enemy.x, enemy.y, enemy.z);
        glm::vec3 feet(enemy.x, enemy.y, enemy.z);
        glm::vec3 toPlayer = targetPos - feet;
        toPlayer.y = 0.0f;
        const float dist = glm::length(toPlayer);

        if (enemy.attackCooldown > 0.0f) enemy.attackCooldown -= deltaTime;
        if (enemy.specialTimer > 0.0f) enemy.specialTimer -= deltaTime;
        if (enemy.sprintTimer > 0.0f) enemy.sprintTimer -= deltaTime;
        if (enemy.exposedTimer > 0.0f) enemy.exposedTimer -= deltaTime;
        if (enemy.flashTimer > 0.0f) enemy.flashTimer -= deltaTime;
        if (enemy.shieldAbilityCooldown > 0.0f)
            enemy.shieldAbilityCooldown -= deltaTime;
        const bool canHunt = undeadTargetAlive_ && !matchOver_ &&
                             enemy.flashTimer <= 0.0f;
        const bool enraged = undeadEnragedByHowler(enemy);
        float speedMult = enraged ? 1.30f : 1.0f;
        const float damageMult = enraged ? 1.25f : 1.0f;

        bool ghostBossLocked = false;
        bool ghostBossHoldYaw = false;
        if (kind == undead::GHOST_LADY) {
            updateGhostLadyBoss(enemy, deltaTime, canHunt, dist, targetPos,
                                damageMult, ghostBossLocked, ghostBossHoldYaw,
                                speedMult);
        } else if (kind == undead::PHIL_THE_STICK) {
            updatePhilStickEnemy(enemy, deltaTime, canHunt, dist, targetPos,
                                 damageMult, ghostBossLocked, ghostBossHoldYaw,
                                 speedMult);
        }

        // ── Ballistic leap / thrown body flight ────────────────────────────
        if (enemy.airborne) {
            enemy.airTime += deltaTime;
            glm::vec3 next = feet;
            enemy.airVelocity.y -= 15.0f * deltaTime;
            next += enemy.airVelocity * deltaTime;
            // Leaps and thrown bodies arc over low cover, so they do not
            // collide with walls in flight; they settle on the real surface
            // under their landing point.
            bool blocked = false;
            bool landed = false;
            if (currentMap) {
                float floorY = next.y;
                if (currentMap->getFloorBelow(
                        glm::vec3(next.x, std::max(feet.y, next.y) + 0.25f,
                                  next.z),
                        0.25f, 60.0f, floorY) &&
                    next.y <= floorY + 0.03f) {
                    next.y = floorY + 0.002f;
                    landed = true;
                }
            } else if (next.y <= 0.0f) {
                next.y = 0.0f;
                landed = true;
            }

            if (canHunt && !enemy.airHitUsed) {
                const float hd = horizontalDistance(next, targetPos);
                const float vertical = std::abs(next.y - targetPos.y);
                const float airScale = def.scale * std::max(0.25f, enemy.sizeScale);
                const float reach = enemy.thrownAirborne
                                        ? 0.95f * airScale + 0.35f
                                        : 0.80f * airScale + 0.35f;
                if (hd <= reach && vertical <= 1.6f) {
                    enemy.airHitUsed = true;
                    float damage = def.damage * undead::damageScale(undeadWave_) *
                                   damageMult;
                    if (enemy.thrownAirborne) damage *= 1.25f;
                    damageUndeadHuntTarget(damage, feet, !enemy.thrownAirborne);
                    enemy.anim.shoot = 1.0f;
                    if (enemy.thrownAirborne) {
                        enemy.airVelocity *= 0.15f;
                        enemy.airVelocity.y = -1.0f;
                    }
                }
            }

            if (blocked) {
                next = feet;
                landed = true;
            }
            enemy.x = next.x;
            enemy.y = next.y;
            enemy.z = next.z;
            if (landed || enemy.airTime > 4.0f || enemy.y < -25.0f) {
                if (landed) {
                    placeAtSafePosition(next, 1.2f);
                    enemy.x = next.x;
                    enemy.y = next.y;
                    enemy.z = next.z;
                }
                enemy.airborne = false;
                enemy.thrownAirborne = false;
                enemy.airVelocity = glm::vec3(0.0f);
                enemy.airTime = 0.0f;
                enemy.verticalVelocity = 0.0f;
                enemy.navPath.clear();
                enemy.navIndex = 0;
                enemy.navRepathTimer = 0.0f;
                enemy.stuckTimer = 0.0f;
                if (enemy.y < -25.0f) {
                    enemy.active = false;
                    enemy.alive = false;
                    if (activeEnemies > 0) --activeEnemies;
                    continue;
                }
            }
            const float invDt = deltaTime > 0.0001f ? 1.0f / deltaTime : 0.0f;
            enemy.anim.advance(deltaTime,
                               (enemy.x - before.x) * invDt,
                               (enemy.y - before.y) * invDt,
                               (enemy.z - before.z) * invDt, false);
            continue;
        }

        bool launchedLeap = false;
        if (canHunt) {
            // Crawler: periodic ballistic pounce up to one grenade range.
            // Trigger early and even from closer range so the leap is a core
            // part of its approach instead of being skipped by melee.
            if (kind == undead::CRAWLER && enemy.specialTimer <= 0.0f &&
                dist > 0.85f && dist <= undead::kCrawlerLeapRange &&
                std::abs(enemy.y - targetPos.y) <= 3.5f) {
                launchCrawlerLeap(enemy);
                enemy.specialTimer = 2.2f + random01() * 1.2f;
                launchedLeap = true;
            }

            // Thrower: grab a nearby small undead and hurl it at the player.
            if (kind == undead::THROWER && enemy.specialTimer <= 0.0f) {
                int best = -1;
                float bestDist = undead::kThrowerGrabRadius;
                for (int j = 0; j < MAX_ENEMIES; ++j) {
                    if (j == i) continue;
                    Enemy& other = enemies[j];
                    if (!other.active || !other.alive || other.airborne) continue;
                    const undead::Kind ok =
                        undead::validKind(static_cast<int>(other.undeadKind))
                            ? other.undeadKind
                            : undead::WALKER;
                    if (!undead::throwableByThrower(ok)) continue;
                    const float d = horizontalDistance(
                        glm::vec3(other.x, other.y, other.z), feet);
                    if (d < bestDist && std::abs(other.y - enemy.y) < 3.0f) {
                        bestDist = d;
                        best = j;
                    }
                }
                if (best >= 0) {
                    launchThrownUndead(i, best);
                    enemy.specialTimer = 2.2f + random01() * 0.8f;
                } else {
                    // Retry soon while the movement code below walks toward
                    // the closest throwable ally.
                    enemy.specialTimer = 0.35f;
                }
            }

            // Necromancer raises fallen Walkers / Runners.
            if (kind == undead::NECROMANCER && enemy.specialTimer <= 0.0f) {
                tryNecromancerRaise(enemy);
                enemy.specialTimer = 1.8f + random01() * 0.7f;
            }

            // Howler scream heartbeat (aura itself is resolved dynamically).
            if (kind == undead::HOWLER && enemy.specialTimer <= 0.0f) {
                enemy.specialTimer = 4.2f;
                enemy.anim.shoot = 1.0f;
                playSoundEffect("undead_howler_howl",
                                feet + glm::vec3(0.0f, 1.0f, 0.0f), 0.86f,
                                0.95f + random01() * 0.08f);
            }

            // Shielder shield features (5% roll each at spawn; the window is
            // always present).
            if (kind == undead::SHIELDER && enemy.shieldAbilityCooldown <= 0.0f &&
                std::abs(enemy.y - targetPos.y) < 2.5f) {
                if ((enemy.shieldFeatures & weapon_defs::UPG_SHIELD_FLASH) != 0 &&
                    dist <= 8.0f) {
                    enemy.shieldAbilityCooldown = 5.0f;
                    enemy.anim.shoot = 1.0f;
                    createFlashbangEffect(
                        feet + glm::vec3(0.0f, 1.05f * def.scale, 0.0f), true);
                } else if ((enemy.shieldFeatures &
                            weapon_defs::UPG_SHIELD_SIDEARM) != 0 &&
                           dist > def.attackRange && dist <= 14.0f) {
                    enemy.shieldAbilityCooldown = 2.1f;
                    enemy.anim.shoot = 1.0f;
                    const glm::vec3 from = feet +
                        glm::vec3(0.0f, 1.15f * def.scale, 0.0f);
                    const glm::vec3 target =
                        targetPos + glm::vec3(0.0f, targetCenterY, 0.0f);
                    const glm::vec3 delta = target - from;
                    const float horiz = std::sqrt(delta.x * delta.x +
                                                  delta.z * delta.z);
                    const float flight =
                        glm::clamp(horiz / 20.0f, 0.15f, 0.65f);
                    constexpr float kGravity = 14.0f;
                    glm::vec3 vel = delta / flight;
                    vel.y = (delta.y + 0.5f * kGravity * flight * flight) /
                            flight;
                    spawnEnemyProjectile(
                        from, vel,
                        std::max(10.0f, def.damage *
                                            undead::damageScale(undeadWave_) *
                                            0.85f),
                        0, glm::vec3(1.0f, 0.86f, 0.34f));
                }
            }

            // Stalker sprint / reveal windows.
            if (kind == undead::STALKER && enemy.specialTimer <= 0.0f &&
                dist > def.attackRange) {
                enemy.specialTimer = 3.0f + random01() * 1.5f;
                enemy.sprintTimer = 0.85f;
                enemy.forcedRevealTimer = undead::kRevealBlinkDuration;
                if (enemy.revealBlinkTime < 0.0f) enemy.revealBlinkTime = 0.0f;
                enemy.revealAnchor = feet;
                playSoundEffect("undead_stalker_dash",
                                feet + glm::vec3(0.0f, 0.8f, 0.0f), 0.72f,
                                0.95f + random01() * 0.10f);
            }
            if (kind == undead::STALKER && enemy.sprintTimer > 0.0f) {
                speedMult *= 1.35f;
            }

            // Behemoth charge.
            if (kind == undead::BEHEMOTH && enemy.specialTimer <= 0.0f &&
                dist > def.attackRange && dist <= 16.0f &&
                std::abs(enemy.y - targetPos.y) < 2.0f) {
                enemy.specialTimer = 6.5f;
                enemy.sprintTimer = 1.05f;
                enemy.anim.shoot = 1.0f;
                playSoundEffect("undead_behemoth_charge",
                                feet + glm::vec3(0.0f, 1.0f, 0.0f), 0.92f);
            }
            if (kind == undead::BEHEMOTH && enemy.sprintTimer > 0.0f) {
                speedMult *= 1.90f;
            }
        }

        // A Thrower that has no throwable ally in grabbing range walks toward
        // the closest one instead of rushing the player alone.
        if (canHunt && !launchedLeap && kind == undead::THROWER) {
            int bestAlly = -1;
            float bestAllyDist = undead::kThrowerThrowRange;
            for (int j = 0; j < MAX_ENEMIES; ++j) {
                if (j == i) continue;
                const Enemy& other = enemies[j];
                if (!other.active || !other.alive || other.airborne) continue;
                const undead::Kind ok =
                    undead::validKind(static_cast<int>(other.undeadKind))
                        ? other.undeadKind
                        : undead::WALKER;
                if (!undead::throwableByThrower(ok)) continue;
                const float d = horizontalDistance(
                    glm::vec3(other.x, other.y, other.z), feet);
                if (d < bestAllyDist && std::abs(other.y - enemy.y) < 4.0f) {
                    bestAllyDist = d;
                    bestAlly = j;
                }
            }
            if (bestAlly >= 0) {
                goalPos = glm::vec3(enemies[bestAlly].x, enemies[bestAlly].y,
                                    enemies[bestAlly].z);
            }
        }

        if (canHunt && !launchedLeap) {
            const float verticalGap = std::abs(enemy.y - targetPos.y);
            const bool sameFloor = verticalGap <= kUndeadAttackVerticalReach;
            bool skipMelee = undead::rangedAttacker(kind) ||
                             kind == undead::GHOST_LADY ||
                             kind == undead::PHIL_THE_STICK;
            bool skipMovement = ghostBossLocked;

            // Ranged specials: Spitter spits acid, Banshee screams.
            if (kind == undead::SPITTER) {
                if (dist <= def.attackRange && sameFloor) {
                    if (enemy.attackCooldown <= 0.0f) {
                        enemy.attackCooldown = def.attackCooldown;
                        enemy.anim.shoot = 1.0f;
                        const glm::vec3 from(feet.x,
                                             feet.y + 1.15f * def.scale, feet.z);
                        const glm::vec3 target =
                            targetPos + glm::vec3(0.0f, targetCenterY, 0.0f);
                        glm::vec3 delta = target - from;
                        playSoundEffect("undead_spitter_spit",
                                        from + glm::vec3(0.0f, 0.2f, 0.0f),
                                        0.80f, 0.95f + random01() * 0.10f);
                        glm::vec3 targetDelta = delta;
                        const float horiz = std::sqrt(delta.x * delta.x +
                                                      delta.z * delta.z);
                        const float flight = glm::clamp(horiz / 16.0f, 0.25f, 0.8f);
                        constexpr float kGravity = 14.0f;
                        glm::vec3 vel = delta / flight;
                        vel.y = (targetDelta.y + 0.5f * kGravity * flight * flight) /
                                flight;
                        spawnEnemyProjectile(
                            from, vel,
                            def.damage * undead::damageScale(undeadWave_) *
                                damageMult,
                            0, glm::vec3(0.55f, 0.90f, 0.22f));
                    }
                    skipMovement = true;
                    if (dist < 2.0f && dist > 0.001f) {
                        const glm::vec3 away = -toPlayer / dist;
                        moveUndeadBody(enemy,
                                       away * (def.speed * 0.55f * speedMult *
                                               deltaTime),
                                       deltaTime);
                    }
                }
            } else if (kind == undead::BANSHEE) {
                if (dist <= def.attackRange && verticalGap <= 2.5f) {
                    if (enemy.attackCooldown <= 0.0f) {
                        enemy.attackCooldown = def.attackCooldown;
                        enemy.anim.shoot = 1.0f;
                        damageUndeadHuntTarget(
                            def.damage * undead::damageScale(undeadWave_) *
                            damageMult, feet, false);
                        if (undeadTargetIsLocal_) {
                            flashEffectTime = std::max(flashEffectTime, 0.35f);
                            isFlashed = flashEffectTime > 0.0f;
                        }
                        playSoundEffect("undead_banshee_scream",
                                        feet + glm::vec3(0.0f, 1.1f, 0.0f),
                                        0.92f, 0.94f + random01() * 0.08f);
                        for (int j = 0; j < MAX_ENEMIES; ++j) {
                            Enemy& other = enemies[j];
                            if (!other.active || !other.alive) continue;
                            const float dx = other.x - enemy.x;
                            const float dz = other.z - enemy.z;
                            if (dx * dx + dz * dz <= 8.0f * 8.0f &&
                                std::abs(other.y - enemy.y) < 4.0f) {
                                other.forcedRevealTimer = std::max(
                                    other.forcedRevealTimer,
                                    undead::kRevealBlinkDuration);
                                if (other.revealBlinkTime < 0.0f)
                                    other.revealBlinkTime = 0.0f;
                                other.revealAnchor =
                                    glm::vec3(other.x, other.y, other.z);
                            }
                        }
                    }
                    skipMovement = true;
                }
            }

            if (!skipMelee || !skipMovement) {
                const bool inMelee = kind != undead::GHOST_LADY &&
                                     kind != undead::PHIL_THE_STICK &&
                                     !undead::rangedAttacker(kind) &&
                                     dist <= def.attackRange && sameFloor;
                if (kind == undead::BLOATER && inMelee) {
                    if (enemy.attackCooldown <= 0.0f) {
                        enemy.attackCooldown = def.attackCooldown;
                        enemy.anim.shoot = 1.0f;
                        enemy.health = 0.0f;
                        killEnemy(enemy);
                    }
                } else if (kind == undead::SCREAMER &&
                           (inMelee || enemy.fuseTimer > 0.0f)) {
                    if (inMelee && enemy.fuseTimer <= 0.0f) {
                        enemy.fuseTimer = 0.65f;
                        enemy.anim.shoot = 1.0f;
                        playSoundEffect("undead_screamer",
                                        feet + glm::vec3(0.0f, 0.9f, 0.0f),
                                        0.85f);
                    }
                    if (enemy.fuseTimer > 0.0f) {
                        enemy.fuseTimer -= deltaTime;
                        skipMovement = true;
                        if (enemy.fuseTimer <= 0.0f) {
                            enemy.fuseTimer = 0.01f;   // mark as detonated
                            enemy.health = 0.0f;
                            killEnemy(enemy);
                        }
                    }
                } else if (inMelee) {
                    enemy.stuckTimer = 0.0f;
                    if (enemy.attackCooldown <= 0.0f) {
                        enemy.attackCooldown = def.attackCooldown;
                        enemy.anim.shoot = 1.0f;
                        float damage =
                            def.damage * undead::damageScale(undeadWave_) *
                            damageMult;
                        if (kind == undead::SHIELDER &&
                            (enemy.shieldFeatures &
                             weapon_defs::UPG_SHIELD_SPIKES) != 0) {
                            damage = std::max(damage, 50.0f);
                        }
                        damageUndeadHuntTarget(damage, feet, true);
                        playSoundEffect(undeadAttackSound(kind),
                                        feet + glm::vec3(0.0f, 0.9f, 0.0f),
                                        def.boss ? 0.85f : 0.68f,
                                        0.94f + random01() * 0.10f);
                        if (kind == undead::STALKER) {
                            enemy.forcedRevealTimer = std::max(
                                enemy.forcedRevealTimer,
                                undead::kRevealBlinkDuration);
                            if (enemy.revealBlinkTime < 0.0f)
                                enemy.revealBlinkTime = 0.0f;
                            enemy.revealAnchor = feet;
                        }
                        if (kind == undead::GAS_GHOUL) {
                            spawnUndeadGasCloud(feet, 1.8f, 2.5f,
                                                def.damage *
                                                    undead::damageScale(
                                                        undeadWave_) *
                                                    0.8f);
                        }
                        if (def.boss) {
                            playSoundEffect("explosion",
                                            feet + glm::vec3(0.0f, 0.4f, 0.0f),
                                            0.55f);
                        }
                    }
                } else if (!skipMovement &&
                           (goalPos != targetPos || dist > 0.001f ||
                            verticalGap > kUndeadAttackVerticalReach)) {
                    glm::vec3 toGoal = goalPos - feet;
                    toGoal.y = 0.0f;
                    const float goalDist = glm::length(toGoal);
                    // Update the geometry-aware path on a timer. A failed
                    // search must also back off (never retry every frame).
                    enemy.navRepathTimer -= deltaTime;
                    const bool hadPath = !enemy.navPath.empty();
                    const bool goalMoved =
                        hadPath &&
                        horizontalDistance(enemy.navGoal, goalPos) > 1.25f;
                    if ((enemy.navRepathTimer <= 0.0f || goalMoved) &&
                        undeadPathBudget_ > 0) {
                        --undeadPathBudget_;
                        enemy.navGoal = goalPos;
                        std::vector<glm::vec3> path;
                        if (findUndeadPath(feet, goalPos, path)) {
                            enemy.navPath = std::move(path);
                            enemy.navIndex = 0;
                            enemy.navRepathTimer = 0.90f + random01() * 0.45f;
                        } else {
                            enemy.navPath.clear();
                            enemy.navIndex = 0;
                            enemy.navRepathTimer = 2.0f + random01() * 1.5f;
                        }
                    }

                    glm::vec3 moveDir(0.0f);
                    bool followingPath = false;
                    if (!enemy.navPath.empty()) {
                        while (enemy.navIndex <
                               static_cast<int>(enemy.navPath.size())) {
                            const glm::vec3& waypoint =
                                enemy.navPath[static_cast<size_t>(
                                    enemy.navIndex)];
                            const float wx = waypoint.x - enemy.x;
                            const float wz = waypoint.z - enemy.z;
                            const float wd = std::sqrt(wx * wx + wz * wz);
                            if (wd < 0.40f &&
                                std::abs(waypoint.y - enemy.y) < 1.15f) {
                                ++enemy.navIndex;
                                continue;
                            }
                            break;
                        }
                        if (enemy.navIndex <
                            static_cast<int>(enemy.navPath.size())) {
                            const glm::vec3& waypoint =
                                enemy.navPath[static_cast<size_t>(
                                    enemy.navIndex)];
                            glm::vec3 dir(waypoint.x - enemy.x, 0.0f,
                                          waypoint.z - enemy.z);
                            const float len = glm::length(dir);
                            if (len > 0.001f) {
                                moveDir = dir / len;
                                followingPath = true;
                            }
                        } else {
                            enemy.navPath.clear();
                            enemy.navIndex = 0;
                        }
                    }
                    if (!followingPath && goalDist > 0.001f) {
                        enemy.wanderTimer -= deltaTime;
                        if (enemy.wanderTimer <= 0.0f) {
                            enemy.wanderTimer = 0.9f + random01() * 1.4f;
                            enemy.wanderSide =
                                random01() < 0.5f ? -1.0f : 1.0f;
                        }
                        const glm::vec3 direct = toGoal / goalDist;
                        const glm::vec3 side(-direct.z, 0.0f, direct.x);
                        moveDir = glm::normalize(
                            direct + side * (0.55f * enemy.wanderSide));
                    }

                    // Stalker orbits / flanks around the player when close.
                    if (kind == undead::STALKER && dist < 9.0f &&
                        dist > def.attackRange && dist > 0.001f) {
                        const glm::vec3 direct = toPlayer / dist;
                        const glm::vec3 tangent(-direct.z, 0.0f, direct.x);
                        const float side = enemy.wanderSide >= 0.0f ? 1.0f : -1.0f;
                        const glm::vec3 mix =
                            direct * 0.35f + tangent * (0.90f * side);
                        if (glm::length(mix) > 0.001f) {
                            moveDir = glm::normalize(mix);
                        }
                    }

                    // Simple separation keeps packs from occupying one point.
                    glm::vec3 separation(0.0f);
                    for (int j = 0; j < MAX_ENEMIES; ++j) {
                        if (j == i || !enemies[j].active ||
                            !enemies[j].alive)
                            continue;
                        const glm::vec3 other(enemies[j].x, enemies[j].y,
                                              enemies[j].z);
                        glm::vec3 away(feet.x - other.x, 0.0f,
                                       feet.z - other.z);
                        const float d = glm::length(away);
                        const float minGap =
                            0.75f *
                            (def.scale * std::max(0.25f, enemy.sizeScale) +
                             undead::def(enemies[j].undeadKind).scale *
                                 std::max(0.25f, enemies[j].sizeScale)) *
                            0.5f;
                        if (d > 0.001f && d < minGap &&
                            std::abs(other.y - enemy.y) < 1.2f) {
                            separation += (away / d) * (1.0f - d / minGap);
                        }
                    }
                    if (glm::length(separation) > 0.001f) {
                        moveDir += separation * 0.55f;
                        if (glm::length(moveDir) > 0.001f)
                            moveDir = glm::normalize(moveDir);
                    }

                    const float speed =
                        def.speed *
                        (1.0f + std::min(0.25f, undeadWave_ * 0.005f)) *
                        speedMult;
                    const glm::vec3 desiredStep = moveDir * (speed * deltaTime);
                    moveUndeadBody(enemy, desiredStep, deltaTime);

                    if (enemy.active && glm::length(moveDir) > 0.5f) {
                        float movedX = enemy.x - before.x;
                        float movedZ = enemy.z - before.z;
                        float moved =
                            std::sqrt(movedX * movedX + movedZ * movedZ);
                        const float expected = speed * deltaTime;
                        if (moved < expected * 0.25f) {
                            static constexpr float kSteerAngles[] = {
                                55.0f, -55.0f, 90.0f, -90.0f};
                            for (float angleDeg : kSteerAngles) {
                                const float angle = glm::radians(angleDeg);
                                const float cs = std::cos(angle);
                                const float sn = std::sin(angle);
                                const glm::vec3 steer(
                                    (moveDir.x * cs - moveDir.z * sn) * speed *
                                        deltaTime * 0.85f,
                                    0.0f,
                                    (moveDir.x * sn + moveDir.z * cs) * speed *
                                        deltaTime * 0.85f);
                                moveUndeadBody(enemy, steer, deltaTime);
                                movedX = enemy.x - before.x;
                                movedZ = enemy.z - before.z;
                                moved = std::sqrt(movedX * movedX +
                                                  movedZ * movedZ);
                                if (moved >= expected * 0.25f) break;
                            }
                        }
                    }

                    if (enemy.active) {
                        const float movedX = enemy.x - before.x;
                        const float movedZ = enemy.z - before.z;
                        const float moved =
                            std::sqrt(movedX * movedX + movedZ * movedZ);
                        const float expected = speed * deltaTime;
                        if (moved < std::max(0.0015f, expected * 0.12f)) {
                            enemy.stuckTimer += deltaTime;
                        } else {
                            enemy.stuckTimer =
                                std::max(0.0f,
                                         enemy.stuckTimer - deltaTime * 1.5f);
                        }
                        if (enemy.stuckTimer >= 1.0f &&
                            !enemy.navPath.empty() &&
                            enemy.navRepathTimer <= 0.0f) {
                            enemy.navPath.clear();
                            enemy.navIndex = 0;
                            enemy.navRepathTimer = 0.0f;
                        }
                    }
                }
            }
        }

        if (!enemy.active || !enemy.alive) continue;

        if (canHunt && !((kind == undead::GHOST_LADY ||
                          kind == undead::PHIL_THE_STICK) && ghostBossHoldYaw)) {
            // Face / aim at the hunt target from the updated position.
            glm::vec3 aim = targetPos - glm::vec3(enemy.x, enemy.y, enemy.z);
            aim.y = 0.0f;
            const float aimDist = glm::length(aim);
            if (aimDist > 0.001f) {
                const float yawRad = std::atan2(aim.z, aim.x);
                enemy.yaw = glm::degrees(yawRad);
                const float eyeY =
                    enemy.y + 1.25f * def.scale *
                                  std::max(0.25f, enemy.sizeScale);
                const float targetY = targetPos.y + targetCenterY;
                const float lookY = targetY - eyeY;
                enemy.pitch = glm::degrees(std::atan2(lookY, aimDist));
            }
        }

        // Gait animation follows the actual movement done this frame.
        const float invDt = deltaTime > 0.0001f ? 1.0f / deltaTime : 0.0f;
        enemy.anim.advance(deltaTime,
                           (enemy.x - before.x) * invDt, 0.0f,
                           (enemy.z - before.z) * invDt, true);
    }
}

// ---------------------------------------------------------------------------
// Supply drops / cargo plane
// ---------------------------------------------------------------------------

bool Game::canOrderSupplyItem(economy::Item item) const {
    if (item == economy::ITEM_NONE) return false;
    if (!weapon_defs::itemAllowedInMode(static_cast<int>(item),
                                        static_cast<int>(currentGameMode))) {
        return false;
    }
    for (const SupplyDrop& pending : supplyDrops) {
        if (pending.active && pending.payload == SupplyDrop::PAYLOAD_ITEM &&
            pending.item == item) {
            return false;   // already on its way
        }
    }

    const int grenadeTypes = (hasHEGrenade_ ? 1 : 0) + (hasFlashbang_ ? 1 : 0) +
                             (hasAPMine_ ? 1 : 0) + (hasSmokeGrenade_ ? 1 : 0);
    switch (item) {
        case economy::ITEM_KEVLAR:              return armor_ < 100;
        case economy::ITEM_DEFUSE_KIT:          return !defuseKit_;
        case economy::ITEM_PRIMARY_SHOTGUN:     return !hasPrimaryShotgun_;
        case economy::ITEM_PRIMARY_SNIPER:      return !hasPrimarySniper_;
        case economy::ITEM_PRIMARY_RPG:         return !hasPrimaryRpg_;
        case economy::ITEM_PRIMARY_GATLING:     return !hasPrimaryGatling_;
        case economy::ITEM_PRIMARY_FLAMETHROWER:return !hasPrimaryFlamethrower_;
        case economy::ITEM_PRIMARY_GRENADE_LAUNCHER:
            return !hasPrimaryGrenadeLauncher_;
        case economy::ITEM_SIDEARM_PISTOL:      return hasProPistol_;  // swap back
        case economy::ITEM_SIDEARM_PRO_PISTOL:  return !hasProPistol_;
        case economy::ITEM_MELEE_KNIFE:         return meleeWeapon_ != KNIFE;
        case economy::ITEM_MELEE_AXE:           return meleeWeapon_ != BATTLE_AXE;
        case economy::ITEM_MELEE_MACE:          return meleeWeapon_ != MACE;
        case economy::ITEM_MELEE_LUNGE:         return meleeWeapon_ != LUNGE_MINE;
        case economy::ITEM_MELEE_SHIELD:        return meleeWeapon_ != SHIELD;
        case economy::ITEM_HE_GRENADE:
            return !hasHEGrenade_ && grenadeTypes < roleGrenadeTypeLimit();
        case economy::ITEM_FLASHBANG:
            return !hasFlashbang_ && grenadeTypes < roleGrenadeTypeLimit();
        case economy::ITEM_GRENADE_AP_MINE:
            return !hasAPMine_ && grenadeTypes < roleGrenadeTypeLimit();
        case economy::ITEM_SMOKE_GRENADE:
            return !hasSmokeGrenade_ && grenadeTypes < roleGrenadeTypeLimit();
        default: break;
    }

    const int ammoId = weapon_defs::itemAmmoType(static_cast<int>(item));
    if (ammoId >= 0) {
        return weapon_defs::ammoAllowedForWeapon(static_cast<int>(currentWeapon), ammoId) &&
               weaponAmmo(currentWeapon) != static_cast<ammo::Type>(ammoId);
    }
    return false;
}

bool Game::canOrderSupplyAmmo(WeaponType weapon, economy::Item item) const {
    const int type = weapon_defs::itemAmmoType(static_cast<int>(item));
    if (type < 0) return false;
    const int weaponId = static_cast<int>(weapon);
    if (!weaponOwned(weapon)) return false;
    if (!weapon_defs::ammoAllowedForWeapon(weaponId, type)) return false;
    if (!weapon_defs::ammoAllowedInMode(type, static_cast<int>(currentGameMode)))
        return false;
    if (weaponAmmo(weapon) == static_cast<ammo::Type>(type)) return false;
    for (const SupplyDrop& pending : supplyDrops) {
        if (pending.active && pending.payload == SupplyDrop::PAYLOAD_AMMO &&
            pending.weapon == weapon && pending.item == item) {
            return false;
        }
    }
    return true;
}

bool Game::canQueueSupplyDrop() const {
    for (const SupplyDrop& drop : supplyDrops)
        if (!drop.active) return true;
    return false;
}

bool Game::queueSupplyDrop(SupplyDrop drop) {
    SupplyDrop* slot = nullptr;
    for (SupplyDrop& candidate : supplyDrops) {
        if (!candidate.active) { slot = &candidate; break; }
    }
    if (!slot) return false;

    // Crate lands a few metres from the player so it is quick to collect
    // automatically when it touches down.
    const float angle = random01() * 6.2831853f;
    const float distance = 3.0f + random01() * 2.5f;
    glm::vec3 landing = playerPos + glm::vec3(std::cos(angle) * distance, 0.0f,
                                              std::sin(angle) * distance);
    placeAtSafePosition(landing, 2.5f);

    drop.active = true;
    drop.landed = false;
    drop.delivered = false;
    drop.position = landing + glm::vec3(0.0f, 16.0f, 0.0f);
    drop.velocity = glm::vec3((random01() - 0.5f) * 1.6f, -2.0f,
                              (random01() - 0.5f) * 1.6f);
    drop.life = 0.0f;
    *slot = drop;

    // Fly-by cue over the drop area.
    const float flightAngle = random01() * 6.2831853f;
    const glm::vec3 dir(std::cos(flightAngle), 0.0f, std::sin(flightAngle));
    supplyPlane_.active = true;
    supplyPlane_.position = landing + glm::vec3(0.0f, 24.0f, 0.0f) - dir * 34.0f;
    supplyPlane_.velocity = dir * 22.0f;
    supplyPlane_.life = 3.3f;

    undeadOrderFlash_ = 1.0f;
    playUiSound("supply_radio");
    playSoundEffect("supply_plane", supplyPlane_.position, 0.9f);

    std::cout << "[Undead] Supply drop inbound at (" << landing.x << ", "
              << landing.y << ", " << landing.z << ")" << std::endl;
    return true;
}

void Game::updateSupplyDrops(float deltaTime) {
    if (supplyPlane_.active) {
        supplyPlane_.position += supplyPlane_.velocity * deltaTime;
        supplyPlane_.life -= deltaTime;
        if (supplyPlane_.life <= 0.0f) supplyPlane_.active = false;
    }

    for (SupplyDrop& drop : supplyDrops) {
        if (!drop.active) continue;

        if (drop.landed) {
            // Landed crates stay on the floor waiting for the player to walk
            // up and open them (E); after opening they linger briefly as an
            // opened prop before despawning.
            drop.life -= deltaTime;
            if (drop.life <= 0.0f) drop.active = false;
            continue;
        }

        // Parachute physics: gravity opposed by linear drag (terminal speed
        // ~3.8 m/s) plus a little horizontal drift that decays as well.
        constexpr float kGravity = 9.8f;
        constexpr float kDrag = 2.6f;
        drop.velocity.y -= kGravity * deltaTime;
        drop.velocity *= std::exp(-kDrag * deltaTime);
        drop.position += drop.velocity * deltaTime;

        float floorY = 0.0f;
        bool hasFloor = false;
        if (currentMap) {
            hasFloor = currentMap->getFloorBelow(
                glm::vec3(drop.position.x, drop.position.y + 0.5f, drop.position.z),
                0.4f, 60.0f, floorY);
        } else {
            floorY = 0.0f;
            hasFloor = true;
        }

        constexpr float kCrateHalfHeight = 0.35f;
        if (hasFloor && drop.position.y <= floorY + kCrateHalfHeight) {
            drop.position.y = floorY + kCrateHalfHeight;
            drop.velocity = glm::vec3(0.0f);
            drop.landed = true;
            drop.life = kSupplyCrateIdleSeconds;
            playSoundEffect("land", drop.position, 0.8f);
            std::cout << "[Undead] Supply crate landed at ("
                      << drop.position.x << ", " << drop.position.y << ", "
                      << drop.position.z << ") - open it with E" << std::endl;
        }
    }
}

bool Game::hasNearbySupplyCrate() const {
    if (!isUndeadMode()) return false;
    for (const SupplyDrop& drop : supplyDrops) {
        if (!drop.active || !drop.landed || drop.delivered) continue;
        const float dx = drop.position.x - playerPos.x;
        const float dz = drop.position.z - playerPos.z;
        if (dx * dx + dz * dz <= kSupplyCrateInteractRange * kSupplyCrateInteractRange &&
            std::abs(drop.position.y - playerPos.y) <= 2.5f) {
            return true;
        }
    }
    return false;
}

bool Game::openNearbySupplyCrate() {
    if (!isUndeadMode()) return false;
    SupplyDrop* best = nullptr;
    float bestDist = kSupplyCrateInteractRange;
    for (SupplyDrop& drop : supplyDrops) {
        if (!drop.active || !drop.landed || drop.delivered) continue;
        const float dx = drop.position.x - playerPos.x;
        const float dz = drop.position.z - playerPos.z;
        const float dist = std::sqrt(dx * dx + dz * dz);
        if (dist > bestDist || std::abs(drop.position.y - playerPos.y) > 2.5f) continue;
        bestDist = dist;
        best = &drop;
    }
    if (!best) return false;

    bool applied = false;
    switch (best->payload) {
        case SupplyDrop::PAYLOAD_ITEM:
            applied = applyBuyItem(best->item, true);
            break;
        case SupplyDrop::PAYLOAD_UPGRADE:
            applied = applyWeaponUpgrade(best->weapon, best->upgrade, true);
            break;
        case SupplyDrop::PAYLOAD_AMMO:
            applied = applyAmmoPurchase(best->weapon, best->item, true);
            break;
    }
    best->delivered = true;
    best->life = kSupplyCrateOpenFadeSeconds;
    if (applied) {
        playUiSound("pickup");
        playSoundEffect("supply_open", best->position, 0.85f);
        std::cout << "[Undead] Supply crate opened" << std::endl;
    } else {
        playUiSound("ui_select");
        std::cout << "[Undead] Supply crate payload could not be applied"
                  << std::endl;
    }
    return true;
}

void Game::renderSupplyDrops() {
    if (supplyPlane_.active) {
        const glm::vec3 pos = supplyPlane_.position;
        const float yaw = glm::degrees(std::atan2(supplyPlane_.velocity.z,
                                                  supplyPlane_.velocity.x));
        glm::mat4 root = glm::translate(glm::mat4(1.0f), pos);
        root = glm::rotate(root, glm::radians(-yaw), glm::vec3(0.0f, 1.0f, 0.0f));

        auto part = [&](const glm::vec3& offset, const glm::vec3& size,
                        const glm::vec3& color) {
            glm::mat4 m = glm::translate(root, offset);
            m = glm::scale(m, size);
            renderer.drawCube(m, color);
        };
        const glm::vec3 body(0.28f, 0.33f, 0.30f);
        const glm::vec3 light(0.42f, 0.46f, 0.42f);
        part(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(4.8f, 0.72f, 1.05f), body);
        part(glm::vec3(0.0f, 0.05f, 0.0f), glm::vec3(1.4f, 0.20f, 6.4f), body);
        part(glm::vec3(-2.0f, 0.55f, 0.0f), glm::vec3(0.85f, 1.20f, 0.14f), light);
        part(glm::vec3(-1.8f, 0.15f, 0.0f), glm::vec3(0.9f, 0.14f, 2.4f), light);
        part(glm::vec3(2.35f, 0.02f, 0.0f), glm::vec3(0.35f, 0.52f, 0.82f), light);
    }

    for (const SupplyDrop& drop : supplyDrops) {
        if (!drop.active) continue;

        // Wooden crate with dark straps.
        auto box = [&](const glm::vec3& offset, const glm::vec3& size,
                       const glm::vec3& color) {
            glm::mat4 m = glm::translate(glm::mat4(1.0f), drop.position + offset);
            m = glm::scale(m, size);
            renderer.drawCube(m, color);
        };
        const glm::vec3 wood(0.44f, 0.29f, 0.15f);
        const glm::vec3 strap(0.20f, 0.18f, 0.15f);
        box(glm::vec3(0.0f), glm::vec3(0.72f, 0.62f, 0.72f), wood);
        box(glm::vec3(0.0f), glm::vec3(0.78f, 0.12f, 0.10f), strap);
        box(glm::vec3(0.0f), glm::vec3(0.10f, 0.12f, 0.78f), strap);

        if (drop.landed && !drop.delivered) {
            // Unopened landed crate: bright marker so it is easy to find and
            // reads as interactive from a distance.
            box(glm::vec3(0.0f, 0.28f, 0.0f), glm::vec3(0.18f, 0.16f, 0.18f),
                glm::vec3(0.95f, 0.78f, 0.20f));
            box(glm::vec3(0.30f, 0.02f, 0.30f), glm::vec3(0.07f, 0.50f, 0.07f),
                glm::vec3(0.45f, 0.90f, 0.42f));
        }

        if (!drop.landed) {
            // Canopy above the crate and four simple suspension lines.
            const glm::vec3 canopy = drop.position + glm::vec3(0.0f, 2.0f, 0.0f);
            auto chute = [&](const glm::vec3& offset, const glm::vec3& size,
                             const glm::vec3& color) {
                glm::mat4 m = glm::translate(glm::mat4(1.0f), canopy + offset);
                m = glm::scale(m, size);
                renderer.drawCube(m, color);
            };
            chute(glm::vec3(0.0f), glm::vec3(2.1f, 0.14f, 1.3f), glm::vec3(0.88f, 0.86f, 0.80f));
            chute(glm::vec3(0.0f), glm::vec3(0.45f, 0.18f, 1.36f), glm::vec3(0.78f, 0.20f, 0.16f));
            chute(glm::vec3(0.0f), glm::vec3(2.16f, 0.18f, 0.30f), glm::vec3(0.78f, 0.20f, 0.16f));
            for (int c = 0; c < 4; ++c) {
                const float sx = (c & 1) ? 0.27f : -0.27f;
                const float sz = (c & 2) ? 0.27f : -0.27f;
                const glm::vec3 topOffset(sx * 2.5f, 1.85f, sz * 1.7f);
                const glm::vec3 bottomOffset(sx, 0.32f, sz);
                const glm::vec3 mid = (topOffset + bottomOffset) * 0.5f;
                glm::mat4 m = glm::translate(glm::mat4(1.0f), drop.position + mid);
                m = glm::scale(m, glm::vec3(0.022f, 1.25f, 0.022f));
                renderer.drawCube(m, glm::vec3(0.72f, 0.72f, 0.68f));
            }
        }
    }
}
