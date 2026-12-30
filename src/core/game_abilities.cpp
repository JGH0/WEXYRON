/**
 * @file game_abilities.cpp
 * @brief PvP class signature abilities and role-specific shop effects
 *
 * Every role in roles.hpp owns one rebindable ability on its AGENT ABILITIES
 * key plus a small class shop column in the buy menu. The shared tables in
 * roles.hpp / economy.hpp define ids and prices; this file owns the local
 * gameplay simulation: timed buffs, deployable gadgets, buildable walls and
 * the airstrike / healing / trap effects.
 */

#include "game.hpp"
#include "../game/local_bots.hpp"
#include "../ui/ui_helpers.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <glm/gtc/matrix_transform.hpp>

namespace {

constexpr float kAirstrikeCooldown = 24.0f;
constexpr float kPeriscopeDuration = 8.0f;
constexpr float kPeriscopeCooldown = 14.0f;
constexpr float kRushDuration = 4.0f;
constexpr float kRushCooldown = 14.0f;
constexpr float kBulwarkDuration = 6.0f;
constexpr float kBulwarkCooldown = 20.0f;
constexpr float kSteadyDuration = 6.0f;
constexpr float kSteadyCooldown = 16.0f;
constexpr float kHealStationDuration = 22.0f;
constexpr float kHealStationRadius = 4.5f;
constexpr float kHealStationCooldown = 16.0f;
constexpr float kSensorDuration = 20.0f;
constexpr float kSensorRadius = 8.5f;
constexpr float kSensorCooldown = 16.0f;
constexpr float kScoutDroneDuration = 15.0f;
constexpr float kScoutDroneRadius = 9.5f;
constexpr float kScoutDroneCooldown = 12.0f;
constexpr float kBreachFuse = 1.6f;
constexpr float kDecoyDuration = 9.0f;

float abilityRand01() {
    return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
}

glm::vec3 horizontalForward(float yawDeg) {
    const float r = glm::radians(yawDeg);
    return glm::vec3(std::cos(r), 0.0f, std::sin(r));
}

glm::vec3 dropToFloor(const glm::vec3& p, const Map* map) {
    if (!map) return p;
    const glm::vec3 probe(p.x, p.y + 1.2f, p.z);
    float floorY = p.y;
    if (map->getFloorBelow(probe, 0.35f, 25.0f, floorY)) {
        return glm::vec3(p.x, floorY, p.z);
    }
    return p;
}

} // namespace

// ---------------------------------------------------------------------------
// Role ability helpers
// ---------------------------------------------------------------------------

bool Game::roleAbilityAvailable() const {
    return roleSelectionEnabled() && roles::valid(localRole_) &&
           !isUndeadMode() && !isDead && !spectatorMode && gameInProgress_;
}

bool Game::periscopeActive() const {
    return roleSelectionEnabled() && localRole_ == roles::SNIPER &&
           periscopeTime_ > 0.0f;
}

bool Game::roleSteadyAimActive() const {
    return roleSelectionEnabled() && localRole_ == roles::MARKSMAN &&
           abilityBuffTime_ > 0.0f;
}

float Game::roleIncomingDamageScale() const {
    if (!roleSelectionEnabled() || !roles::valid(localRole_)) return 1.0f;
    float scale = 1.0f;
    if (localRole_ == roles::JUGGERNAUT) {
        if (abilityBuffTime_ > 0.0f) scale *= 0.40f;   // BULWARK
        if (hasRoleItem(economy::ITEM_ROLE_JUGGERNAUT_ARMOR)) scale *= 0.85f;
    }
    return scale;
}

float Game::roleExplosiveSelfDamageScale() const {
    if (!roleSelectionEnabled() || !roles::valid(localRole_)) return 1.0f;
    if (localRole_ == roles::BREACHER || localRole_ == roles::GRENADIER)
        return 0.5f;
    return 1.0f;
}

int Game::roleAbilityUsesLeft() const {
    if (!roleSelectionEnabled() || !roles::valid(localRole_)) return -1;
    switch (localRole_) {
        case roles::ENGINEER:
            return (hasRoleItem(economy::ITEM_ROLE_MOUNTED_50CAL) &&
                    engineer50calUsed_ < 1) ? 1 : -1;
        case roles::BREACHER: {
            const int total = 2 + (hasRoleItem(economy::ITEM_ROLE_BREACH_CHARGES) ? 2 : 0);
            return std::max(0, total - breachChargesUsed_);
        }
        case roles::RECON: {
            if (!hasRoleItem(economy::ITEM_ROLE_TARGET_DESIGNATOR)) return -1;
            const int left = std::max(0, 2 - reconDesignatorUsed_);
            return left > 0 ? left : -1;   // falls back to the sensor
        }
        case roles::DRONE_OPERATOR: {
            int left = 0;
            if (hasRoleItem(economy::ITEM_ROLE_KAMIKAZE_DRONE) && kamikazeUsed_ < 1) ++left;
            if (hasRoleItem(economy::ITEM_ROLE_EMP_DRONE) && empUsed_ < 1) ++left;
            // The scout drone is always available between payload launches.
            return left > 0 ? left : -1;
        }
        case roles::SABOTEUR: {
            const int traps = 2 + (hasRoleItem(economy::ITEM_ROLE_EXTRA_TRAPS) ? 2 : 0);
            int left = std::max(0, traps - saboteurTrapsUsed_);
            if (hasRoleItem(economy::ITEM_ROLE_DECOY))
                left += std::max(0, 2 - saboteurDecoysUsed_);
            return left;
        }
        default:
            return -1;
    }
}

void Game::clearRoleItemsForNewMatch() {
    roleItems_ = 0;
    roleItemsRole_ = 0;
    for (uint16_t& mask : roleGrantedUpgrades_) mask = 0;
    resetRoleAbilityState(true);
}

void Game::resetRoleAbilityState(bool clearPurchases) {
    if (clearPurchases) {
        roleItems_ = 0;
        roleItemsRole_ = 0;
    }
    if (networkClient && networkClient->isConnected() && localDroneIndex_ >= 0 &&
        localDroneIndex_ < MAX_ABILITY_GADGETS &&
        abilityGadgets_[localDroneIndex_].active) {
        sendDroneStateForGadget(abilityGadgets_[localDroneIndex_], false, false);
    }
    localDroneIndex_ = -1;
    pilotedGadget_ = -1;
    preDroneYaw_ = 0.0f;
    preDronePitch_ = 0.0f;
    droneNetSendTimer_ = 0.0f;
    closeDroneRemote();
    abilityCooldown_ = 0.0f;
    abilityBuffTime_ = 0.0f;
    periscopeTime_ = 0.0f;
    grenadeLauncherCooldown_ = 0.0f;
    strongAirstrikeUsed_ = 0;
    engineer50calUsed_ = 0;
    reviveStimUsed_ = 0;
    reconDesignatorUsed_ = 0;
    breachChargesUsed_ = 0;
    saboteurTrapsUsed_ = 0;
    saboteurDecoysUsed_ = 0;
    kamikazeUsed_ = 0;
    empUsed_ = 0;
    for (AbilityGadget& gadget : abilityGadgets_) gadget = AbilityGadget{};
    clearDynamicWalls();
}

glm::vec3 Game::abilityAimPoint(float maxDistance) const {
    // Target the ground ahead along the player's horizontal facing. Using the
    // pitched camera ray made a downward glance drop an airstrike at your own
    // feet; flattening the direction keeps the strike / placement in front.
    glm::vec3 dir = camera.Front;
    dir.y = 0.0f;
    if (glm::length(dir) < 0.0001f) {
        dir = horizontalForward(camera.Yaw);
    }
    dir = glm::normalize(dir);

    const glm::vec3 origin = camera.Position;
    float hitDistance = maxDistance;
    if (currentMap) {
        for (const MapBlock& block : currentMap->getCollisionBlocks()) {
            if (!block.solid) continue;
            const MapBlockRayHit hit =
                intersectMapBlockRay(block, origin, dir, maxDistance);
            if (hit.hit && hit.distance > 1.2f && hit.distance < hitDistance) {
                hitDistance = std::max(1.2f, hit.distance - 0.25f);
            }
        }
    }
    glm::vec3 point = origin + dir * hitDistance;
    // Prefer the real floor under the target so deployables sit on the ground.
    point = dropToFloor(point, currentMap);
    return point;
}

bool Game::spawnAbilityGadget(const AbilityGadget& gadget) {
    lastSpawnedGadget_ = -1;
    for (int i = 0; i < MAX_ABILITY_GADGETS; ++i) {
        AbilityGadget& slot = abilityGadgets_[i];
        if (slot.active) continue;
        slot = gadget;
        slot.active = true;
        lastSpawnedGadget_ = i;
        return true;
    }
    return false;
}

bool Game::pilotingDrone() const {
    return pilotedGadget_ >= 0 && pilotedGadget_ < MAX_ABILITY_GADGETS &&
           abilityGadgets_[pilotedGadget_].active &&
           !abilityGadgets_[pilotedGadget_].remote;
}

bool Game::roleAbilityKeyDown() const {
    if (!roleSelectionEnabled() || !roles::valid(localRole_)) return false;
    const int key = keyBindings.agentAbility[localRole_];
    if (key < 0) return false;
    return settings::isMouseBinding(key) ? bindingDown(key)
                                         : debugKeyDownForTest(key);
}

void Game::markReconTarget(const glm::vec3& position) {
    if (!roleSelectionEnabled() || localRole_ != roles::RECON) return;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy& enemy = enemies[i];
        if (!enemy.active || !enemy.alive) continue;
        const glm::vec3 feet(enemy.x, enemy.y, enemy.z);
        if (glm::length(feet - position) > 1.2f) continue;
        enemy.forcedRevealTimer = std::max(enemy.forcedRevealTimer, 3.0f);
        if (enemy.revealBlinkTime < 0.0f) enemy.revealBlinkTime = 0.0f;
        break;
    }
}

void Game::healLocalPlayer(float amount) {
    if (isDead || amount <= 0.0f) return;
    if (opInfiniteHealth_) {
        playerHealth = playerMaxHealth;
        return;
    }
    playerHealth = std::min(playerMaxHealth, playerHealth + amount);
}

