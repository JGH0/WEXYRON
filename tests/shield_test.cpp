// Riot shield regression test: Undead Shielder hit zones/window durability,
// player shield protection, kick/spikes, flash stripes, sidearm carrier and
// deployable wall pickup.

#include "core/game.hpp"
#include "game/undead.hpp"
#include "engine/map.hpp"
#include <cmath>
#include <cstdio>
#include <memory>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)
static const float kDt = 1.0f / 60.0f;

static std::unique_ptr<Map> makeFloorMap() {
    auto map = std::make_unique<Map>();
    map->setDimensions(glm::vec3(60.0f, 20.0f, 60.0f));
    map->addBlock(MapBlock(glm::vec3(0.0f, -0.5f, 0.0f),
                           glm::vec3(50.0f, 1.0f, 50.0f),
                           0, 0, true, glm::vec3(0.35f)));
    return map;
}

static void fireBullet(Game& game, const glm::vec3& from, const glm::vec3& vel,
                       int ammoType) {
    game.debugSpawnProjectileForTest(from, vel, 0, ammoType, 0);
    for (int i = 0; i < 8; ++i) game.debugStepForTest(1, kDt);
}

int main() {
    Game game(800, 600);
    game.init();
    if (!game.debugStartMapWithModeForTest("large.map", Game::UNDEAD)) {
        std::printf("FAIL: could not start undead map\n");
        return 1;
    }
    if (!game.debugInstallMapForTest(makeFloorMap())) return 1;
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugSetYawForTest(0.0f);
    game.debugStepForTest(2, kDt);

    // ── Undead Shielder: front plate absorbs/breaks, top & bottom hittable ──
    game.debugSpawnUndeadForTest(undead::SHIELDER, glm::vec3(-4.0f, 0.0f, 0.0f));
    const int shielder = game.debugLastSpawnedEnemyForTest();
    CHECK(shielder >= 0);
    CHECK((game.debugEnemyShieldFeaturesForTest(shielder) &
           weapon_defs::UPG_SHIELD_WINDOW) != 0);
    const float fullHealth = game.debugEnemyHealthForTest(shielder);
    // Front body shot is absorbed while the 15-hit window holds.
    for (int shot = 0; shot < 15; ++shot) {
        fireBullet(game, glm::vec3(-1.5f, 1.0f, 0.0f),
                   glm::vec3(-120.0f, 0.0f, 0.0f), ammo::FMJ);
    }
    CHECK(std::fabs(game.debugEnemyHealthForTest(shielder) - fullHealth) < 0.01f);
    CHECK(game.debugEnemyShieldWindowHitsForTest(shielder) == 0);
    // 16th shot passes through the broken window.
    fireBullet(game, glm::vec3(-1.5f, 1.0f, 0.0f),
               glm::vec3(-120.0f, 0.0f, 0.0f), ammo::FMJ);
    CHECK(game.debugEnemyHealthForTest(shielder) < fullHealth);

    // A fresh Shielder is hit from above the shield (head).
    game.debugSpawnUndeadForTest(undead::SHIELDER, glm::vec3(-4.0f, 0.0f, 4.0f));
    const int topShielder = game.debugLastSpawnedEnemyForTest();
    const float topHealth = game.debugEnemyHealthForTest(topShielder);
    fireBullet(game, glm::vec3(-2.0f, 1.86f, 4.0f),
               glm::vec3(-120.0f, 0.0f, 0.0f), ammo::FMJ);
    CHECK(game.debugEnemyHealthForTest(topShielder) < topHealth);

    // A fresh Shielder is hit underneath the shield (legs).
    game.debugSpawnUndeadForTest(undead::SHIELDER, glm::vec3(-4.0f, 0.0f, 8.0f));
    const int lowShielder = game.debugLastSpawnedEnemyForTest();
    const float lowHealth = game.debugEnemyHealthForTest(lowShielder);
    fireBullet(game, glm::vec3(-2.0f, 0.32f, 8.0f),
               glm::vec3(-120.0f, 0.0f, 0.0f), ammo::FMJ);
    CHECK(game.debugEnemyHealthForTest(lowShielder) < lowHealth);

    // An AP-style round breaks the bulletproof window in one shot.
    game.debugSpawnUndeadForTest(undead::SHIELDER, glm::vec3(-4.0f, 0.0f, 12.0f));
    const int apShielder = game.debugLastSpawnedEnemyForTest();
    const float apHealth = game.debugEnemyHealthForTest(apShielder);
    fireBullet(game, glm::vec3(-2.0f, 1.0f, 12.0f),
               glm::vec3(-120.0f, 0.0f, 0.0f), ammo::AP);
    CHECK(std::fabs(game.debugEnemyHealthForTest(apShielder) - apHealth) < 0.01f);
    CHECK(game.debugEnemyShieldWindowHitsForTest(apShielder) == 0);

    // ── Player Riot Shield ──────────────────────────────────────────────────
    if (!game.debugInstallMapForTest(makeFloorMap())) return 1;
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugSetYawForTest(0.0f);
    game.debugStepForTest(2, kDt);

    CHECK(game.debugAcquireWeaponForTest(15));
    CHECK(game.debugWeaponOwnedForTest(15));
    CHECK(game.debugCurrentWeapon() == 15);
    CHECK(game.debugShieldProtectionActiveForTest());
    game.render();   // held shield viewmodel (open viewport)
    CHECK(game.debugViewmodelInstancesLastFrame() > 0 ||
          game.debugViewmodelModelsLastFrame() > 0);

    // Left click kick: 15 damage normally, 50 with spikes.
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(1.5f, 0.0f, 0.0f));
    const int kickTarget = game.debugLastSpawnedEnemyForTest();
    const float kickHealth = game.debugEnemyHealthForTest(kickTarget);
    game.debugShieldKickForTest();
    CHECK(std::fabs((kickHealth - game.debugEnemyHealthForTest(kickTarget)) - 15.0f) < 0.1f);
    game.debugDamageEnemyForTest(kickTarget, 999.0f);
    game.debugBuyUpgradeForTest(15, weapon_defs::UPG_SHIELD_SPIKES);
    game.debugStepForTest(60, kDt);   // kick cooldown
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(1.8f, 0.0f, 0.0f));
    const int spikeTarget = game.debugLastSpawnedEnemyForTest();
    const float spikeHealth = game.debugEnemyHealthForTest(spikeTarget);
    game.debugShieldKickForTest();
    CHECK(std::fabs((spikeHealth - game.debugEnemyHealthForTest(spikeTarget)) - 50.0f) < 0.1f);
    game.debugDamageEnemyForTest(spikeTarget, 9999.0f);

    // Frontal body hits are blocked by the shield; rear hits connect.
    game.debugSetPlayerHealthForTest(100.0f);
    game.debugDamagePlayerFromForTest(40.0f, ammo::FMJ, glm::vec3(3.0f, 1.0f, 0.0f));
    CHECK(std::fabs(game.debugPlayerHealth() - 100.0f) < 0.01f);
    game.debugDamagePlayerFromForTest(40.0f, ammo::FMJ, glm::vec3(-3.0f, 1.0f, 0.0f));
    CHECK(std::fabs(game.debugPlayerHealth() - 60.0f) < 0.01f);

    // Open viewport without the window upgrade lets a centre shot through.
    game.debugSetPlayerHealthForTest(100.0f);
    game.debugDamagePlayerFromForTest(30.0f, ammo::FMJ,
                                      glm::vec3(3.0f, 1.0f, 0.0f), 1.5f);
    CHECK(std::fabs(game.debugPlayerHealth() - 70.0f) < 0.01f);

    // Bullet-resistant window: 15 normal hits, then broken; AP breaks in 1.
    game.debugBuyUpgradeForTest(15, weapon_defs::UPG_SHIELD_WINDOW);
    CHECK(game.debugShieldWindowHitsForTest() == 15);
    CHECK(!game.debugShieldWindowBrokenForTest());
    for (int shot = 0; shot < 15; ++shot) {
        game.debugSetPlayerHealthForTest(100.0f);
        game.debugDamagePlayerFromForTest(30.0f, ammo::FMJ,
                                          glm::vec3(3.0f, 1.0f, 0.0f), 1.5f);
        CHECK(std::fabs(game.debugPlayerHealth() - 100.0f) < 0.01f);
    }
    CHECK(game.debugShieldWindowHitsForTest() == 0);
    CHECK(game.debugShieldWindowBrokenForTest());
    game.debugSetPlayerHealthForTest(100.0f);
    game.debugDamagePlayerFromForTest(30.0f, ammo::FMJ,
                                      glm::vec3(3.0f, 1.0f, 0.0f), 1.5f);
    CHECK(std::fabs(game.debugPlayerHealth() - 70.0f) < 0.01f);

    game.debugSetShieldWindowForTest(15, false);
    game.debugSetPlayerHealthForTest(100.0f);
    game.debugDamagePlayerFromForTest(30.0f, ammo::AP,
                                      glm::vec3(3.0f, 1.0f, 0.0f), 1.5f);
    CHECK(std::fabs(game.debugPlayerHealth() - 100.0f) < 0.01f);
    CHECK(game.debugShieldWindowBrokenForTest());
    game.debugDamagePlayerFromForTest(30.0f, ammo::FMJ,
                                      glm::vec3(3.0f, 1.0f, 0.0f), 1.5f);
    CHECK(std::fabs(game.debugPlayerHealth() - 70.0f) < 0.01f);

    // Flash stripes: right click flashes enemies, never blinds the user, and
    // no longer punches even while the flash is cooling down.
    game.debugBuyUpgradeForTest(15, weapon_defs::UPG_SHIELD_FLASH);
    game.debugStepForTest(60, kDt);   // clear the earlier kick cooldown
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(1.5f, 0.0f, 0.0f));
    const int flashPunchProbe = game.debugLastSpawnedEnemyForTest();
    const float flashProbeHealth = game.debugEnemyHealthForTest(flashPunchProbe);
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(2.5f, 0.0f, 0.0f));
    const int flashTarget = game.debugLastSpawnedEnemyForTest();
    game.debugShieldAltForTest();
    CHECK(!game.debugIsFlashedForTest());
    CHECK(game.debugFlashEffectTimeForTest() <= 0.01f);
    CHECK(game.debugShieldFlashCooldownForTest() > 0.0f);
    CHECK(game.debugEnemyFlashTimerForTest(flashTarget) > 0.0f);
    CHECK(std::fabs(game.debugEnemyHealthForTest(flashPunchProbe) -
                    flashProbeHealth) < 0.01f);
    // A second right click during cooldown still must not fall back to a bash.
    game.debugShieldAltForTest();
    CHECK(std::fabs(game.debugEnemyHealthForTest(flashPunchProbe) -
                    flashProbeHealth) < 0.01f);
    game.debugDamageEnemyForTest(flashPunchProbe, 9999.0f);
    game.debugDamageEnemyForTest(flashTarget, 9999.0f);

    // Sidearm carrier: left click fires the sidearm while the shield stays
    // equipped, and the punch is suppressed while the sidearm has ammunition.
    game.debugBuyUpgradeForTest(15, weapon_defs::UPG_SHIELD_SIDEARM);
    game.gameSettings().infiniteAmmo = false;
    game.applySettingsForTest();
    game.debugStepForTest(60, kDt);
    const int sidearmWeapon = game.debugWeaponOwnedForTest(9) ? 9 : 0;
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(1.5f, 0.0f, 0.0f));
    const int sidearmProbe = game.debugLastSpawnedEnemyForTest();
    const float sidearmProbeHealth = game.debugEnemyHealthForTest(sidearmProbe);
    const int sideArmAmmoBefore = game.debugWeaponMagazineForTest(sidearmWeapon);
    const int projectilesBefore = game.debugActiveProjectilesForTest();
    game.debugShootForTest();
    CHECK(game.debugActiveProjectilesForTest() > projectilesBefore);
    CHECK(game.debugWeaponMagazineForTest(sidearmWeapon) == sideArmAmmoBefore - 1);
    CHECK(std::fabs(game.debugEnemyHealthForTest(sidearmProbe) -
                    sidearmProbeHealth) < 0.01f);
    game.debugDamageEnemyForTest(sidearmProbe, 9999.0f);

    // Once the sidearm is completely out of ammunition, left click punches
    // again (50 with spikes).
    game.debugSetWeaponAmmoForTest(sidearmWeapon, 0, 0);
    game.debugStepForTest(60, kDt);
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(1.8f, 0.0f, 0.0f));
    const int emptySidearmProbe = game.debugLastSpawnedEnemyForTest();
    const float emptyProbeHealth = game.debugEnemyHealthForTest(emptySidearmProbe);
    game.debugShootForTest();
    CHECK(game.debugWeaponMagazineForTest(sidearmWeapon) == 0);
    CHECK(std::fabs((emptyProbeHealth -
                     game.debugEnemyHealthForTest(emptySidearmProbe)) - 50.0f) < 0.1f);
    game.debugSelectWeaponSlotForTest(1);
    CHECK(game.debugCurrentWeapon() == 0);
    CHECK(game.debugShieldProtectionActiveForTest());

    // ── Deploying the shield as a wall + picking it back up ─────────────────
    if (!game.debugInstallMapForTest(makeFloorMap())) return 1;
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugSetYawForTest(0.0f);
    game.debugStepForTest(2, kDt);
    CHECK(game.debugAcquireWeaponForTest(15));
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(4.0f, 0.0f, 0.0f));
    const int behindWall = game.debugLastSpawnedEnemyForTest();
    const float behindHealth = game.debugEnemyHealthForTest(behindWall);
    game.debugDropWeaponForTest();
    CHECK(!game.debugWeaponOwnedForTest(15));
    CHECK(game.debugCurrentWeapon() == 5);   // fallback knife
    CHECK(game.debugShieldWallCountForTest());
    // A body shot at the wall is stopped; the open window lets one through.
    fireBullet(game, glm::vec3(0.0f, 1.0f, 0.0f),
               glm::vec3(150.0f, 0.0f, 0.0f), ammo::FMJ);
    CHECK(std::fabs(game.debugEnemyHealthForTest(behindWall) - behindHealth) < 0.01f);
    fireBullet(game, glm::vec3(0.0f, 1.5f, 0.0f),
               glm::vec3(150.0f, 0.0f, 0.0f), ammo::FMJ);
    CHECK(game.debugEnemyHealthForTest(behindWall) < behindHealth);
    game.render();   // deployed shield wall visual path
    // Pick the deployed shield back up.
    game.debugPickupWeaponForTest();
    CHECK(game.debugWeaponOwnedForTest(15));
    CHECK(!game.debugShieldWallCountForTest());
    CHECK(game.debugCurrentWeapon() == 15);

    std::printf(failures ? "SHIELD TEST: %d FAILURES\n" : "SHIELD TEST: ALL OK\n",
                failures);
    game.cleanup();
    return failures ? 1 : 0;
}
