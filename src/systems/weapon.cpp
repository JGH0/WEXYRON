#include "weapon.hpp"
#include "../core/game.hpp"
#include "../game/flamethrower.hpp"
#include <iostream>
#include <cstdlib>

namespace {

// Bullet speeds in world units per second. These are deliberately fast (and
// the projectile hit test is swept), so the shots behave like bullets instead
// of slow floating dots. Throwables keep their lobbed speeds.
constexpr float kPistolBulletSpeed   = 150.0f;
constexpr float kSniperBulletSpeed   = 400.0f;
constexpr float kShotgunPelletSpeed  = 110.0f;

} // namespace

Weapon::Weapon(WeaponType type, float cooldown, int ammo, bool infiniteAmmo)
    : type(type), cooldown(cooldown), ammo(ammo), initialAmmo(ammo),
      infiniteAmmo(infiniteAmmo), cooldownTimer(0.0f),
      magazine(weapon_defs::magazineSize(static_cast<int>(type))),
      reserveAmmo(weapon_defs::reserveSize(static_cast<int>(type))) {
    // Firearms start with a full magazine; throwables keep their piece count.
    if (magazine > 0) ammo = magazine;
}

bool Weapon::canShoot() const {
    return !reloading && cooldownTimer <= 0.0f && (infiniteAmmo || ammo > 0);
}

void Weapon::reload() {
    if (!isFirearm() || infiniteAmmo || reloading) return;
    if (ammo >= capacity() || reserveAmmo <= 0) return;
    reloading = true;
    reloadTotal = reloadDuration();
    reloadTimer = reloadTotal;
}

void Weapon::updateCooldown(float deltaTime) {
    if (cooldownTimer > 0.0f) {
        cooldownTimer -= deltaTime;
    }

    if (reloading) {
        reloadTimer -= deltaTime;
        if (reloadTimer <= 0.0f) {
            const int need = capacity() - ammo;
            const int take = std::min(need, reserveAmmo);
            ammo += take;
            reserveAmmo -= take;
            reloading = false;
            reloadTimer = 0.0f;
            reloadTotal = 0.0f;
        }
        return;
    }

    // Empty magazine with rounds in reserve: cycle automatically. The trigger
    // is blocked for the reload time instead of silently dry-firing forever.
    if (isFirearm() && !infiniteAmmo && ammo <= 0 && reserveAmmo > 0) {
        reloading = true;
        reloadTotal = reloadDuration();
        reloadTimer = reloadTotal;
    }
}

// Pistol Implementation
Pistol::Pistol(bool infiniteAmmo) 
    : Weapon(PISTOL, 0.3f, infiniteAmmo ? 999 : 1000, infiniteAmmo) {
}

void Pistol::shoot(Game* game) {
    if (!canShoot()) { game->playDryFire(); return; }
    
    if (game->createProjectile(game->getCamera().Position,
                               game->getCamera().Front *
                                   (kPistolBulletSpeed * ammo::velocityScale(ammoType)),
                               2.0f, 0, 0, ammoType)) {
        // Fired from the player's own position: 3D audio pans/attenuates it
        // like any other sound. Slight random pitch keeps shots from sounding
        // identical.
        game->playGunshot("pistol_fire", 1.0f);
        if (!infiniteAmmo) {
            ammo--;
        }
        cooldownTimer = effectiveCooldown();
        std::cout << "Pistol shot! Active: " << game->getActiveProjectiles() << " Ammo: " << (infiniteAmmo ? "∞" : std::to_string(ammo)) << std::endl;
    }
}

// Pro Pistol Implementation
ProPistol::ProPistol(bool infiniteAmmo)
    : Weapon(PRO_PISTOL, 0.0f, infiniteAmmo ? 999 : 1000, infiniteAmmo) {
}

void ProPistol::shoot(Game* game) {
    if (!canShoot()) { game->playDryFire(); return; }

    // Same round as the starter pistol: type 0 (25 damage), 150 u/s.
    if (game->createProjectile(game->getCamera().Position,
                               game->getCamera().Front *
                                   (kPistolBulletSpeed * ammo::velocityScale(ammoType)),
                               2.0f, 0, 0, ammoType)) {
        game->playGunshot("pistol_fire", 1.0f);
        if (!infiniteAmmo) {
            ammo--;
        }
        // No cooldown: the trigger is click-edge driven in Game::handleInput,
        // so rapid clicking fires as fast as the player can click.
        cooldownTimer = effectiveCooldown();
        std::cout << "Pro pistol shot! Active: " << game->getActiveProjectiles()
                  << " Ammo: " << (infiniteAmmo ? "∞" : std::to_string(ammo)) << std::endl;
    }
}