void Game::spawnAbilityBlast(const glm::vec3& position, float radius,
                             float damage, float selfScale, bool shaped) {
    const float r = std::max(0.5f, radius);
    const float dmg = std::max(1.0f, damage);

    playSoundEffect("explosion", position, 1.0f);
    pushSmokeFromBlast(position, r * 2.4f, 11.0f);

    for (Explosion& explosion : explosions) {
        if (explosion.active) continue;
        explosion.position = position;
        explosion.scale = 0.5f;
        explosion.maxScale = std::max(2.5f, r * 0.75f);
        explosion.lifetime = 0.5f;
        explosion.active = true;
        explosion.color = shaped ? glm::vec3(1.0f, 0.75f, 0.15f)
                                 : glm::vec3(1.0f, 0.25f, 0.08f);
        break;
    }

    // Undead / practice enemies.
    for (int j = 0; j < MAX_ENEMIES; ++j) {
        if (!enemies[j].active || !enemies[j].alive) continue;
        const glm::vec3 enemyFeet(enemies[j].x, enemies[j].y, enemies[j].z);
        const float enemyHeight =
            bodyHeight *
            (isUndeadMode() ? undead::def(enemies[j].undeadKind).scale : 1.0f) *
            std::max(0.25f, enemies[j].sizeScale);
        if (distanceToBody(position, enemyFeet, enemyHeight) >= r) continue;
        float scaleMult = 1.0f;
        if (isUndeadMode() || enemies[j].undeadActor) {
            scaleMult = undeadIncomingDamageScale(
                enemies[j], UNDEAD_DMG_EXPLOSION, glm::vec3(0.0f));
        }
        applyEnemyDamage(enemies[j], dmg * scaleMult);
    }

    // Vehicles and other bodies.
    applyExplosionToVehicles(position, r, dmg, ammo::FMJ);
    if ((networkClient && networkClient->isConnected()) || localBots_) {
        checkExplosionRemoteCollision(position, r, dmg, ammo::FMJ);
    }

    // Local player (self-damage scales down; friendly abilities pass 0).
    if (selfScale > 0.0f && !isDead) {
        const float selfDistance = distanceToStanceBody(
            position, playerPos, camera.Yaw, static_cast<uint8_t>(stance_));
        if (selfDistance < r) {
            const float localDamage =
                dmg * selfScale * roleExplosiveSelfDamageScale();
            if (localDamage > 0.0f) {
                applyPlayerDamage(localDamage, ammo::FMJ);
                damageEffectTime = std::max(damageEffectTime, 1.0f);
            }
        }
    }

    // Damage buildable walls (shaped charges break them much faster).
    for (int i = 0; i < MAX_DYNAMIC_WALLS; ++i) {
        DynamicWall& wall = dynamicWalls_[i];
        if (!wall.active) continue;
        const float distance = glm::length(wall.position - position);
        if (distance > r + 1.4f) continue;
        const float wallDamage = dmg * (shaped ? 3.0f : 0.55f);
        wall.health -= wallDamage;
        if (wall.health <= 0.0f) {
            removeDynamicWall(i);
        }
    }
}

