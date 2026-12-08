// Phase 1 regression tests.
//
// 1. Ammo types: buying a round applies it to every firearm, it survives a
//    weapon switch, and APHE stays locked outside bomb defusal.
// 2. Loadout weight: a heavy primary, grenades or a vest slow the player and
//    lower the jump compared with the baseline pistol + knife.
// 3. Bomb defusal round loss: surviving keeps the bought gear, dying starts
//    the next round with only the pistol + knife (money/loss bonus persist).

#include "core/game.hpp"
#include <cmath>
#include <cstdio>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static const float kDt = 1.0f / 60.0f;

int main() {
    Game game(800, 600);
    game.init();

    // ── Free mode: ammo table + loadout weight ──────────────────────────────
    if (!game.debugStartMapWithModeForTest("large.map", 0)) {
        std::printf("FAIL: could not start free-play map\n");
        return 1;
    }
    game.debugStepForTest(20, kDt);

    CHECK(game.debugAmmoTypeForTest() == static_cast<int>(ammo::FMJ));
    CHECK(game.debugCurrentWeaponAmmoTypeForTest() == static_cast<int>(ammo::FMJ));

    // AP is a valid free-mode selection and reaches the held firearm.
    game.debugBuyItemForTest(economy::ITEM_AMMO_AP);
    CHECK(game.debugAmmoTypeForTest() == static_cast<int>(ammo::AP));
    CHECK(game.debugCurrentWeaponAmmoTypeForTest() == static_cast<int>(ammo::AP));

    // APHE is bomb-defusal only: a free-mode request must be ignored.
    game.debugBuyItemForTest(economy::ITEM_AMMO_APHE);
    CHECK(game.debugAmmoTypeForTest() == static_cast<int>(ammo::AP));

    game.debugBuyItemForTest(economy::ITEM_AMMO_JHP);
    CHECK(game.debugAmmoTypeForTest() == static_cast<int>(ammo::JHP));
    CHECK(game.debugCurrentWeaponAmmoTypeForTest() == static_cast<int>(ammo::JHP));

    // Specialist rounds are still per-weapon: a pistol can load subsonic or
    // incendiary, but not the rifle-only APCR core.
    game.debugBuyItemForTest(economy::ITEM_AMMO_SUBSONIC);
    CHECK(game.debugAmmoTypeForTest() == static_cast<int>(ammo::SUBSONIC));
    game.debugBuyItemForTest(economy::ITEM_AMMO_APCR);
    CHECK(game.debugAmmoTypeForTest() == static_cast<int>(ammo::SUBSONIC));
    game.debugBuyItemForTest(economy::ITEM_AMMO_INCENDIARY);
    CHECK(game.debugAmmoTypeForTest() == static_cast<int>(ammo::INCENDIARY));

    game.debugBuyItemForTest(economy::ITEM_AMMO_FMJ);
    CHECK(game.debugAmmoTypeForTest() == static_cast<int>(ammo::FMJ));

    // Armour interaction is data-driven: AP punches through, JHP does not.
    CHECK(std::fabs(ammo::armorAbsorb(ammo::FMJ) - 0.50f) < 0.001f);
    CHECK(std::fabs(ammo::armorAbsorb(ammo::AP) - 0.10f) < 0.001f);
    CHECK(std::fabs(ammo::armorAbsorb(ammo::JHP) - 0.90f) < 0.001f);

    // Weapon control: a hit / nearby blast suppresses the aim, and control is
    // below 1 until it recovers.
    {
        glm::vec3 feet, vel;
        bool onGround = false;
        game.debugPlayerState(feet, vel, onGround);
        game.debugExplodeForTest(feet);
        CHECK(game.debugWeaponControlForTest() < 1.0f);
    }

    // Baseline free loadout (shotgun + pistol + knife + both grenades) is
    // already above the neutral weight, so it must slow the player a little.
    const float baseWeight = game.debugLoadoutWeightForTest();
    const float baseMove = game.debugMovementScaleForTest();
    CHECK(baseWeight > 2.0f);
    CHECK(baseMove < 1.0f && baseMove > 0.5f);

    // Drum magazines double a pistol magazine (+100%) instead of the extended
    // magazine's +50%, and the two magazine upgrades are mutually exclusive.
    const int pistolCapacity = game.debugWeaponCapacityForTest();
    CHECK(pistolCapacity == 15);
    game.debugBuyUpgradeForTest(0, weapon_defs::UPG_DRUM_MAG);
    CHECK(game.debugWeaponCapacityForTest() == pistolCapacity * 2);
    // A bigger magazine is slower to swap: the drum carries a 1.35x penalty,
    // and the viewmodel/HUD both read this same duration.
    const float drumReload = game.debugWeaponReloadDurationForTest();
    CHECK(drumReload > 1.4f && drumReload < 1.6f);
    game.debugBuyUpgradeForTest(0, weapon_defs::UPG_EXTENDED_MAG);
    CHECK((game.debugWeaponUpgradeMaskForTest(0) &
           weapon_defs::UPG_EXTENDED_MAG) == 0);

    // A sniper is heavier than a shotgun: it must slow the player further.
    game.debugBuyItemForTest(economy::ITEM_PRIMARY_SNIPER);
    const float sniperWeight = game.debugLoadoutWeightForTest();
    const float sniperMove = game.debugMovementScaleForTest();
    const float sniperJump = game.debugJumpScaleForTest();
    CHECK(sniperWeight > baseWeight);
    CHECK(sniperMove < baseMove);
    CHECK(sniperJump < 1.0f);

    // Upgrade panel + magazine metadata: the sniper now carries a 5-round
    // magazine, and the extended-mag attachment raises its capacity.
    const int sniperCapacity = game.debugWeaponCapacityForTest();
    CHECK(sniperCapacity == 5);
    const float sniperReload = game.debugWeaponReloadDurationForTest();
    game.debugBuyUpgradeForTest(2, weapon_defs::UPG_EXTENDED_MAG);
    CHECK(game.debugWeaponCapacityForTest() > sniperCapacity);
    CHECK(game.debugWeaponReloadDurationForTest() > sniperReload);

    // Reloading blocks the trigger, runs for the magazine's swap time, and
    // refills from the reserve when the timer elapses. Tested on a bare weapon
    // so the free-mode infinite-ammo setting cannot hide the logic.
    Sniper testSniper(false);
    testSniper.setUpgrades(weapon_defs::UPG_EXTENDED_MAG);
    CHECK(testSniper.capacity() == 7);
    testSniper.setAmmo(2);
    testSniper.reload();
    CHECK(testSniper.isReloading());
    const float swap = testSniper.reloadDuration();
    CHECK(swap > sniperReload);
    testSniper.updateCooldown(swap * 0.5f);
    CHECK(testSniper.reloadProgress() > 0.4f &&
          testSniper.reloadProgress() < 0.6f);
    CHECK(!testSniper.canShoot());
    testSniper.updateCooldown(swap * 0.5f + 0.01f);
    CHECK(!testSniper.isReloading());
    CHECK(testSniper.getAmmo() == testSniper.capacity());
    CHECK(testSniper.getReserveAmmo() == 10);

    // The pump shotgun reloads one shell at a time: after one shell interval
    // the gun holds exactly one more round, keeps loading, and can still fire
    // (firing cancels the remaining shell loop).
    PumpShotgun shellShotgun(false);
    CHECK(shellShotgun.capacity() == 8);
    shellShotgun.setAmmo(0);
    shellShotgun.reload();
    CHECK(shellShotgun.isReloading());
    const float shellTime = shellShotgun.reloadDuration();
    CHECK(shellTime < 1.0f);
    CHECK(shellShotgun.canShoot() == false);   // empty until the first shell
    shellShotgun.updateCooldown(shellTime + 0.01f);
    CHECK(shellShotgun.getAmmo() == 1);
    CHECK(shellShotgun.getReserveAmmo() == 23);
    CHECK(shellShotgun.isReloading());
    CHECK(shellShotgun.canShoot());            // one live shell can be fired
    shellShotgun.updateCooldown(shellTime + 0.01f);
    CHECK(shellShotgun.getAmmo() == 2);

    // Smoke screens: a canister creates one cloud; a bullet carve leaves a
    // temporary tunnel; a blast push moves the cloud; the tunnel closes again.
    glm::vec3 smokeFeet, smokeVel;
    bool smokeGround = false;
    game.debugPlayerState(smokeFeet, smokeVel, smokeGround);
    game.debugSpawnSmokeForTest(smokeFeet + glm::vec3(4.0f, 0.0f, 0.0f));
    CHECK(game.debugActiveSmokeCloudsForTest() == 1);
    const glm::vec3 smokeCenter = game.debugSmokeCenterForTest(0);
    CHECK(game.debugSmokeRadiusForTest(0) > 4.0f);
    game.debugCarveSmokeForTest(smokeCenter + glm::vec3(-10.0f, 0.0f, 0.0f),
                                smokeCenter + glm::vec3(10.0f, 0.0f, 0.0f));
    CHECK(game.debugSmokeHoleCountForTest(0) == 1);
    game.debugPushSmokeForTest(smokeCenter + glm::vec3(-2.0f, 0.0f, 0.0f),
                               10.0f);
    game.debugStepForTest(2, kDt);
    CHECK(glm::length(game.debugSmokeCenterForTest(0) - smokeCenter) > 0.02f);
    game.debugStepForTest(120, kDt);
    CHECK(game.debugSmokeHoleCountForTest(0) == 0);

    // The smoke grenade is a buyable grenade-slot item (free mode here).
    game.debugBuyItemForTest(economy::ITEM_SMOKE_GRENADE);
    CHECK(game.debugWeaponOwnedForTest(13));   // SMOKE_GRENADE

    // End to end: throwing the canister at the floor pops a second cloud.
    const int cloudsBefore = game.debugActiveSmokeCloudsForTest();
    game.debugSetViewForTest(smokeFeet + glm::vec3(0.0f, 1.7f, 0.0f),
                             0.0f, -80.0f);
    for (int i = 0; i < 8 && game.debugWeaponForTest() != 13; ++i)
        game.debugSelectWeaponSlotForTest(3);
    CHECK(game.debugWeaponForTest() == 13);
    game.debugShootAndStepForTest();
    game.debugStepForTest(90, kDt);
    CHECK(game.debugActiveSmokeCloudsForTest() >= cloudsBefore + 1);

    // Sniper-only thermal scope.
    game.debugBuyUpgradeForTest(2, weapon_defs::UPG_THERMAL_SCOPE);
    CHECK((game.debugWeaponUpgradeMaskForTest(2) &
           weapon_defs::UPG_THERMAL_SCOPE) != 0);
    const uint8_t pistolMask = game.debugWeaponUpgradeMaskForTest(0);
    game.debugBuyUpgradeForTest(0, weapon_defs::UPG_THERMAL_SCOPE);
    CHECK(game.debugWeaponUpgradeMaskForTest(0) == pistolMask);

    // Per-weapon ammunition: rifle rounds and RPG warheads are separate
    // lists. The RPG starts on HE and cannot load AP rifle rounds.
    game.debugBuyItemForTest(economy::ITEM_PRIMARY_RPG);
    CHECK(game.debugWeaponOwnedForTest(10));
    CHECK(game.debugWeaponAmmoForTest(10) == static_cast<int>(ammo::HE));
    game.debugBuyItemForTest(economy::ITEM_AMMO_AP);
    CHECK(game.debugWeaponAmmoForTest(10) == static_cast<int>(ammo::HE));
    game.debugBuyAmmoForTest(10, economy::ITEM_AMMO_HEAT);
    CHECK(game.debugWeaponAmmoForTest(10) == static_cast<int>(ammo::HEAT));
    game.debugBuyAmmoForTest(10, economy::ITEM_AMMO_TANDEM);
    CHECK(game.debugWeaponAmmoForTest(10) == static_cast<int>(ammo::TANDEM));
    // The sniper keeps its own selection (APHE is still locked outside bomb).
    CHECK(game.debugWeaponAmmoForTest(2) == static_cast<int>(ammo::FMJ));

    // The buy menu renders over the live scene, and its right-click upgrade
    // panel can be opened without leaving the world behind it.
    game.debugOpenBuyMenuForTest();
    game.render();
    game.debugOpenUpgradePanelForTest(economy::ITEM_PRIMARY_SNIPER);
    CHECK(game.debugUpgradePanelOpenForTest());
    game.render();
    game.debugCloseBuyMenuForTest();

    // A full vest adds weight and slows the player again.
    game.debugBuyItemForTest(economy::ITEM_KEVLAR);
    CHECK(game.debugArmorForTest() == 100);
    CHECK(game.debugLoadoutWeightForTest() > sniperWeight);
    CHECK(game.debugMovementScaleForTest() < sniperMove);

    // ── Bomb defusal: surviving keeps the loadout ──────────────────────────
    if (!game.debugStartMapWithModeForTest("large.map", 2)) {
        std::printf("FAIL: could not start bomb-defusal map\n");
        return 1;
    }
    game.debugStepForTest(20, kDt);

    // A fresh economic match starts on FMJ with the starting $800.
    CHECK(game.debugAmmoTypeForTest() == static_cast<int>(ammo::FMJ));
    CHECK(game.debugMoneyForTest() == 800);

    // Buy a sidearm (the starting $800 exactly affords it) so there is
    // something that can be kept when the player survives.
    game.debugBuyItemForTest(economy::ITEM_SIDEARM_PRO_PISTOL);
    CHECK(game.debugWeaponOwnedForTest(9));

    // End the round without dying: the bought sidearm comes back next round.
    game.debugEndRoundForTest(0, ROUND_END_TIME_EXPIRED);
    for (int i = 0; i < 400; ++i) game.debugStepForTest(1, kDt);
    std::printf("survivor next round: weapon=%d owned=%d hp=%.1f money=%d\n",
                game.debugWeaponForTest(),
                game.debugWeaponOwnedForTest(9) ? 1 : 0,
                game.debugPlayerHealth(), game.debugMoneyForTest());
    CHECK(game.debugWeaponOwnedForTest(9));
    CHECK(game.debugCurrentWeapon() == 9);
    CHECK(!game.debugDiedThisRoundForTest());

    // ── Bomb defusal: dying loses the bought loadout ───────────────────────
    if (!game.debugStartMapWithModeForTest("large.map", 2)) {
        std::printf("FAIL: could not restart bomb-defusal map\n");
        return 1;
    }
    game.debugStepForTest(20, kDt);
    game.debugBuyItemForTest(economy::ITEM_SIDEARM_PRO_PISTOL);
    CHECK(game.debugWeaponOwnedForTest(9));
    const int moneyBeforeDeath = game.debugMoneyForTest();

    // Two blasts at the feet are lethal (65 damage each, 100 HP).
    glm::vec3 feet, vel;
    bool onGround = false;
    game.debugPlayerState(feet, vel, onGround);
    game.debugExplodeForTest(feet);
    game.debugExplodeForTest(feet);
    CHECK(game.debugPlayerHealth() <= 0.0f);
    CHECK(game.debugDiedThisRoundForTest());
    std::printf("after death: health=%.1f weapon=%d owned=%d\n",
                game.debugPlayerHealth(), game.debugWeaponForTest(),
                game.debugWeaponOwnedForTest(9) ? 1 : 0);

    // End the round and let the local round timer start the next one.
    game.debugEndRoundForTest(0, ROUND_END_BOMB_EXPLODED);
    for (int i = 0; i < 400; ++i) game.debugStepForTest(1, kDt);

    std::printf("death next round: weapon=%d owned=%d hp=%.1f money=%d\n",
                game.debugWeaponForTest(),
                game.debugWeaponOwnedForTest(9) ? 1 : 0,
                game.debugPlayerHealth(), game.debugMoneyForTest());
    CHECK(!game.debugWeaponOwnedForTest(9));
    CHECK(game.debugCurrentWeapon() == 0);   // PISTOL
    CHECK(game.debugPlayerHealth() > 0.0f);
    // Money and the loss bonus persist through the death.
    CHECK(game.debugMoneyForTest() >= moneyBeforeDeath);
    CHECK(!game.debugDiedThisRoundForTest());

    std::printf(failures ? "PHASE1 TEST: %d FAILURES\n" : "PHASE1 TEST: ALL OK\n", failures);
    game.cleanup();
    return failures ? 1 : 0;
}