// Pump Shotgun Implementation
PumpShotgun::PumpShotgun(bool infiniteAmmo)
    : Weapon(PUMP_SHOTGUN, 0.8f, infiniteAmmo ? 999 : 25, infiniteAmmo) {
}

bool PumpShotgun::canShoot() const {
    // A shell-by-shell reload can be interrupted by firing: the rounds already
    // inserted are live, so the trigger is not blocked during the reload (only
    // by the pump cooldown and an empty magazine).
    return cooldownTimer <= 0.0f && (infiniteAmmo || ammo > 0);
}

void PumpShotgun::reload() {
    if (infiniteAmmo || reloading) return;
    if (ammo >= capacity() || reserveAmmo <= 0) return;
    reloading = true;
    reloadTotal = reloadDuration();
    reloadTimer = reloadTotal;
}

void PumpShotgun::updateCooldown(float deltaTime) {
    if (cooldownTimer > 0.0f) cooldownTimer -= deltaTime;

    if (infiniteAmmo) {
        if (reloading) cancelReload();
        return;
    }

    if (reloading) {
        reloadTimer -= deltaTime;
        if (reloadTimer > 0.0f) return;
        // Insert exactly one shell, then keep going while there is room and
        // spare ammo left. Firing cancels the loop between shells.
        if (ammo < capacity() && reserveAmmo > 0) {
            ++ammo;
            --reserveAmmo;
        }
        if (ammo < capacity() && reserveAmmo > 0) {
            reloadTotal = reloadDuration();
            reloadTimer = reloadTotal;
        } else {
            cancelReload();
        }
        return;
    }

    // Empty tube: start loading shells automatically.
    if (ammo <= 0 && reserveAmmo > 0) {
        reloading = true;
        reloadTotal = reloadDuration();
        reloadTimer = reloadTotal;
    }
}

void PumpShotgun::shoot(Game* game) {
    if (!canShoot()) { game->playDryFire(); return; }

    // Firing interrupts a shell-by-shell reload.
    cancelReload();

    // Shoot 5 projectiles in a spread pattern
    int pelletsShot = 0;
    const float pelletSpread = spreadScale() * ammo::spreadScale(ammoType);
    const float pelletSpeed = kShotgunPelletSpeed * ammo::velocityScale(ammoType);
    for (int i = 0; i < 5; i++) {
        // Add spread to shotgun pellets
        glm::vec3 spread = glm::vec3(
            (rand() % 100 - 50) * 0.002f * pelletSpread,
            (rand() % 100 - 50) * 0.002f * pelletSpread,
            0.0f
        );

        if (game->createProjectile(game->getCamera().Position,
                                   (game->getCamera().Front + spread) * pelletSpeed,
                                   1.0f, 0, 3, ammoType)) {
            pelletsShot++;
        }
    }

    if (pelletsShot > 0) {
        game->playGunshot("shotgun_fire", 0.9f);
        if (!infiniteAmmo) {
            ammo--;
        }
        cooldownTimer = effectiveCooldown();
        std::cout << "Shotgun blast! Pellets: " << pelletsShot << " Ammo: " << (infiniteAmmo ? "∞" : std::to_string(ammo)) << std::endl;
    } else {
        std::cout << "Shotgun failed to fire - max projectiles reached" << std::endl;
    }
}

// Sniper Implementation
Sniper::Sniper(bool infiniteAmmo)
    : Weapon(SNIPER, 1.45f, infiniteAmmo ? 999 : 10, infiniteAmmo) {
}

void Sniper::shoot(Game* game) {
    if (!canShoot()) { game->playDryFire(); return; }

    // Projectile type 4 = sniper round: high velocity, high damage, no spread.
    if (game->createProjectile(game->getCamera().Position,
                               game->getCamera().Front *
                                   (kSniperBulletSpeed * ammo::velocityScale(ammoType)),
                               3.0f, 0, 4, ammoType)) {
        game->playGunshot("sniper_fire_custom", 1.1f);
        // Bolt-action: the rattle follows the shot, and the long cooldown
        // prevents another round until the bolt has been cycled.
        game->scheduleSniperBolt(0.42f * cooldownScale());
        if (!infiniteAmmo) {
            ammo--;
        }
        cooldownTimer = effectiveCooldown();
        std::cout << "Sniper shot! Active: " << game->getActiveProjectiles()
                  << " Ammo: " << (infiniteAmmo ? "∞" : std::to_string(ammo)) << std::endl;
    }
}