bool Game::placeDynamicWall(const glm::vec3& position, float yaw) {
    if (!currentMap) return false;
    int slot = -1;
    for (int i = 0; i < MAX_DYNAMIC_WALLS; ++i) {
        if (!dynamicWalls_[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        // Replace the wall closest to expiring.
        float oldest = 1.0e9f;
        for (int i = 0; i < MAX_DYNAMIC_WALLS; ++i) {
            if (dynamicWalls_[i].lifetime < oldest) {
                oldest = dynamicWalls_[i].lifetime;
                slot = i;
            }
        }
        if (slot < 0) return false;
        removeDynamicWall(slot);
    }

    const glm::vec3 scale(2.6f, 2.4f, 0.35f);
    const glm::vec3 centre(position.x, position.y + scale.y * 0.5f, position.z);
    MapBlock block(centre, scale, 2, 2, true, glm::vec3(0.48f, 0.38f, 0.28f),
                   yaw, 0.0f);
    currentMap->addBlock(block);
    DynamicWall& wall = dynamicWalls_[slot];
    wall.active = true;
    wall.position = centre;
    wall.scale = scale;
    wall.rotation = yaw;
    wall.health = 140.0f;
    wall.lifetime = 35.0f;
    renderer.buildWorld(currentMap);
    playSoundEffect("bullet_impact", centre, 0.7f);
    return true;
}

void Game::removeDynamicWall(int index) {
    if (index < 0 || index >= MAX_DYNAMIC_WALLS) return;
    DynamicWall& wall = dynamicWalls_[index];
    if (!wall.active) return;
    if (currentMap) {
        currentMap->deleteBlockExact(wall.position, wall.scale,
                                     wall.rotation, 0.0f, 0.2f);
    }
    wall = DynamicWall{};
    if (currentMap) renderer.buildWorld(currentMap);
}

void Game::clearDynamicWalls() {
    bool any = false;
    for (DynamicWall& wall : dynamicWalls_) {
        if (!wall.active) continue;
        if (currentMap) {
            currentMap->deleteBlockExact(wall.position, wall.scale,
                                         wall.rotation, 0.0f, 0.2f);
        }
        wall = DynamicWall{};
        any = true;
    }
    if (any && currentMap) renderer.buildWorld(currentMap);
}

// ---------------------------------------------------------------------------
// Passive weapons + role shop
// ---------------------------------------------------------------------------

void Game::applyRolePassiveWeapons(bool refill) {
    const bool roleActive = roleSelectionEnabled() && roles::valid(localRole_);
    const bool assaulter = roleActive && localRole_ == roles::ASSAULTER;
    const bool marksman = roleActive && localRole_ == roles::MARKSMAN;
    const float reloadScale = marksman ? 0.75f : 1.0f;
    const float reserveScale = assaulter ? 1.5f : 1.0f;

    const WeaponType guns[] = {PISTOL, PRO_PISTOL, PUMP_SHOTGUN, SNIPER,
                               RPG, GATLING_GUN, FLAMETHROWER,
                               GRENADE_LAUNCHER};
    for (WeaponType gun : guns) {
        Weapon* weapon = weaponInstance(gun);
        if (!weapon) continue;
        weapon->setReloadSpeedScale(reloadScale);
        weapon->setReserveCapacityScale(reserveScale);
    }

    if (assaulter) {
        // "Extended magazine on all non one-shot weapons" — automatic class
        // identity, not a purchased attachment.
        const WeaponType autoGuns[] = {PISTOL, PRO_PISTOL, PUMP_SHOTGUN,
                                       GATLING_GUN, FLAMETHROWER};
        for (WeaponType gun : autoGuns) {
            const int id = static_cast<int>(gun);
            if ((weapon_defs::upgradeMaskForWeapon(id) &
                 weapon_defs::UPG_EXTENDED_MAG) == 0) continue;
            if ((weaponUpgrades_[id] & weapon_defs::UPG_DRUM_MAG) != 0) continue;
            if ((weaponUpgrades_[id] & weapon_defs::UPG_EXTENDED_MAG) == 0) {
                weaponUpgrades_[id] =
                    static_cast<uint16_t>(weaponUpgrades_[id] |
                                          weapon_defs::UPG_EXTENDED_MAG);
                roleGrantedUpgrades_[id] = static_cast<uint16_t>(
                    roleGrantedUpgrades_[id] | weapon_defs::UPG_EXTENDED_MAG);
            }
        }
        applyWeaponUpgrades();
    } else {
        // Leaving the Assaulter removes only the free magazines; purchased
        // attachments stay on the weapons.
        bool changed = false;
        for (int id = 0; id < weapon_defs::kWeaponCount; ++id) {
            if ((roleGrantedUpgrades_[id] & weapon_defs::UPG_EXTENDED_MAG) == 0)
                continue;
            weaponUpgrades_[id] = static_cast<uint16_t>(
                weaponUpgrades_[id] & ~weapon_defs::UPG_EXTENDED_MAG);
            roleGrantedUpgrades_[id] = static_cast<uint16_t>(
                roleGrantedUpgrades_[id] & ~weapon_defs::UPG_EXTENDED_MAG);
            changed = true;
        }
        if (changed) applyWeaponUpgrades();
    }

    // Refill after capacity/scale changes so a larger Assaulter mag starts
    // full instead of at the old magazine size.
    if (refill) {
        for (WeaponType gun : guns) {
            if (weaponOwned(gun)) {
                if (Weapon* weapon = weaponInstance(gun)) weapon->refill();
            }
        }
    }
}

bool Game::applyRoleShopUpgrade(economy::Item item) {
    switch (item) {
        case economy::ITEM_ROLE_THERMAL_SCOPE:
            if (!weaponOwned(SNIPER)) return false;
            weaponUpgrades_[static_cast<int>(SNIPER)] = static_cast<uint16_t>(
                weaponUpgrades_[static_cast<int>(SNIPER)] |
                weapon_defs::UPG_THERMAL_SCOPE);
            applyWeaponUpgrades();
            return true;
        case economy::ITEM_ROLE_DRUM_MAGS: {
            const WeaponType guns[] = {PISTOL, PRO_PISTOL, SNIPER};
            bool changed = false;
            for (WeaponType gun : guns) {
                const int id = static_cast<int>(gun);
                if (!weaponOwned(gun)) continue;
                uint16_t mask = weaponUpgrades_[id];
                mask = static_cast<uint16_t>(
                    (mask & ~weapon_defs::UPG_EXTENDED_MAG) |
                    weapon_defs::UPG_DRUM_MAG);
                weaponUpgrades_[id] = mask;
                changed = true;
            }
            if (!changed) return false;
            applyWeaponUpgrades();
            return true;
        }
        case economy::ITEM_ROLE_APHE_ROUNDS:
            if (!weaponOwned(SNIPER)) return false;
            setWeaponAmmo(SNIPER, ammo::APHE);
            return true;
        case economy::ITEM_ROLE_JUGGERNAUT_ARMOR:
            armor_ = 100;
            return true;
        default:
            return true;
    }
}

bool Game::applyRoleShopItem(economy::Item item, bool free) {
    (void)free;
    if (!roleSelectionEnabled() || !roles::valid(localRole_)) return false;
    if (!roles::isRoleShopItem(localRole_, item)) return false;
    if (hasRoleItem(item)) return false;
    if (!applyRoleShopUpgrade(item)) return false;
    grantRoleItem(item);
    // Strong airstrike / class consumables refresh at the next life spawn.
    if (!isDead) {
        // Nothing extra: the used counters are reset per round in resetGame.
    }
    return true;
}

// ---------------------------------------------------------------------------
// Activation
// ---------------------------------------------------------------------------

bool Game::activateRoleAbility() {
    if (!roleAbilityAvailable()) return false;

    // Drone Operator: primary ability pulls up the handheld remote selector
    // (or toggles/resumes the active FPV drone).
    if (localRole_ == roles::DRONE_OPERATOR) {
        if (localDroneIndex_ >= 0 &&
            localDroneIndex_ < MAX_ABILITY_GADGETS &&
            abilityGadgets_[localDroneIndex_].active &&
            !abilityGadgets_[localDroneIndex_].remote) {
            if (pilotedGadget_ == localDroneIndex_) {
                exitDronePilot();
            } else {
                enterDronePilot(localDroneIndex_);
            }
            playUiSound("ui_select");
            return true;
        }
        if (abilityCooldown_ > 0.0f) {
            playDryFire();
            return false;
        }
        openDroneRemote();
        playUiSound("ui_select");
        return true;
    }

    if (abilityCooldown_ > 0.0f) {
        playDryFire();
        return false;
    }

    const float baseCooldown = [&]() -> float {
        switch (localRole_) {
            case roles::RADIO_OPERATOR: return kAirstrikeCooldown;
            case roles::SNIPER:         return kPeriscopeCooldown;
            case roles::ASSAULTER:      return kRushCooldown;
            case roles::JUGGERNAUT:     return kBulwarkCooldown;
            case roles::ENGINEER:       return 8.0f;
            case roles::MEDIC:          return kHealStationCooldown;
            case roles::RECON:          return kSensorCooldown;
            case roles::BREACHER:       return 0.8f;
            case roles::DRONE_OPERATOR: return 1.5f;
            case roles::GRENADIER:      return 0.3f;
            case roles::SABOTEUR:       return 0.8f;
            case roles::MARKSMAN:       return kSteadyCooldown;
            default:                    return 1.0f;
        }
    }();

    auto success = [&](float cooldown) {
        abilityCooldown_ = std::max(0.0f, cooldown);
        playUiSound("ui_select");
        return true;
    };

    switch (localRole_) {
        case roles::RADIO_OPERATOR: {
            AbilityGadget strike;
            strike.kind = AbilityGadget::AIRSTRIKE;
            // Air strikes land at a fixed ground distance ahead of the caller,
            // never on top of them because the camera looked down.
            strike.position = dropToFloor(
                playerPos + horizontalForward(camera.Yaw) * 14.0f, currentMap);
            const bool strong = hasRoleItem(economy::ITEM_ROLE_STRONG_AIRSTRIKE) &&
                                strongAirstrikeUsed_ < 1;
            if (strong) ++strongAirstrikeUsed_;
            strike.strong = strong;
            strike.timer = 1.6f;
            strike.interval = 0.28f;
            strike.radius = strong ? 7.5f : 5.5f;
            strike.strength = strong ? 135.0f : 90.0f;
            strike.blasts = strong ? 5 : 3;
            if (!spawnAbilityGadget(strike)) return false;
            return success(strong ? baseCooldown * 0.8f : baseCooldown);
        }
        case roles::SNIPER: {
            if (periscopeActive()) {
                periscopeTime_ = 0.0f;
                return success(2.0f);
            }
            periscopeTime_ = kPeriscopeDuration;
            return success(baseCooldown);
        }
        case roles::ASSAULTER: {
            abilityBuffTime_ = kRushDuration;
            return success(baseCooldown);
        }
        case roles::JUGGERNAUT: {
            abilityBuffTime_ = kBulwarkDuration;
            return success(baseCooldown);
        }
        case roles::ENGINEER: {
            const glm::vec3 forward = horizontalForward(camera.Yaw);
            glm::vec3 target = playerPos + forward * 2.6f;
            target = dropToFloor(target, currentMap);
            if (!placeDynamicWall(target, camera.Yaw)) {
                playDryFire();
                return false;
            }
            return success(baseCooldown);
        }
        case roles::MEDIC: {
            AbilityGadget station;
            station.kind = AbilityGadget::HEAL_STATION;
            const glm::vec3 forward = horizontalForward(camera.Yaw);
            station.position = dropToFloor(playerPos + forward * 2.2f, currentMap);
            station.timer = kHealStationDuration;
            station.interval = 1.0f;
            station.radius = hasRoleItem(economy::ITEM_ROLE_MEDKIT_UPGRADE)
                                 ? kHealStationRadius + 1.0f
                                 : kHealStationRadius;
            station.strength = hasRoleItem(economy::ITEM_ROLE_MEDKIT_UPGRADE)
                                   ? 12.0f : 8.0f;
            if (!spawnAbilityGadget(station)) return false;
            return success(baseCooldown);
        }
        case roles::RECON: {
            AbilityGadget sensor;
            sensor.kind = AbilityGadget::MOTION_SENSOR;
            const glm::vec3 forward = horizontalForward(camera.Yaw);
            sensor.position = dropToFloor(playerPos + forward * 1.8f, currentMap);
            sensor.timer = kSensorDuration;
            sensor.interval = 1.4f;
            sensor.radius = kSensorRadius;
            if (!spawnAbilityGadget(sensor)) return false;
            return success(baseCooldown);
        }
        case roles::BREACHER: {
            const int total = 2 + (hasRoleItem(economy::ITEM_ROLE_BREACH_CHARGES) ? 2 : 0);
            if (breachChargesUsed_ >= total) {
                playDryFire();
                return false;
            }
            AbilityGadget charge;
            charge.kind = AbilityGadget::BREACH_CHARGE;
            charge.position = abilityAimPoint(4.0f);
            charge.timer = kBreachFuse;
            charge.radius = hasRoleItem(economy::ITEM_ROLE_SHAPED_CHARGE) ? 6.0f : 4.2f;
            charge.strength = hasRoleItem(economy::ITEM_ROLE_SHAPED_CHARGE) ? 150.0f : 85.0f;
            charge.shaped = hasRoleItem(economy::ITEM_ROLE_SHAPED_CHARGE);
            if (!spawnAbilityGadget(charge)) return false;
            ++breachChargesUsed_;
            return success(baseCooldown);
        }
        case roles::DRONE_OPERATOR:
            return launchRoleDroneKind(droneRemoteSelection_);
        case roles::GRENADIER: {
            grenadeAimArc_ = !grenadeAimArc_;
            return success(0.3f);
        }
        case roles::SABOTEUR: {
            const int trapLimit = 2 + (hasRoleItem(economy::ITEM_ROLE_EXTRA_TRAPS) ? 2 : 0);
            if (saboteurTrapsUsed_ < trapLimit) {
                int slot = -1;
                for (int i = 0; i < MAX_PLACED_MINES; ++i) {
                    if (!placedMines[i].active) { slot = i; break; }
                }
                if (slot < 0) {
                    playDryFire();
                    return false;
                }
                glm::vec3 target = abilityAimPoint(3.5f);
                target = dropToFloor(target, currentMap);
                PlacedMine& mine = placedMines[slot];
                mine = PlacedMine{};
                mine.position = target;
                mine.armTimer = 0.7f;
                mine.active = true;
                mine.owner = 0;
                mine.abilityTrip = true;
                mine.blastDamage = 90.0f;
                mine.blastRadius = 4.6f;
                ++saboteurTrapsUsed_;
                return success(baseCooldown);
            }
            playDryFire();
            return false;
        }
        case roles::MARKSMAN: {
            abilityBuffTime_ = kSteadyDuration;
            return success(baseCooldown);
        }
        default:
            return false;
    }
}

// ---------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------

void Game::updateRoleGadgets(float deltaTime) {
    const bool teamMode = currentGameMode == TEAM_VS_TEAM ||
                          currentGameMode == BOMB_DEFUSAL;
    for (int gi = 0; gi < MAX_ABILITY_GADGETS; ++gi) {
        AbilityGadget& gadget = abilityGadgets_[gi];
        if (!gadget.active) continue;

        const bool isDrone =
            gadget.kind == AbilityGadget::SCOUT_DRONE ||
            gadget.kind == AbilityGadget::KAMIKAZE_DRONE ||
            gadget.kind == AbilityGadget::EMP_DRONE;
        if (isDrone) {
            if (gadget.eventTimer > 0.0f) gadget.eventTimer -= deltaTime;

            // Positional rotor hum: other players (and the pilot quietly) hear
            // it fade in when they get close to the aircraft.
            gadget.humTimer -= deltaTime;
            if (gadget.humTimer <= 0.0f) {
                gadget.humTimer = 0.45f;
                const float distance =
                    glm::length(camera.Position - gadget.position);
                if (distance < 28.0f) {
                    const float baseVol =
                        pilotedGadget_ == gi ? 0.16f : 0.85f;
                    const float volume = baseVol *
                        std::clamp(1.0f - distance / 28.0f, 0.08f, 1.0f);
                    const float speed = std::min(glm::length(gadget.velocity), 15.0f);
                    playSoundEffect("drone_hum", gadget.position, volume,
                                    1.0f + speed * 0.015f);
                }
            }

            if (gadget.remote) {
                // Another client's authoritative drone: never simulate damage
                // or movement here; expire if its owner stops sending snapshots.
                if (gadget.eventTimer <= 0.0f) {
                    gadget = AbilityGadget{};
                    continue;
                }
                if (gadget.strength > 0.0f)
                    gadget.strength = std::max(0.0f, gadget.strength - deltaTime);
                if (gadget.kind == AbilityGadget::SCOUT_DRONE) {
                    gadget.interval -= deltaTime;
                    if (gadget.interval <= 0.0f) {
                        gadget.interval = 1.2f;
                        gadget.strength = 0.6f;
                    }
                }
                continue;
            }

            // Local drone battery / lifetime.
            gadget.timer -= deltaTime;
            if (gadget.timer <= 0.0f) {
                if (gadget.kind == AbilityGadget::KAMIKAZE_DRONE ||
                    gadget.kind == AbilityGadget::EMP_DRONE) {
                    detonateDrone(gi, false);
                } else {
                    destroyDrone(gi, false);
                }
                continue;
            }

            if (pilotedGadget_ == gi) {
                gadget.yaw = camera.Yaw;
                gadget.pitch = camera.Pitch;
                if (glm::length(gadget.velocity) > 0.01f) {
                    const glm::vec3 proposed =
                        gadget.position + gadget.velocity * deltaTime;
                    bool collided = false;
                    if (currentMap) {
                        const glm::vec3 half(0.18f);
                        if (currentMap->boxOverlapsBlock(proposed - half,
                                                         proposed + half)) {
                            collided = true;
                        }
                        const glm::vec3 dims = currentMap->getDimensions();
                        if (std::abs(proposed.x) > dims.x * 0.5f + 4.0f ||
                            std::abs(proposed.z) > dims.z * 0.5f + 4.0f ||
                            proposed.y < -20.0f || proposed.y > dims.y + 30.0f) {
                            collided = true;
                        }
                    }
                    if (collided) {
                        if (gadget.kind != AbilityGadget::SCOUT_DRONE) {
                            detonateDrone(gi, true);
                            continue;
                        }
                        if (gadget.eventTimer <= 0.0f) {
                            damageDrone(gi, 16.0f, 0xFFFFFFFFu);
                            gadget.eventTimer = 0.35f;
                        }
                        if (!gadget.active) continue;
                        gadget.velocity = glm::vec3(0.0f);
                    } else {
                        gadget.position = proposed;
                    }
                }
            } else {
                gadget.velocity = glm::vec3(0.0f);
            }

            // Kamikaze / EMP payloads detonate on body contact.
            if (gadget.kind == AbilityGadget::KAMIKAZE_DRONE ||
                gadget.kind == AbilityGadget::EMP_DRONE) {
                bool bodyHit = false;
                for (int e = 0; e < MAX_ENEMIES && !bodyHit; ++e) {
                    if (!enemies[e].active || !enemies[e].alive) continue;
                    const glm::vec3 centre(enemies[e].x, enemies[e].y + 0.9f,
                                           enemies[e].z);
                    if (glm::length(centre - gadget.position) < 1.35f) bodyHit = true;
                }
                for (int r = 0; r < MAX_REMOTE_PLAYERS && !bodyHit; ++r) {
                    const RemotePlayer& remote = remotePlayers[r];
                    if (!remote.active || remote.isDead) continue;
                    if (teamMode && (remote.team & 1) == (playerTeam & 1)) continue;
                    const glm::vec3 centre = remote.position +
                                             glm::vec3(0.0f, 0.9f, 0.0f);
                    if (glm::length(centre - gadget.position) < 1.35f) bodyHit = true;
                }
                if (bodyHit) {
                    detonateDrone(gi, true);
                    continue;
                }
            }

            // Scout drone scans around its current (steered) position.
            if (gadget.kind == AbilityGadget::SCOUT_DRONE) {
                if (gadget.strength > 0.0f)
                    gadget.strength = std::max(0.0f, gadget.strength - deltaTime);
                gadget.interval -= deltaTime;
                if (gadget.interval <= 0.0f) {
                    gadget.interval = 1.2f;
                    gadget.strength = 0.6f;
                    const float radiusSq = gadget.radius * gadget.radius;
                    for (int e = 0; e < MAX_ENEMIES; ++e) {
                        Enemy& enemy = enemies[e];
                        if (!enemy.active || !enemy.alive) continue;
                        const float dx = enemy.x - gadget.position.x;
                        const float dz = enemy.z - gadget.position.z;
                        if (dx * dx + dz * dz > radiusSq) continue;
                        enemy.forcedRevealTimer =
                            std::max(enemy.forcedRevealTimer, 2.8f);
                        if (enemy.revealBlinkTime < 0.0f)
                            enemy.revealBlinkTime = 0.0f;
                    }
                    for (int r = 0; r < MAX_REMOTE_PLAYERS; ++r) {
                        const RemotePlayer& remote = remotePlayers[r];
                        if (!remote.active || remote.isDead) continue;
                        if (teamMode && (remote.team & 1) == (playerTeam & 1))
                            continue;
                        const float dx = remote.position.x - gadget.position.x;
                        const float dz = remote.position.z - gadget.position.z;
                        if (dx * dx + dz * dz > radiusSq) continue;
                        addTracerReveal(remote.position, remote.id, remote.team, 2.0f);
                    }
                }
            }
            continue;
        }

        switch (gadget.kind) {
            case AbilityGadget::AIRSTRIKE: {
                gadget.timer -= deltaTime;
                if (gadget.timer > 0.0f) break;
                if (gadget.blasts <= 0) { gadget.active = false; break; }
                const float spread = gadget.radius * 0.35f;
                const glm::vec3 offset((abilityRand01() * 2.0f - 1.0f) * spread,
                                       0.0f,
                                       (abilityRand01() * 2.0f - 1.0f) * spread);
                spawnAbilityBlast(gadget.position + offset, gadget.radius,
                                  gadget.strength, 0.25f);
                --gadget.blasts;
                if (gadget.blasts <= 0) gadget.active = false;
                else gadget.timer = gadget.interval;
                break;
            }
            case AbilityGadget::HEAL_STATION: {
                gadget.timer -= deltaTime;
                gadget.interval -= deltaTime;
                if (gadget.interval <= 0.0f) {
                    gadget.interval = 1.0f;
                    const float heal = gadget.strength;
                    if (!isDead &&
                        glm::length(playerPos - gadget.position) <= gadget.radius) {
                        // Self-heal is slightly reduced, team healing is full.
                        healLocalPlayer(heal * 0.75f);
                    }
                    if (localBots_) {
                        localBots_->healBotsInRadius(gadget.position, gadget.radius,
                                                     heal, playerTeam & 1);
                    }
                    for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
                        RemotePlayer& remote = remotePlayers[i];
                        if (!remote.active || remote.isDead) continue;
                        if ((remote.team & 1) != (playerTeam & 1)) continue;
                        if (glm::length(remote.position - gadget.position) >
                            gadget.radius) continue;
                        // Remote health is server-owned online; offline bot
                        // copies are healed through LocalBotHost above.
                    }
                }
                if (gadget.timer <= 0.0f) gadget.active = false;
                break;
            }
            case AbilityGadget::MOTION_SENSOR: {
                gadget.timer -= deltaTime;
                gadget.interval -= deltaTime;
                if (gadget.strength > 0.0f)
                    gadget.strength = std::max(0.0f, gadget.strength - deltaTime);
                if (gadget.interval <= 0.0f) {
                    gadget.interval = 1.5f;
                    gadget.strength = 0.6f;   // render scan pulse
                    const float radiusSq = gadget.radius * gadget.radius;
                    for (int i = 0; i < MAX_ENEMIES; ++i) {
                        Enemy& enemy = enemies[i];
                        if (!enemy.active || !enemy.alive) continue;
                        const float dx = enemy.x - gadget.position.x;
                        const float dz = enemy.z - gadget.position.z;
                        if (dx * dx + dz * dz > radiusSq) continue;
                        enemy.forcedRevealTimer =
                            std::max(enemy.forcedRevealTimer, 2.8f);
                        if (enemy.revealBlinkTime < 0.0f)
                            enemy.revealBlinkTime = 0.0f;
                    }
                    for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
                        const RemotePlayer& remote = remotePlayers[i];
                        if (!remote.active || remote.isDead) continue;
                        if (teamMode &&
                            (remote.team & 1) == (playerTeam & 1)) continue;
                        const float dx = remote.position.x - gadget.position.x;
                        const float dz = remote.position.z - gadget.position.z;
                        if (dx * dx + dz * dz > radiusSq) continue;
                        addTracerReveal(remote.position, remote.id, remote.team, 2.0f);
                    }
                }
                if (gadget.timer <= 0.0f) gadget.active = false;
                break;
            }
            case AbilityGadget::BREACH_CHARGE: {
                gadget.timer -= deltaTime;
                if (gadget.timer > 0.0f) break;
                spawnAbilityBlast(gadget.position, gadget.radius,
                                  gadget.strength, 0.4f, gadget.shaped);
                gadget.active = false;
                break;
            }
            case AbilityGadget::DECOY: {
                gadget.timer -= deltaTime;
                gadget.interval -= deltaTime;
                if (gadget.interval <= 0.0f) {
                    gadget.interval = 0.7f;
                    playSoundEffect("pistol_fire", gadget.position, 0.65f);
                    addTracerReveal(gadget.position + glm::vec3(0.0f, 0.8f, 0.0f),
                                    0, static_cast<uint8_t>(playerTeam & 1), 0.55f);
                }
                if (gadget.timer <= 0.0f) gadget.active = false;
                break;
            }
        }
    }

    // Expire buildable walls.
    for (int i = 0; i < MAX_DYNAMIC_WALLS; ++i) {
        DynamicWall& wall = dynamicWalls_[i];
        if (!wall.active) continue;
        wall.lifetime -= deltaTime;
        if (wall.lifetime <= 0.0f || wall.health <= 0.0f) {
            removeDynamicWall(i);
        }
    }
}

// ---------------------------------------------------------------------------
// Secondary class abilities (Q by default)
// ---------------------------------------------------------------------------

bool Game::roleHasSecondaryAbility() const {
    if (!roleSelectionEnabled() || !roles::valid(localRole_)) return false;
    switch (localRole_) {
        case roles::MEDIC:
        case roles::ENGINEER:
        case roles::RECON:
        case roles::SABOTEUR:
        case roles::GRENADIER:
            return true;
        default:
            return false;
    }
}

bool Game::activateSecondaryAbility() {
    if (!roleAbilityAvailable() || !roleHasSecondaryAbility()) return false;
    switch (localRole_) {
        case roles::MEDIC: {
            if (!hasRoleItem(economy::ITEM_ROLE_REVIVE_STIM) ||
                reviveStimUsed_ >= 1) {
                playDryFire();
                return false;
            }
            ++reviveStimUsed_;
            int revived = 0;
            if (localBots_ &&
                (currentGameMode == TEAM_VS_TEAM ||
                 currentGameMode == BOMB_DEFUSAL)) {
                revived = localBots_->reviveBotsInRadius(
                    playerPos, 8.0f, playerTeam & 1, 60.0f);
            }
            healLocalPlayer(revived > 0 ? 25.0f : 55.0f);
            playUiSound("pickup");
            return true;
        }
        case roles::ENGINEER: {
            if (!hasRoleItem(economy::ITEM_ROLE_MOUNTED_50CAL) ||
                engineer50calUsed_ >= 1) {
                playDryFire();
                return false;
            }
            if (!deployStationaryRifle()) {
                playDryFire();
                return false;
            }
            ++engineer50calUsed_;
            return true;
        }
        case roles::RECON: {
            if (!hasRoleItem(economy::ITEM_ROLE_TARGET_DESIGNATOR) ||
                reconDesignatorUsed_ >= 2) {
                playDryFire();
                return false;
            }
            AbilityGadget strike;
            strike.kind = AbilityGadget::AIRSTRIKE;
            strike.position = dropToFloor(
                playerPos + horizontalForward(camera.Yaw) * 18.0f,
                currentMap);
            strike.timer = 0.9f;
            strike.interval = 0.15f;
            strike.radius = 4.2f;
            strike.strength = 120.0f;
            strike.blasts = 1;
            if (!spawnAbilityGadget(strike)) return false;
            ++reconDesignatorUsed_;
            playUiSound("ui_select");
            return true;
        }
        case roles::SABOTEUR: {
            if (!hasRoleItem(economy::ITEM_ROLE_DECOY) ||
                saboteurDecoysUsed_ >= 2) {
                playDryFire();
                return false;
            }
            AbilityGadget decoy;
            decoy.kind = AbilityGadget::DECOY;
            decoy.position = abilityAimPoint(8.0f);
            decoy.timer = kDecoyDuration;
            decoy.interval = 0.7f;
            if (!spawnAbilityGadget(decoy)) return false;
            ++saboteurDecoysUsed_;
            playUiSound("ui_select");
            return true;
        }
        case roles::GRENADIER: {
            if (!hasRoleItem(economy::ITEM_ROLE_GRENADE_LAUNCHER) ||
                grenadeLauncherCooldown_ > 0.0f) {
                playDryFire();
                return false;
            }
            // The class launcher fires a direct-impact grenade.
            if (!createProjectile(camera.Position, camera.Front * 65.0f,
                                  3.0f, 0, 1, ammo::FMJ, 0)) {
                playDryFire();
                return false;
            }
            playSoundEffect("grenade_throw", camera.Position);
            grenadeLauncherCooldown_ = 6.5f;
            playUiSound("ui_select");
            return true;
        }
        default:
            return false;
    }
}