// Grenade Implementation
Grenade::Grenade(int count, bool infiniteAmmo)
    : Weapon(GRENADE, 1.0f, count, infiniteAmmo) {
}

void Grenade::shoot(Game* game) {
    if (!canShoot()) return;

    // Hand grenades are time-fused: the fuse starts on release, so the
    // grenade bounces off walls and slides along the floor before it pops.
    if (game->createProjectile(game->getCamera().Position,
                               game->getCamera().Front * 30.0f,
                               kFuseSeconds, 0, 1, ammo::FMJ,
                               1, kFuseSeconds)) {
        game->playSoundEffect("grenade_throw", game->getCamera().Position);
        if (!infiniteAmmo) {
            ammo--;
        }
        cooldownTimer = effectiveCooldown();
        std::cout << "Threw grenade! Grenades left: " << (infiniteAmmo ? "∞" : std::to_string(ammo)) << std::endl;
    }
}

// Grenade Launcher Implementation
GrenadeLauncher::GrenadeLauncher()
    : Weapon(GRENADE_LAUNCHER, 0.85f, 4, false) {
}

void GrenadeLauncher::shoot(Game* game) {
    if (!canShoot()) { game->playDryFire(); return; }

    // The selected shell changes the fuse: IMPACT detonates on contact, while
    // standard / EMP / smoke / gas shells use a time fuse, ricochet off walls
    // and slide along the floor before their payload activates.
    const bool impact = ammoType == ammo::GL_IMPACT;
    const bool created = impact
        ? game->createProjectile(game->getCamera().Position,
                                 game->getCamera().Front * kImpactVelocity,
                                 6.0f, 0, 1, ammoType, 0)
        : game->createProjectile(game->getCamera().Position,
                                 game->getCamera().Front * kTimedVelocity,
                                 kTimedFuseSeconds, 0, 1, ammoType,
                                 1, kTimedFuseSeconds);
    if (created) {
        // "Plum": the hollow low-pressure thump of a grenade leaving the tube.
        game->playSoundEffect("plum", game->getCamera().Position, 1.0f);
        if (!infiniteAmmo) {
            ammo--;
        }
        cooldownTimer = effectiveCooldown();
        std::cout << "Grenade launcher fired! Ammo: "
                  << (infiniteAmmo ? "∞" : std::to_string(ammo)) << std::endl;
    }
}

void GrenadeLauncher::altAttack(Game* game) {
    // Right-click fires the same time-fused shell (kept as a convenience
    // alternate trigger for players used to the earlier control).
    shoot(game);
}

// Flashbang Implementation  
Flashbang::Flashbang(int count, bool infiniteAmmo)
    : Weapon(FLASHBANG, 1.0f, count, infiniteAmmo) {
}

void Flashbang::shoot(Game* game) {
    if (!canShoot()) return;
    
    if (game->createProjectile(game->getCamera().Position,
                               game->getCamera().Front * 25.0f,
                               kFuseSeconds, 0, 2, ammo::FMJ,
                               1, kFuseSeconds)) {
        game->playSoundEffect("flashbang_throw", game->getCamera().Position);
        if (!infiniteAmmo) {
            ammo--;
        }
        cooldownTimer = effectiveCooldown();
        std::cout << "Threw flashbang! Flashbangs left: " << (infiniteAmmo ? "∞" : std::to_string(ammo)) << std::endl;
    }
}

// Smoke Grenade Implementation
SmokeGrenade::SmokeGrenade(int count, bool infiniteAmmo)
    : Weapon(SMOKE_GRENADE, 1.0f, count, infiniteAmmo) {
}

void SmokeGrenade::shoot(Game* game) {
    if (!canShoot()) return;

    // Projectile type 8 = smoke canister. It bounces/skids, then pops into a
    // smoke cloud when its short fuse runs out.
    if (game->createProjectile(game->getCamera().Position,
                               game->getCamera().Front * 24.0f,
                               kFuseSeconds, 0, 8, ammo::FMJ,
                               1, kFuseSeconds)) {
        game->playSoundEffect("grenade_throw", game->getCamera().Position);
        if (!infiniteAmmo) {
            ammo--;
        }
        cooldownTimer = effectiveCooldown();
        std::cout << "Threw smoke grenade! Smoke grenades left: "
                  << (infiniteAmmo ? "∞" : std::to_string(ammo)) << std::endl;
    }
}

// Knife Implementation
Knife::Knife()
    : Weapon(KNIFE, kSlashCooldown, 1, true) {
}

bool Knife::canShoot() const {
    // Melee has no ammunition: only the swing cooldown gates it.
    return cooldownTimer <= 0.0f;
}