bool Game::roleSecondaryHudText(std::string& text, glm::vec3& color) const {
    if (!roleHasSecondaryAbility()) return false;
    const std::string keyText = keyBindings.secondaryAbility >= 0
                                    ? settings::keyName(keyBindings.secondaryAbility)
                                    : std::string("---");
    std::string name;
    std::string status;
    color = glm::vec3(0.35f, 0.90f, 0.42f);
    switch (localRole_) {
        case roles::MEDIC:
            name = "REVIVE STIM";
            if (!hasRoleItem(economy::ITEM_ROLE_REVIVE_STIM)) {
                status = "NEED SHOP ITEM";
                color = glm::vec3(0.62f, 0.66f, 0.72f);
            } else if (reviveStimUsed_ >= 1) {
                status = "USED";
                color = glm::vec3(0.62f, 0.66f, 0.72f);
            } else {
                status = "READY X1";
            }
            break;
        case roles::ENGINEER:
            name = "MOUNTED 50CAL";
            if (!hasRoleItem(economy::ITEM_ROLE_MOUNTED_50CAL)) {
                status = "NEED SHOP ITEM";
                color = glm::vec3(0.62f, 0.66f, 0.72f);
            } else if (engineer50calUsed_ >= 1) {
                status = "USED";
                color = glm::vec3(0.62f, 0.66f, 0.72f);
            } else {
                status = "READY X1";
            }
            break;
        case roles::RECON: {
            name = "TARGET DESIGNATOR";
            if (!hasRoleItem(economy::ITEM_ROLE_TARGET_DESIGNATOR)) {
                status = "NEED SHOP ITEM";
                color = glm::vec3(0.62f, 0.66f, 0.72f);
            } else {
                const int left = std::max(0, 2 - reconDesignatorUsed_);
                if (left <= 0) {
                    status = "USED";
                    color = glm::vec3(0.62f, 0.66f, 0.72f);
                } else {
                    status = "READY X" + std::to_string(left);
                }
            }
            break;
        }
        case roles::SABOTEUR: {
            name = "DECOY";
            if (!hasRoleItem(economy::ITEM_ROLE_DECOY)) {
                status = "NEED SHOP ITEM";
                color = glm::vec3(0.62f, 0.66f, 0.72f);
            } else {
                const int left = std::max(0, 2 - saboteurDecoysUsed_);
                if (left <= 0) {
                    status = "USED";
                    color = glm::vec3(0.62f, 0.66f, 0.72f);
                } else {
                    status = "READY X" + std::to_string(left);
                }
            }
            break;
        }
        case roles::GRENADIER:
            name = "GRENADE LAUNCHER";
            if (!hasRoleItem(economy::ITEM_ROLE_GRENADE_LAUNCHER)) {
                status = "NEED SHOP ITEM";
                color = glm::vec3(0.62f, 0.66f, 0.72f);
            } else if (grenadeLauncherCooldown_ > 0.05f) {
                status = std::to_string(static_cast<int>(
                             std::ceil(grenadeLauncherCooldown_))) + "S";
                color = glm::vec3(0.62f, 0.66f, 0.72f);
            } else {
                status = "READY";
            }
            break;
        default:
            return false;
    }
    text = keyText + "  " + name + "  " + status;
    return true;
}

// ---------------------------------------------------------------------------
// Drone Operator remote selector
// ---------------------------------------------------------------------------

bool Game::droneOptionAvailable(int option) const {
    switch (option) {
        case 0: return true;   // Scout drone is always available
        case 1:
            return hasRoleItem(economy::ITEM_ROLE_KAMIKAZE_DRONE) &&
                   kamikazeUsed_ < 1;
        case 2:
            return hasRoleItem(economy::ITEM_ROLE_EMP_DRONE) && empUsed_ < 1;
        default:
            return false;
    }
}

void Game::openDroneRemote() {
    if (localRole_ != roles::DRONE_OPERATOR || droneRemoteOpen_) return;
    droneRemoteOpen_ = true;
    droneRemoteSelection_ = std::clamp(droneRemoteSelection_, 0, 2);
    droneRemoteUpHeld_ = false;
    droneRemoteDownHeld_ = false;
    droneRemoteLeftHeld_ = false;
    droneRemoteRightHeld_ = false;
    droneRemoteConfirmHeld_ = true;   // the opening key is still held
    droneRemoteCancelHeld_ = false;
    inp.resetNavKeys();
    menuJustEntered = true;
    renderer.markCameraCut();
}

void Game::closeDroneRemote() {
    droneRemoteOpen_ = false;
    droneRemoteUpHeld_ = false;
    droneRemoteDownHeld_ = false;
    droneRemoteLeftHeld_ = false;
    droneRemoteRightHeld_ = false;
    droneRemoteConfirmHeld_ = false;
    droneRemoteCancelHeld_ = false;
}

void Game::debugDroneRemoteRowRect(int index, float& x, float& y, float& w,
                                   float& h) const {
    x = y = w = h = 0.0f;
    if (!window) return;
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    w = 360.0f;
    h = 58.0f;
    x = b.centerX() - w * 0.5f;
    const float gap = 10.0f;
    const float top = b.centerY() - 82.0f + static_cast<float>(index) * (h + gap);
    y = top;
}

bool Game::launchRoleDroneKind(int option) {
    if (!roleSelectionEnabled() || localRole_ != roles::DRONE_OPERATOR)
        return false;
    option = std::clamp(option, 0, 2);
    if (!droneOptionAvailable(option)) {
        playDryFire();
        return false;
    }
    if (abilityCooldown_ > 0.0f) {
        playDryFire();
        return false;
    }

    AbilityGadget drone;
    drone.owner = (networkClient && networkClient->isConnected())
                      ? networkClient->getClientId() : 0u;
    drone.team = static_cast<uint8_t>(playerTeam & 1);
    drone.remote = false;
    drone.position = camera.Position + camera.Front * 0.25f;
    drone.yaw = camera.Yaw;
    drone.pitch = camera.Pitch;
    drone.timer = kScoutDroneDuration;
    drone.phase = 0.0f;
    drone.eventTimer = 0.0f;
    drone.humTimer = 0.2f;

    if (option == 1) {
        drone.kind = AbilityGadget::KAMIKAZE_DRONE;
        drone.radius = 4.2f;
        drone.strength = 95.0f;
        drone.health = drone.maxHealth = 32.0f;
        ++kamikazeUsed_;
    } else if (option == 2) {
        drone.kind = AbilityGadget::EMP_DRONE;
        drone.radius = 8.0f;
        drone.strength = 4.0f;
        drone.health = drone.maxHealth = 38.0f;
        ++empUsed_;
    } else {
        drone.kind = AbilityGadget::SCOUT_DRONE;
        drone.radius = kScoutDroneRadius;
        drone.strength = 0.0f;
        drone.health = drone.maxHealth = 45.0f;
        drone.interval = 0.2f;
    }
    if (!spawnAbilityGadget(drone)) return false;
    localDroneIndex_ = lastSpawnedGadget_;
    enterDronePilot(localDroneIndex_);
    abilityCooldown_ = 1.5f;
    playUiSound("ui_select");
    return true;
}

bool Game::debugLaunchSelectedDroneForTest() {
    const bool ok = launchRoleDroneKind(droneRemoteSelection_);
    if (ok) closeDroneRemote();
    return ok;
}

void Game::processDroneRemoteInput() {
    if (!droneRemoteOpen_) return;

    auto keyIsDown = [&](int code) {
        if (code < 0) return false;
        return settings::isMouseBinding(code) ? bindingDown(code)
                                              : debugKeyDownForTest(code);
    };
    auto combinedEdge = [&](int a, int b, bool& held) {
        const bool down = debugKeyDownForTest(a) || debugKeyDownForTest(b);
        const bool fired = down && !held;
        held = down;
        return fired;
    };
    const bool navUp = combinedEdge(keyBindings.forward, GLFW_KEY_UP,
                                    droneRemoteUpHeld_);
    const bool navDown = combinedEdge(keyBindings.backward, GLFW_KEY_DOWN,
                                      droneRemoteDownHeld_);
    const bool navLeft = combinedEdge(keyBindings.left, GLFW_KEY_LEFT,
                                      droneRemoteLeftHeld_);
    const bool navRight = combinedEdge(keyBindings.right, GLFW_KEY_RIGHT,
                                       droneRemoteRightHeld_);
    if (navDown || navRight) {
        droneRemoteSelection_ = (droneRemoteSelection_ + 1) % 3;
        playUiSound("ui_hover");
    } else if (navUp || navLeft) {
        droneRemoteSelection_ = (droneRemoteSelection_ + 2) % 3;
        playUiSound("ui_hover");
    }

    // Mouse hover / click over the remote rows.
    int hovered = -1;
    for (int i = 0; i < 3; ++i) {
        float x, y, w, h;
        debugDroneRemoteRowRect(i, x, y, w, h);
        if (mouseGUIPosX >= x && mouseGUIPosX <= x + w &&
            mouseGUIPosY >= y && mouseGUIPosY <= y + h) {
            hovered = i;
            break;
        }
    }
    if (hovered >= 0 && hovered != droneRemoteSelection_) {
        droneRemoteSelection_ = hovered;
        playUiSound("ui_hover");
    }

    const int abilityKey = keyBindings.agentAbility[localRole_];
    const bool confirmDown = debugKeyDownForTest(GLFW_KEY_ENTER) ||
                             debugKeyDownForTest(GLFW_KEY_KP_ENTER) ||
                             debugKeyDownForTest(GLFW_KEY_SPACE) ||
                             keyIsDown(abilityKey);
    const bool confirm = (confirmDown && !droneRemoteConfirmHeld_) ||
                         (mouseClicked && hovered >= 0);
    droneRemoteConfirmHeld_ = confirmDown;

    const bool cancelDown = debugKeyDownForTest(GLFW_KEY_ESCAPE) ||
                            debugKeyDownForTest(keyBindings.menu);
    const bool cancel = cancelDown && !droneRemoteCancelHeld_;
    droneRemoteCancelHeld_ = cancelDown;

    if (cancel) {
        closeDroneRemote();
        inp.escapePressed = true;
        inp.gameplayAbilityPressed = keyIsDown(abilityKey);
        playUiSound("ui_back");
        return;
    }
    if (confirm) {
        if (!droneOptionAvailable(droneRemoteSelection_)) {
            playDryFire();
            return;
        }
        const int chosen = droneRemoteSelection_;
        closeDroneRemote();
        inp.gameplayAbilityPressed = true;   // consume the held key edge
        if (!launchRoleDroneKind(chosen)) {
            // Failed (e.g. drone pool full / cooldown): leave remote closed.
        }
        return;
    }
}

void Game::renderDroneRemote() {
    if (!window || !droneRemoteOpen_) return;
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    renderer.beginUiBlendGroup();
    auto quad = [&](float cx, float cy, float w, float h,
                    const glm::vec3& color, float alpha) {
        renderer.submitQuad(glm::vec2(cx, cy), glm::vec2(w, h), color, alpha);
    };
    auto centered = [&](const std::string& text, float cx, float y, float scale,
                        const glm::vec3& color) {
        renderer.drawTextColored(text, cx - renderer.getTextWidth(text, scale) * 0.5f,
                                 y, scale, color);
    };

    const glm::vec3 kBg(0.025f, 0.035f, 0.050f);
    const glm::vec3 kMuted(0.60f, 0.65f, 0.72f);
    const glm::vec3 kGold(1.0f, 0.82f, 0.30f);
    const glm::vec3 kGreen(0.35f, 0.90f, 0.42f);
    const glm::vec3 kRed(0.92f, 0.35f, 0.30f);
    quad(b.centerX(), b.centerY(), b.width(), b.height(), kBg, 0.68f);

    const std::string title("DRONE REMOTE");
    centered(title, b.centerX(), b.top + 30.0f, 0.82f, kGold);
    centered("SELECT FPV DRONE TO STEER", b.centerX(), b.top + 72.0f, 0.34f, kMuted);

    const char* names[3] = {"SCOUT DRONE", "KAMIKAZE DRONE", "EMP DRONE"};
    const char* descs[3] = {
        "RECON / SCAN - MARK ENEMIES NEAR DRONE",
        "EXPLOSIVE PAYLOAD - LMB OR IMPACT DETONATES",
        "EMP PULSE - STUNS ENEMIES IN RADIUS"
    };
    const economy::Item items[3] = {
        economy::ITEM_NONE,
        economy::ITEM_ROLE_KAMIKAZE_DRONE,
        economy::ITEM_ROLE_EMP_DRONE
    };
    for (int i = 0; i < 3; ++i) {
        float x, y, w, h;
        debugDroneRemoteRowRect(i, x, y, w, h);
        const bool selected = i == droneRemoteSelection_;
        const bool available = droneOptionAvailable(i);
        const bool owned = i == 0 || hasRoleItem(items[i]);
        glm::vec3 fill = selected ? glm::vec3(0.32f, 0.25f, 0.06f)
                                  : (available ? glm::vec3(0.10f, 0.13f, 0.17f)
                                               : glm::vec3(0.075f, 0.08f, 0.10f));
        quad(x + w * 0.5f, y + h * 0.5f, w, h, fill, selected ? 0.96f : 0.86f);
        if (selected) quad(x + 3.0f, y + h * 0.5f, 5.0f, h - 8.0f, kGold, 1.0f);

        renderer.drawTextColored(names[i], x + 16.0f, y + 8.0f, 0.40f,
                                 available ? glm::vec3(1.0f) : kMuted);
        renderer.drawTextColored(descs[i], x + 16.0f, y + 31.0f, 0.22f, kMuted);

        std::string status;
        glm::vec3 statusColor = kGreen;
        if (i == 0) status = "READY";
        else if (!owned) {
            status = "LOCKED - CLASS SHOP";
            statusColor = kRed;
        } else if (!available) {
            status = "USED THIS ROUND";
            statusColor = kMuted;
        } else {
            status = "READY";
        }
        const float statusW = renderer.getTextWidth(status, 0.26f);
        renderer.drawTextColored(status, x + w - statusW - 14.0f, y + 12.0f,
                                 0.26f, statusColor);
    }

    const int abilityKey = roles::valid(localRole_)
                               ? keyBindings.agentAbility[localRole_] : -1;
    const std::string deployKey =
        abilityKey >= 0 ? settings::keyName(abilityKey) : std::string("---");
    const std::string footer =
        "UP/DOWN OR MOUSE  SELECT      ENTER / LMB / " + deployKey +
        "  DEPLOY      ESC  PUT REMOTE AWAY";
    centered(footer, b.centerX(), b.bottom - 38.0f, 0.30f,
             glm::vec3(0.82f, 0.86f, 0.90f));
    renderer.endUiBlendGroup();
}

// ---------------------------------------------------------------------------
// FPV drones: piloting, network replication, damage / destruction
// ---------------------------------------------------------------------------

bool Game::processDroneInput(float deltaTime) {
    (void)deltaTime;
    if (!pilotingDrone()) return false;
    if (isDead || spectatorMode || gameState != PLAYING) {
        exitDronePilot();
        return false;
    }
    const int index = pilotedGadget_;
    AbilityGadget& drone = abilityGadgets_[index];
    if (!drone.active || drone.remote) {
        exitDronePilot();
        return false;
    }

    // The class ability key toggles the FPV view off (with a press edge).
    const bool abilityDown = roleAbilityKeyDown();
    if (abilityDown && !inp.gameplayAbilityPressed) {
        inp.gameplayAbilityPressed = true;
        exitDronePilot();
        return true;
    }
    if (!abilityDown) inp.gameplayAbilityPressed = false;

    // E / pickup also exits the view for players used to the vehicle keys.
    const bool interact = bindingDown(keyBindings.pickup) ||
                          bindingDown(keyBindings.use);
    if (interact && !inp.gameplayPickupPressed) {
        inp.gameplayPickupPressed = true;
        exitDronePilot();
        return true;
    }
    if (!interact) inp.gameplayPickupPressed = false;

    // Left click triggers the payload from the FPV view.
    const bool shootDown = bindingDown(gameSettings_.bindShoot);
    if (shootDown && !inp.gameplayShootPressed) {
        inp.gameplayShootPressed = true;
        if (drone.kind == AbilityGadget::KAMIKAZE_DRONE ||
            drone.kind == AbilityGadget::EMP_DRONE) {
            detonateDrone(index, false);
            return true;
        }
    } else if (!shootDown) {
        inp.gameplayShootPressed = false;
    }

    glm::vec3 move(0.0f);
    if (debugKeyDownForTest(keyBindings.forward)) move += camera.Front;
    if (debugKeyDownForTest(keyBindings.backward)) move -= camera.Front;
    if (debugKeyDownForTest(keyBindings.right)) move += camera.Right;
    if (debugKeyDownForTest(keyBindings.left)) move -= camera.Right;
    if (debugKeyDownForTest(keyBindings.jump)) move += glm::vec3(0.0f, 1.0f, 0.0f);
    if (debugKeyDownForTest(keyBindings.sneak)) move -= glm::vec3(0.0f, 1.0f, 0.0f);
    const float len = glm::length(move);
    float speed = debugKeyDownForTest(keyBindings.sprint) ? 16.0f : 10.0f;
    if (len > 0.001f) {
        move /= len;
        drone.velocity = move * speed;
    } else {
        drone.velocity = glm::vec3(0.0f);
    }
    drone.yaw = camera.Yaw;
    drone.pitch = camera.Pitch;
    pendingWeaponScroll_ = 0;
    return true;
}

void Game::enterDronePilot(int gadgetIndex) {
    if (gadgetIndex < 0 || gadgetIndex >= MAX_ABILITY_GADGETS) return;
    AbilityGadget& drone = abilityGadgets_[gadgetIndex];
    if (!drone.active || drone.remote) return;
    if (pilotedGadget_ < 0) {
        preDroneYaw_ = camera.Yaw;
        preDronePitch_ = camera.Pitch;
    }
    pilotedGadget_ = gadgetIndex;
    drone.velocity = glm::vec3(0.0f);
    camera.Yaw = drone.yaw;
    camera.Pitch = glm::clamp(drone.pitch, -80.0f, 80.0f);
    camera.Position = drone.position;
    camera.Zoom = 78.0f;   // wide FPV camera
    camera.updateCameraVectors();
    inp.gameplayShootPressed = bindingDown(gameSettings_.bindShoot);
    pendingWeaponScroll_ = 0;
    renderer.markCameraCut();
}

void Game::exitDronePilot() {
    if (pilotedGadget_ < 0) return;
    if (pilotedGadget_ < MAX_ABILITY_GADGETS)
        abilityGadgets_[pilotedGadget_].velocity = glm::vec3(0.0f);
    pilotedGadget_ = -1;
    camera.Yaw = preDroneYaw_;
    camera.Pitch = preDronePitch_;
    camera.Zoom = kDefaultFov;
    camera.Position = playerPos + glm::vec3(0.0f, currentEyeHeight(), 0.0f);
    camera.updateCameraVectors();
    inp.gameplayShootPressed = false;
    inp.gameplayPickupPressed = false;
    pendingWeaponScroll_ = 0;
    droneNetSendTimer_ = 0.0f;
    renderer.markCameraCut();
}

void Game::spawnDroneBangFx(const glm::vec3& position, int kind, bool empPulse) {
    const bool emp = empPulse || kind == AbilityGadget::EMP_DRONE;
    for (Explosion& explosion : explosions) {
        if (explosion.active) continue;
        explosion.position = position;
        explosion.scale = 0.4f;
        explosion.maxScale = emp ? 4.0f : 3.0f;
        explosion.lifetime = emp ? 0.55f : 0.5f;
        explosion.active = true;
        explosion.color = emp ? glm::vec3(0.25f, 0.55f, 1.0f)
                              : glm::vec3(1.0f, 0.35f, 0.10f);
        break;
    }
    playSoundEffect(emp ? "flashbang_explode" : "explosion", position,
                    emp ? 0.85f : 0.95f);
}

void Game::detonateDrone(int gadgetIndex, bool fromImpact) {
    (void)fromImpact;
    if (gadgetIndex < 0 || gadgetIndex >= MAX_ABILITY_GADGETS) return;
    AbilityGadget& gadget = abilityGadgets_[gadgetIndex];
    if (!gadget.active) return;
    const AbilityGadget copy = gadget;
    if (copy.remote) {
        spawnDroneBangFx(copy.position, copy.kind,
                         copy.kind == AbilityGadget::EMP_DRONE);
        gadget = AbilityGadget{};
        return;
    }
    if (pilotedGadget_ == gadgetIndex) exitDronePilot();
    sendDroneStateForGadget(copy, false, true);
    if (localDroneIndex_ == gadgetIndex) localDroneIndex_ = -1;
    gadget = AbilityGadget{};

    if (copy.kind == AbilityGadget::KAMIKAZE_DRONE) {
        spawnAbilityBlast(copy.position, copy.radius, copy.strength, 0.05f);
    } else if (copy.kind == AbilityGadget::EMP_DRONE) {
        spawnDroneBangFx(copy.position, copy.kind, true);
        const bool teamMode = currentGameMode == TEAM_VS_TEAM ||
                              currentGameMode == BOMB_DEFUSAL;
        for (int i = 0; i < MAX_ENEMIES; ++i) {
            Enemy& enemy = enemies[i];
            if (!enemy.active || !enemy.alive) continue;
            if (glm::length(glm::vec3(enemy.x, enemy.y, enemy.z) -
                            copy.position) > copy.radius) continue;
            enemy.flashTimer = std::max(enemy.flashTimer, copy.strength);
        }
        for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
            RemotePlayer& remote = remotePlayers[i];
            if (!remote.active || remote.isDead) continue;
            if (teamMode && (remote.team & 1) == (playerTeam & 1)) continue;
            if (glm::length(remote.position - copy.position) > copy.radius)
                continue;
            remote.anim.damage = std::max(remote.anim.damage, 0.6f);
            addTracerReveal(remote.position, remote.id, remote.team, 2.5f);
        }
        if (localBots_) {
            localBots_->applyEmpInRadius(copy.position, copy.radius,
                                         copy.strength, playerTeam & 1);
        }
    } else {
        spawnDroneBangFx(copy.position, copy.kind, false);
    }
}