void Knife::shoot(Game* game) {
    if (!canShoot()) return;
    // The hit resolution lives in Game (bodies, bots and hit zones).
    game->meleeAttack(55.0f, 2.2f, 0.35f, false);
    cooldownTimer = kSlashCooldown;
}

void Knife::altAttack(Game* game) {
    if (!canShoot()) return;
    game->meleeAttack(90.0f, 2.5f, 0.45f, true);
    cooldownTimer = kStabCooldown;
}

// Battle axe: one heavy swing, one crushing overhead.
BattleAxe::BattleAxe()
    : Weapon(BATTLE_AXE, kSwingCooldown, 1, true) {
}

bool BattleAxe::canShoot() const { return cooldownTimer <= 0.0f; }

void BattleAxe::shoot(Game* game) {
    if (!canShoot()) return;
    game->meleeAttack(70.0f, 2.4f, 0.30f, false);
    cooldownTimer = kSwingCooldown;
}

void BattleAxe::altAttack(Game* game) {
    if (!canShoot()) return;
    game->meleeAttack(100.0f, 2.7f, 0.40f, true);
    cooldownTimer = kHeavyCooldown;
}

// Mace: blunt swings with a crushing heavy hit.
Mace::Mace()
    : Weapon(MACE, kSwingCooldown, 1, true) {
}

bool Mace::canShoot() const { return cooldownTimer <= 0.0f; }

void Mace::shoot(Game* game) {
    if (!canShoot()) return;
    game->meleeAttack(65.0f, 2.2f, 0.35f, false);
    cooldownTimer = kSwingCooldown;
}

void Mace::altAttack(Game* game) {
    if (!canShoot()) return;
    game->meleeAttack(95.0f, 2.5f, 0.40f, true);
    cooldownTimer = kHeavyCooldown;
}

// Lunge mine: a single forward blast, then the mine is spent.
LungeMine::LungeMine()
    : Weapon(LUNGE_MINE, 1.2f, 1, false) {
}

bool LungeMine::canShoot() const { return cooldownTimer <= 0.0f && ammo > 0; }

void LungeMine::shoot(Game* game) {
    if (!canShoot()) return;
    ammo = 0;
    cooldownTimer = effectiveCooldown();
    game->lungeMineAttack();
}

void LungeMine::altAttack(Game* game) { shoot(game); }

// Riot shield: left-click bash (15 dmg, 50 with spikes), right-click upgrades.
RiotShield::RiotShield()
    : Weapon(SHIELD, kKickCooldown, 1, true) {}

bool RiotShield::canShoot() const { return cooldownTimer <= 0.0f; }

void RiotShield::shoot(Game* game) {
    // With the Sidearm Carrier upgrade, left click fires the sidearm instead
    // of punching. If the sidearm is completely out of ammunition, the normal
    // shield bash comes back.
    if (hasUpgrade(weapon_defs::UPG_SHIELD_SIDEARM) &&
        game->shieldSidearmHasAmmo()) {
        game->shieldFireSidearm();
        return;
    }
    if (!canShoot()) return;
    const float damage = hasUpgrade(weapon_defs::UPG_SHIELD_SPIKES) ? 50.0f
                                                                  : 15.0f;
    cooldownTimer = effectiveCooldown();
    game->shieldKick(damage);
}

void RiotShield::altAttack(Game* game) {
    // Flash Stripes make right click a flash-only ability (no punch/sidearm).
    if (hasUpgrade(weapon_defs::UPG_SHIELD_FLASH)) {
        game->shieldFlash();
        return;
    }
    // Without flash stripes, right click is the alternate shield bash.
    if (!canShoot()) return;
    const float damage = hasUpgrade(weapon_defs::UPG_SHIELD_SPIKES) ? 50.0f
                                                                  : 15.0f;
    cooldownTimer = effectiveCooldown();
    game->shieldKick(damage);
}

// Rocket-powered RPG launcher (primary weapon type 3).
Rpg::Rpg()
    : Weapon(RPG, 0.5f, 6, false) {
}

void Rpg::shoot(Game* game) {
    if (!canShoot()) { game->playDryFire(); return; }

    // Create rocket projectile (type 5) at camera position, forward, with a
    // fast and long-lived flight and little drop (see updateProjectiles).
    if (game->createProjectile(game->getCamera().Position,
                              game->getCamera().Front * 90.0f,
                              8.0f,
                              0,   // Owner is local player
                              5,   // Type 5 = RPG
                              ammoType)) {
        game->playSoundEffect("rpg_launch", game->getCamera().Position);
        if (!infiniteAmmo) {
            ammo--;
        }
        cooldownTimer = effectiveCooldown();
        std::cout << "RPG launched! Ammo: " << (infiniteAmmo ? "∞" : std::to_string(ammo)) << std::endl;
    }
}