void Game::destroyDrone(int gadgetIndex, bool explode) {
    if (gadgetIndex < 0 || gadgetIndex >= MAX_ABILITY_GADGETS) return;
    AbilityGadget& gadget = abilityGadgets_[gadgetIndex];
    if (!gadget.active) return;
    const AbilityGadget copy = gadget;
    if (!copy.remote && explode && copy.kind != AbilityGadget::SCOUT_DRONE) {
        detonateDrone(gadgetIndex, false);
        return;
    }
    if (pilotedGadget_ == gadgetIndex) exitDronePilot();
    if (!copy.remote) {
        sendDroneStateForGadget(copy, false, false);
        if (localDroneIndex_ == gadgetIndex) localDroneIndex_ = -1;
    }
    spawnDroneBangFx(copy.position, copy.kind, false);
    gadget = AbilityGadget{};
}

void Game::damageDrone(int gadgetIndex, float damage, uint32_t attackerId) {
    (void)attackerId;
    if (gadgetIndex < 0 || gadgetIndex >= MAX_ABILITY_GADGETS) return;
    AbilityGadget& gadget = abilityGadgets_[gadgetIndex];
    if (!gadget.active || damage <= 0.0f) return;
    const bool isDrone =
        gadget.kind == AbilityGadget::SCOUT_DRONE ||
        gadget.kind == AbilityGadget::KAMIKAZE_DRONE ||
        gadget.kind == AbilityGadget::EMP_DRONE;
    if (!isDrone) return;
    gadget.health -= damage;
    if (gadget.health <= 0.0f) {
        gadget.health = 0.0f;
        destroyDrone(gadgetIndex, gadget.kind != AbilityGadget::SCOUT_DRONE);
    } else if (!gadget.remote) {
        droneNetSendTimer_ = 0.0f;
    }
}

bool Game::checkProjectileDroneCollision(Projectile& projectile,
                                         const glm::vec3& from) {
    if (projectile.type == 9) return false;
    const bool kinetic = projectile.type == 0 || projectile.type == 3 ||
                         projectile.type == 4 || projectile.type == 6;
    if (!kinetic) return false;
    const glm::vec3 to = projectile.position;
    const glm::vec3 seg = to - from;
    const float segLenSq = glm::dot(seg, seg);
    if (segLenSq < 1e-8f) return false;

    int bestIndex = -1;
    float bestT = 2.0f;
    glm::vec3 bestPoint = to;
    for (int i = 0; i < MAX_ABILITY_GADGETS; ++i) {
        const AbilityGadget& g = abilityGadgets_[i];
        if (!g.active) continue;
        if (g.kind != AbilityGadget::SCOUT_DRONE &&
            g.kind != AbilityGadget::KAMIKAZE_DRONE &&
            g.kind != AbilityGadget::EMP_DRONE) continue;
        if (projectile.owner == g.owner) continue;   // own shot
        const float t = glm::clamp(
            glm::dot(g.position - from, seg) / segLenSq, 0.0f, 1.0f);
        const glm::vec3 p = from + seg * t;
        if (glm::length(p - g.position) > 0.55f) continue;
        if (t < bestT) {
            bestT = t;
            bestIndex = i;
            bestPoint = p;
        }
    }
    if (bestIndex < 0) return false;

    const float damage = ammoDamage(projectile, 1.0f);
    const bool remoteDrone = abilityGadgets_[bestIndex].remote;
    const uint32_t ownerId = abilityGadgets_[bestIndex].owner;
    const uint8_t ammoType = static_cast<uint8_t>(projectile.ammoType);
    const uint8_t projectileType = static_cast<uint8_t>(projectile.type);

    projectile.position = bestPoint;
    projectile.active = false;
    if (activeProjectiles > 0) --activeProjectiles;
    playSoundEffect("bullet_impact", bestPoint, 0.75f, 0.9f);

    if (remoteDrone) {
        // Optimistic owner-visible damage + relay to the drone's owner.
        damageDrone(bestIndex, damage, projectile.owner);
        if (networkClient && networkClient->isConnected()) {
            DroneDamagePacket packet{};
            packet.ownerId = ownerId;
            packet.damage = damage;
            packet.ammoType = ammoType;
            packet.projectileType = projectileType;
            networkClient->sendDroneDamage(packet);
        }
    } else if (!(networkClient && networkClient->isConnected())) {
        // Offline (including bot shots): apply the hit directly. Online the
        // shooter's DroneDamage relay applies it exactly once.
        damageDrone(bestIndex, damage, projectile.owner);
    }
    return true;
}

void Game::sendDroneStateForGadget(const AbilityGadget& gadget, bool active,
                                   bool detonated) {
    if (!networkClient || !networkClient->isConnected()) return;
    DroneStatePacket packet{};
    packet.ownerId = networkClient->getClientId();
    packet.kind = static_cast<uint8_t>(gadget.kind);
    packet.flags = static_cast<uint8_t>(
        (active ? DRONE_NET_ACTIVE : 0) | (detonated ? DRONE_NET_DETONATED : 0));
    packet.posX = gadget.position.x;
    packet.posY = gadget.position.y;
    packet.posZ = gadget.position.z;
    packet.yaw = gadget.yaw;
    packet.pitch = gadget.pitch;
    packet.health = gadget.health;
    packet.maxHealth = std::max(1.0f, gadget.maxHealth);
    packet.timer = std::max(0.0f, gadget.timer);
    networkClient->sendDroneState(packet);
}

void Game::sendLocalDroneNetworkState() {
    if (!networkClient || !networkClient->isConnected()) return;
    if (localDroneIndex_ < 0 || localDroneIndex_ >= MAX_ABILITY_GADGETS) return;
    const AbilityGadget& gadget = abilityGadgets_[localDroneIndex_];
    if (!gadget.active || gadget.remote) return;
    sendDroneStateForGadget(gadget, true, false);
}

void Game::applyRemoteDroneState(const DroneStatePacket& packet) {
    if (!currentMap || mapLoader_.isLoading()) return;
    if (networkClient && packet.ownerId == networkClient->getClientId()) return;
    if (packet.kind < static_cast<uint8_t>(AbilityGadget::SCOUT_DRONE) ||
        packet.kind > static_cast<uint8_t>(AbilityGadget::EMP_DRONE)) return;

    int found = -1;
    for (int i = 0; i < MAX_ABILITY_GADGETS; ++i) {
        const AbilityGadget& g = abilityGadgets_[i];
        if (g.active && g.remote && g.owner == packet.ownerId) {
            found = i;
            break;
        }
    }
    const bool active = (packet.flags & DRONE_NET_ACTIVE) != 0;
    const bool detonated = (packet.flags & DRONE_NET_DETONATED) != 0;
    if (!active) {
        if (found >= 0) {
            const AbilityGadget copy = abilityGadgets_[found];
            if (detonated) {
                spawnDroneBangFx(copy.position, copy.kind,
                                 copy.kind == AbilityGadget::EMP_DRONE);
            } else {
                spawnDroneBangFx(copy.position, copy.kind, false);
            }
            abilityGadgets_[found] = AbilityGadget{};
        }
        return;
    }

    int slot = found;
    if (slot < 0) {
        for (int i = 0; i < MAX_ABILITY_GADGETS; ++i) {
            if (!abilityGadgets_[i].active) { slot = i; break; }
        }
    }
    if (slot < 0) return;

    AbilityGadget& g = abilityGadgets_[slot];
    if (found < 0) {
        g = AbilityGadget{};
        g.active = true;
        g.remote = true;
        g.owner = packet.ownerId;
        g.team = 0;
        for (const RemotePlayer& rp : remotePlayers) {
            if (rp.active && rp.id == packet.ownerId) {
                g.team = rp.team;
                break;
            }
        }
        g.humTimer = 0.05f;
        g.interval = 0.2f;
    }
    g.kind = static_cast<AbilityGadget::Kind>(packet.kind);
    g.position = glm::vec3(packet.posX, packet.posY, packet.posZ);
    g.yaw = packet.yaw;
    g.pitch = packet.pitch;
    g.health = std::max(0.0f, packet.health);
    g.maxHealth = std::max(1.0f, packet.maxHealth);
    g.timer = std::max(0.0f, packet.timer);
    g.velocity = glm::vec3(0.0f);
    g.eventTimer = 0.5f;   // owner refreshes this at 20 Hz
}

void Game::applyRemoteDroneDamage(const DroneDamagePacket& packet) {
    if (!currentMap || mapLoader_.isLoading()) return;
    for (int i = 0; i < MAX_ABILITY_GADGETS; ++i) {
        AbilityGadget& g = abilityGadgets_[i];
        if (!g.active || g.owner != packet.ownerId) continue;
        if (g.kind != AbilityGadget::SCOUT_DRONE &&
            g.kind != AbilityGadget::KAMIKAZE_DRONE &&
            g.kind != AbilityGadget::EMP_DRONE) continue;
        damageDrone(i, packet.damage, packet.header.clientId);
        return;
    }
}

void Game::renderDroneHud() {
    if (!window || !pilotingDrone()) return;
    AbilityGadget& drone = abilityGadgets_[pilotedGadget_];
    UIHelpers::setProjection(renderer, window);
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    auto quad = [&](float cx, float cy, float w, float h,
                    const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f),
                                     glm::vec3(cx, cy, 0.0f));
        m = glm::scale(m, glm::vec3(w, h, 1.0f));
        renderer.drawColoredQuad(m, color);
    };
    const char* kindName = drone.kind == AbilityGadget::KAMIKAZE_DRONE
                               ? "FPV KAMIKAZE DRONE"
                               : drone.kind == AbilityGadget::EMP_DRONE
                                     ? "FPV EMP DRONE"
                                     : "FPV SCOUT DRONE";
    const float textW = renderer.getTextWidth(kindName, 0.44f);
    renderer.drawTextColored(kindName, b.centerX() - textW * 0.5f,
                             b.top + 16.0f, 0.44f,
                             glm::vec3(0.55f, 0.90f, 1.0f));

    const float frac = drone.maxHealth > 0.0f
                           ? glm::clamp(drone.health / drone.maxHealth, 0.0f, 1.0f)
                           : 0.0f;
    const float barW = 180.0f, barH = 10.0f;
    const float bx = b.centerX() - barW * 0.5f;
    const float by = b.top + 48.0f;
    quad(b.centerX(), by + barH * 0.5f, barW + 4.0f, barH + 4.0f,
         glm::vec3(0.03f, 0.04f, 0.05f));
    quad(bx + barW * frac * 0.5f, by + barH * 0.5f, barW * frac, barH,
         frac > 0.35f ? glm::vec3(0.25f, 0.90f, 0.35f)
                      : glm::vec3(0.95f, 0.25f, 0.20f));

    const std::string battery =
        "BATTERY " + std::to_string(static_cast<int>(std::ceil(std::max(0.0f, drone.timer)))) +
        "S";
    const float batW = renderer.getTextWidth(battery, 0.28f);
    renderer.drawTextColored(battery, b.centerX() - batW * 0.5f,
                             by + 18.0f, 0.28f, glm::vec3(0.85f, 0.88f, 0.92f));

    const int abilityKey = roleSelectionEnabled() && roles::valid(localRole_)
                               ? keyBindings.agentAbility[localRole_] : -1;
    const std::string keyName =
        abilityKey >= 0 ? settings::keyName(abilityKey) : std::string("---");
    const std::string exitKey = settings::keyName(keyBindings.pickup);
    const std::string controls =
        std::string("WASD STEER   SPACE/C ALTITUDE   ") +
        (drone.kind == AbilityGadget::SCOUT_DRONE
             ? "SHOOT: NONE"
             : "LMB DETONATE") +
        "   " + keyName + "/" + exitKey + " EXIT";
    const float ctrlScale = 0.26f;
    const float ctrlW = renderer.getTextWidth(controls, ctrlScale);
    renderer.drawTextColored(controls, b.centerX() - ctrlW * 0.5f,
                             b.bottom - 46.0f, ctrlScale,
                             glm::vec3(0.78f, 0.84f, 0.90f));
}

void Game::updateRoleAbilities(float deltaTime) {
    if (abilityCooldown_ > 0.0f)
        abilityCooldown_ = std::max(0.0f, abilityCooldown_ - deltaTime);
    if (abilityBuffTime_ > 0.0f)
        abilityBuffTime_ = std::max(0.0f, abilityBuffTime_ - deltaTime);
    if (grenadeLauncherCooldown_ > 0.0f)
        grenadeLauncherCooldown_ =
            std::max(0.0f, grenadeLauncherCooldown_ - deltaTime);

    if (periscopeTime_ > 0.0f) {
        periscopeTime_ = std::max(0.0f, periscopeTime_ - deltaTime);
        if (!isDead && gameState == PLAYING) {
            // Periscope peeks over cover: lift the eye while it is deployed
            // (maps can have floors at negative Y, so no positive-Y guard).
            camera.Position.y += 0.85f;
            camera.updateCameraVectors();
        }
    }

    // Passive: Medic medkit slowly patches the local player up.
    if (roleSelectionEnabled() && localRole_ == roles::MEDIC &&
        !isDead && playerHealth > 0.0f && playerHealth < playerMaxHealth) {
        const float rate = hasRoleItem(economy::ITEM_ROLE_MEDKIT_UPGRADE)
                               ? 3.0f : 1.5f;
        healLocalPlayer(rate * deltaTime);
    }

    updateRoleGadgets(deltaTime);

    if (pilotingDrone()) {
        const AbilityGadget& drone = abilityGadgets_[pilotedGadget_];
        camera.Position = drone.position;
        camera.Yaw = drone.yaw;
        camera.Pitch = glm::clamp(drone.pitch, -80.0f, 80.0f);
        camera.Zoom = 78.0f;
        camera.updateCameraVectors();
    }

    if (networkClient && networkClient->isConnected()) {
        droneNetSendTimer_ -= deltaTime;
        if (droneNetSendTimer_ <= 0.0f) {
            droneNetSendTimer_ = 0.05f;
            sendLocalDroneNetworkState();
        }
    }
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

void Game::renderRoleAimArc() {
    if (!roleSelectionEnabled() || localRole_ != roles::GRENADIER) return;
    if (!grenadeAimArc_ || isDead || spectatorMode) return;
    float speed = 0.0f;
    switch (currentWeapon) {
        case GRENADE:      speed = 30.0f; break;
        case FLASHBANG:    speed = 25.0f; break;
        case SMOKE_GRENADE:speed = 24.0f; break;
        case AP_MINE:      speed = 30.0f; break;
        default: return;
    }
    glm::vec3 position = camera.Position;
    glm::vec3 velocity = camera.Front * speed;
    constexpr float dt = 0.05f;
    for (int step = 0; step < 44; ++step) {
        velocity.y -= 15.0f * dt;
        position += velocity * dt;
        if (currentMap) {
            const glm::vec3 mn = position - glm::vec3(0.05f);
            const glm::vec3 mx = position + glm::vec3(0.05f);
            if (currentMap->boxOverlapsBlock(mn, mx)) break;
        }
        if (step % 3 == 0) {
            glm::mat4 model = glm::translate(glm::mat4(1.0f), position);
            model = glm::scale(model, glm::vec3(0.08f));
            renderer.drawCube(model, glm::vec3(1.0f, 0.82f, 0.25f));
        }
    }
}

void Game::renderRoleGadgets() {
    for (int gi = 0; gi < MAX_ABILITY_GADGETS; ++gi) {
        const AbilityGadget& gadget = abilityGadgets_[gi];
        if (!gadget.active) continue;
        // The pilot camera sits inside its own drone; don't draw a cube over
        // the FPV image.
        if (gi == pilotedGadget_) continue;
        glm::vec3 color(1.0f, 0.85f, 0.2f);
        glm::vec3 size(0.3f);
        glm::vec3 offset(0.0f);
        switch (gadget.kind) {
            case AbilityGadget::AIRSTRIKE:
                color = glm::vec3(1.0f, 0.2f, 0.12f);
                size = glm::vec3(0.35f, 0.08f, 0.35f);
                offset.y = 0.05f;
                break;
            case AbilityGadget::HEAL_STATION:
                color = glm::vec3(0.2f, 0.95f, 0.45f);
                size = glm::vec3(0.45f, 0.55f, 0.45f);
                offset.y = 0.28f;
                break;
            case AbilityGadget::MOTION_SENSOR:
                color = glm::vec3(0.95f, 0.8f, 0.2f);
                size = glm::vec3(0.22f, 0.28f, 0.22f);
                offset.y = 0.14f;
                break;
            case AbilityGadget::SCOUT_DRONE:
                color = glm::vec3(0.55f, 0.85f, 1.0f);
                size = glm::vec3(0.34f, 0.16f, 0.34f);
                break;
            case AbilityGadget::KAMIKAZE_DRONE:
                color = glm::vec3(1.0f, 0.35f, 0.2f);
                size = glm::vec3(0.3f, 0.18f, 0.3f);
                break;
            case AbilityGadget::EMP_DRONE:
                color = glm::vec3(0.35f, 0.55f, 1.0f);
                size = glm::vec3(0.32f, 0.2f, 0.32f);
                break;
            case AbilityGadget::BREACH_CHARGE:
                color = glm::vec3(1.0f, 0.6f, 0.15f);
                size = glm::vec3(0.28f, 0.18f, 0.28f);
                offset.y = 0.1f;
                break;
            case AbilityGadget::DECOY:
                color = glm::vec3(0.65f, 0.65f, 0.7f);
                size = glm::vec3(0.24f, 0.3f, 0.24f);
                offset.y = 0.15f;
                break;
        }
        glm::mat4 model = glm::translate(glm::mat4(1.0f),
                                         gadget.position + offset);
        model = glm::scale(model, size);
        renderer.drawCube(model, color);

        // Drones get a contrasting rotor bar so they read as aircraft.
        if (gadget.kind == AbilityGadget::SCOUT_DRONE ||
            gadget.kind == AbilityGadget::KAMIKAZE_DRONE ||
            gadget.kind == AbilityGadget::EMP_DRONE) {
            glm::mat4 rotor = glm::translate(glm::mat4(1.0f),
                gadget.position + glm::vec3(0.0f, size.y * 0.7f, 0.0f));
            rotor = glm::scale(rotor, glm::vec3(size.x * 1.55f, 0.035f,
                                                size.z * 1.55f));
            renderer.drawCube(rotor, glm::vec3(0.12f, 0.14f, 0.16f));
        }

        // Sensor / scout scan pulse: an expanding ring of markers.
        if ((gadget.kind == AbilityGadget::MOTION_SENSOR ||
             gadget.kind == AbilityGadget::SCOUT_DRONE) &&
            gadget.strength > 0.0f) {
            const float progress = 1.0f - gadget.strength / 0.6f;
            const float ringR = 0.25f + progress * 2.6f;
            for (int ray = 0; ray < 4; ++ray) {
                const float angle = static_cast<float>(ray) * 1.5708f;
                glm::mat4 ring = glm::translate(glm::mat4(1.0f),
                    gadget.position + glm::vec3(std::cos(angle) * ringR, 0.0f,
                                               std::sin(angle) * ringR));
                ring = glm::scale(ring, glm::vec3(0.10f, 0.10f, 0.10f));
                renderer.drawCube(ring, glm::vec3(0.45f, 0.95f, 1.0f));
            }
        }
    }
    renderRoleAimArc();
}

// ---------------------------------------------------------------------------
// HUD text
// ---------------------------------------------------------------------------

bool Game::roleAbilityHudText(std::string& text, glm::vec3& color) const {
    if (!roleSelectionEnabled() || !roles::valid(localRole_) ||
        !gameInProgress_) return false;
    const roles::Def& def = roles::def(localRole_);
    const int key = keyBindings.agentAbility[localRole_];
    const std::string keyText = key >= 0 ? settings::keyName(key) : "---";
    std::string status;
    const int usesLeft = roleAbilityUsesLeft();
    if (pilotingDrone()) {
        status = "PILOTING";
        color = glm::vec3(1.0f, 0.82f, 0.30f);
    } else if (localRole_ == roles::DRONE_OPERATOR &&
               localDroneIndex_ >= 0 &&
               localDroneIndex_ < MAX_ABILITY_GADGETS &&
               abilityGadgets_[localDroneIndex_].active) {
        status = "RESUME";
        color = glm::vec3(0.35f, 0.90f, 0.42f);
    } else if (periscopeActive() || abilityBuffTime_ > 0.0f) {
        status = "ACTIVE";
        color = glm::vec3(1.0f, 0.82f, 0.30f);
    } else if (abilityCooldown_ > 0.05f) {
        status = std::to_string(static_cast<int>(std::ceil(abilityCooldown_))) + "S";
        color = glm::vec3(0.62f, 0.66f, 0.72f);
    } else if (usesLeft == 0) {
        status = "EMPTY";
        color = glm::vec3(0.62f, 0.66f, 0.72f);
    } else if (usesLeft > 0) {
        status = "READY X" + std::to_string(usesLeft);
        color = glm::vec3(0.35f, 0.90f, 0.42f);
    } else {
        status = "READY";
        color = glm::vec3(0.35f, 0.90f, 0.42f);
    }
    text = keyText + "  " + def.ability + "  " + status;
    return true;
}