// Rapid-fire minigun / gatling gun (primary weapon type 4).
GatlingGun::GatlingGun()
    : Weapon(GATLING_GUN, kRoundInterval, 200, true) {}  // belt of rounds

void GatlingGun::updateSpin(float deltaTime, bool triggerHeld) {
    // Wind the barrels up while the trigger is held, back down otherwise.
    const float rate = triggerHeld ? (1.0f / kSpinUpTime) : (-1.0f / kSpinDownTime);
    spin_ = glm::clamp(spin_ + rate * deltaTime, 0.0f, 1.0f);
    // Firing only happens at full spin; a partial spin just spins the barrels.
}

void GatlingGun::shoot(Game* game) {
    // The gatling fires individual rounds, one per trigger poll, only once the
    // barrels are fully spun up. The base cooldown (kRoundInterval) throttles
    // the rate; spin-up is the requirement before the first round leaves.
    if (spin_ < 1.0f) return;   // still spinning up: no round yet
    if (!Weapon::canShoot()) return;

    // A single fast round, with a little spread because the barrels rattle.
    auto frand = [](float lo, float hi) {
        return lo + (hi - lo) * (static_cast<float>(std::rand()) / RAND_MAX);
    };
    const float spreadScale = this->spreadScale() * ammo::spreadScale(ammoType);
    const glm::vec3 spread(
        frand(-0.018f, 0.018f) * spreadScale,
        frand(-0.012f, 0.012f) * spreadScale,
        frand(-0.018f, 0.018f) * spreadScale);
    if (game->createProjectile(game->getCamera().Position,
                               (game->getCamera().Front + spread) *
                                   (220.0f * ammo::velocityScale(ammoType)),
                               1.0f,
                               0,
                               6,       // Type 6 = gatling round
                               ammoType)) {
        game->playGunshot("gatling_fire", 0.7f);
        if (!infiniteAmmo) {
            ammo--;
        }
        cooldownTimer = effectiveCooldown();
    }
}

// Anti-personnel mine: placed grenade-type throwable.
AntiPersonnelMine::AntiPersonnelMine()
    : Weapon(AP_MINE, 1.0f, 1, true) {}

bool AntiPersonnelMine::canShoot() const { return cooldownTimer <= 0.0f; }
void AntiPersonnelMine::shoot(Game* game) {
    if (!canShoot()) return;

    // Plant the mine on the ground at the player's feet. It stays put and
    // detonates when a body walks over it (see updatePlacedMines), instead of
    // being a ballistic projectile that falls through the floor.
    if (game->placeApMine(game->getCamera().Position)) {
        game->playSoundEffect("ap_mine_place", game->getCamera().Position);
        cooldownTimer = effectiveCooldown();
        std::cout << "Placed AP mine! Ammo: " << (infiniteAmmo ? "∞" : std::to_string(ammo)) << std::endl;
    }
}

void AntiPersonnelMine::altAttack(Game* game) {
    // AP mines don't have a secondary attack like melee weapons
    // In a real implementation, this might be used to plant/defuse
    // but for now we'll just do nothing
    // game->placeApMine(game->getCamera().Position);
    // game->playSoundEffect("ap_mine_plant", game->getCamera().Position);
}

// Flamethrower: continuous stream of burning fuel.
Flamethrower::Flamethrower(bool infiniteAmmo)
    : Weapon(FLAMETHROWER, flamethrower::kEmissionInterval,
             flamethrower::kFuelPerTank, infiniteAmmo) {}

void Flamethrower::shoot(Game* game) {
    // Waiting for the next emission tick is silent (holding the trigger is
    // meant to feel continuous). Only an empty tank / reload clicks.
    if (reloading || cooldownTimer > 0.0f) return;
    if (!infiniteAmmo && ammo <= 0) {
        game->playDryFire();
        return;
    }

    // One fuel unit produces the main jet plus a smaller burning wisp. The
    // spread tightens with the weapon's spread upgrades; the jet itself is
    // affected by the player's weapon control in Game.
    if (!game->emitFlamethrowerJet(spreadScale())) return;

    if (!infiniteAmmo) ammo--;
    cooldownTimer = effectiveCooldown();

    // Short hiss per emission: overlapping puffs read as a continuous roar.
    const glm::vec3 ear = game->getCamera().Position;
    const float pitch = 0.94f + static_cast<float>(std::rand() % 120) / 1000.0f;
    game->playSoundEffect("flame_jet", ear, 0.50f, pitch);
}
