// Role signature abilities and class-shop regression test.
//
// Covers every class: activation / cooldown / charges, gadget lifecycle,
// passives (Assaulter magazines, Marksman reload, Recon marking), discounts
// and role-locked shop purchases.

#include "core/game.hpp"
#include <cmath>
#include <cstdio>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static const float kDt = 1.0f / 60.0f;

static void prepareRole(Game& game, int role) {
    game.debugSetRoleSelectForTest(true);
    // Fresh life: clears old enemies / mines / projectiles and ability state.
    game.debugRespawnForTest();
    game.debugSetLocalRoleForTest(role);
    game.debugResetRoleAbilityStateForTest();
}

int main() {
    Game game(800, 600);
    game.init();
    game.debugSetRoleSelectForTest(true);

    // ── Radio Operator: airstrike lifecycle + class shop item ───────────────
    CHECK(game.debugStartMapWithModeForTest("large.map", 0));
    // Consume the once-per-match class board so later update steps stay in
    // PLAYING and actually advance gadgets / timers.
    game.debugOpenClassSelectForTest();
    game.debugClassSelectPickForTest(roles::RADIO_OPERATOR);
    game.debugClassSelectStepForTest(2.0f);
    CHECK(game.debugGameState() == 1);
    prepareRole(game, roles::RADIO_OPERATOR);
    game.debugBuyItemForTest(economy::ITEM_ROLE_STRONG_AIRSTRIKE);
    CHECK(game.debugHasRoleItemForTest(economy::ITEM_ROLE_STRONG_AIRSTRIKE));
    // Put a target at the strike point and confirm the blasts actually hurt it.
    {
        game.debugSetYawForTest(0.0f);
        glm::vec3 feet, vel; bool grounded = false;
        game.debugPlayerState(feet, vel, grounded);
        game.debugSpawnEnemyForTest(feet + glm::vec3(14.0f, 0.0f, 0.0f));
        const int target = game.debugLastSpawnedEnemyForTest();
        CHECK(target >= 0);
        const float before = game.debugEnemyHealthForTest(target);
        CHECK(game.debugActivateRoleAbilityForTest());
        CHECK(game.debugAbilityGadgetCountForTest(0) == 1);   // AIRSTRIKE
        CHECK(game.debugAbilityCooldownForTest() > 0.0f);
        CHECK(!game.debugActivateRoleAbilityForTest());        // on cooldown
        game.debugStepForTest(240, kDt);                       // all blasts done
        CHECK(game.debugAbilityGadgetCountForTest(0) == 0);
        CHECK(!game.debugEnemyActiveForTest(target) ||
              game.debugEnemyHealthForTest(target) < before);
    }

    // Wrong class cannot buy another class's shop item.
    game.debugBuyItemForTest(economy::ITEM_ROLE_THERMAL_SCOPE);
    CHECK(!game.debugHasRoleItemForTest(economy::ITEM_ROLE_THERMAL_SCOPE));

    // ── Sniper: periscope toggle + thermal scope upgrade ────────────────────
    prepareRole(game, roles::SNIPER);
    CHECK(game.debugWeaponOwnedForTest(2));                // free sniper
    {
        game.debugStepForTest(10, kDt);   // settle on the floor
        const float eyeBefore = game.debugCamera().Position.y;
        CHECK(game.debugActivateRoleAbilityForTest());
        CHECK(game.debugPeriscopeActiveForTest());
        CHECK(game.debugAbilityCooldownForTest() > 0.0f);
        game.debugStepForTest(2, kDt);
        CHECK(game.debugCamera().Position.y > eyeBefore + 0.4f); // peeks up
        CHECK(game.debugCamera().Zoom < 60.0f);                  // scoped view
    }
    game.debugSetAbilityCooldownForTest(0.0f);
    CHECK(game.debugActivateRoleAbilityForTest());         // cancels periscope
    CHECK(!game.debugPeriscopeActiveForTest());
    game.debugBuyItemForTest(economy::ITEM_ROLE_THERMAL_SCOPE);
    CHECK(game.debugHasRoleItemForTest(economy::ITEM_ROLE_THERMAL_SCOPE));
    CHECK((game.debugWeaponUpgradeMaskForTest(2) &
           weapon_defs::UPG_THERMAL_SCOPE) != 0);

    // ── Assaulter: free extended mags + rush + drum mag shop ────────────────
    prepareRole(game, roles::ASSAULTER);
    game.debugSelectWeaponForTest(0);
    CHECK((game.debugWeaponUpgradeMaskForTest(0) &
           weapon_defs::UPG_EXTENDED_MAG) != 0);
    CHECK(game.debugWeaponCapacityForTest() > 15);
    const float baseMove = game.debugRoleMovementScaleForTest();
    CHECK(game.debugActivateRoleAbilityForTest());
    CHECK(game.debugAbilityBuffTimeForTest() > 0.0f);
    CHECK(game.debugRoleMovementScaleForTest() > baseMove + 0.05f);
    game.debugStepForTest(300, kDt);                       // rush expires
    CHECK(game.debugAbilityBuffTimeForTest() <= 0.0f);
    game.debugBuyItemForTest(economy::ITEM_ROLE_DRUM_MAGS);
    game.debugSelectWeaponForTest(0);
    CHECK((game.debugWeaponUpgradeMaskForTest(0) &
           weapon_defs::UPG_DRUM_MAG) != 0);
    CHECK(game.debugWeaponCapacityForTest() >= 30);

    // ── Juggernaut: discounts, heavy armor, bulwark resistance ──────────────
    prepareRole(game, roles::JUGGERNAUT);
    CHECK(roles::priceFor(roles::JUGGERNAUT, economy::ITEM_KEVLAR) == 350);
    CHECK(roles::priceFor(roles::JUGGERNAUT, economy::ITEM_PRIMARY_GATLING) == 4500);
    game.debugBuyItemForTest(economy::ITEM_ROLE_JUGGERNAUT_ARMOR);
    CHECK(game.debugArmorForTest() == 100);
    game.debugSetArmorForTest(0);
    game.debugSetPlayerHealthForTest(100.0f);
    game.debugSetAbilityBuffForTest(1.0f);
    game.debugDamagePlayerWithAmmoForTest(10.0f, ammo::FMJ);
    CHECK(game.debugPlayerHealth() > 95.0f);               // resisted blast/hit
    game.debugSetPlayerHealthForTest(100.0f);

    // ── Engineer: build wall + mounted 50cal shop placement ─────────────────
    prepareRole(game, roles::ENGINEER);
    {
        Map* map = game.debugCurrentMap();
        const size_t blocksBefore = map ? map->getBlocks().size() : 0;
        CHECK(game.debugActivateRoleAbilityForTest());
        CHECK(game.debugDynamicWallCountForTest() == 1);
        CHECK(map && map->getBlocks().size() == blocksBefore + 1);
        game.debugResetRoleAbilityStateForTest();
        CHECK(game.debugDynamicWallCountForTest() == 0);
        CHECK(map && map->getBlocks().size() == blocksBefore);
    }
    game.debugBuyItemForTest(economy::ITEM_ROLE_MOUNTED_50CAL);
    CHECK(game.debugRoleAbilityUsesLeftForTest() == 1);
    CHECK(game.debugSecondaryAbilityHudTextForTest());
    CHECK(game.debugActivateSecondaryAbilityForTest());   // secondary: 50cal
    CHECK(game.debugDeployedRifleCount() >= 1);
    CHECK(game.debugRoleAbilityUsesLeftForTest() <= 0);   // wall fallback still ready

    // ── Medic: heal station + passive medkit + revive stim ──────────────────
    prepareRole(game, roles::MEDIC);
    game.debugSetPlayerHealthForTest(40.0f);
    CHECK(game.debugActivateRoleAbilityForTest());
    CHECK(game.debugAbilityGadgetCountForTest(1) == 1);    // HEAL_STATION
    game.debugStepForTest(90, kDt);
    CHECK(game.debugPlayerHealth() > 40.0f);
    game.debugBuyItemForTest(economy::ITEM_ROLE_MEDKIT_UPGRADE);
    game.debugBuyItemForTest(economy::ITEM_ROLE_REVIVE_STIM);
    CHECK(game.debugHasRoleItemForTest(economy::ITEM_ROLE_REVIVE_STIM));
    CHECK(game.debugSecondaryAbilityHudTextForTest());
    game.debugSetPlayerHealthForTest(20.0f);
    CHECK(game.debugActivateSecondaryAbilityForTest());      // active revive stim
    CHECK(game.debugPlayerHealth() > 20.0f);
    CHECK(!game.debugActivateSecondaryAbilityForTest());     // one use per round
    // A fresh life still carries the emergency self-revive charge.
    game.debugRespawnForTest();
    game.debugSetArmorForTest(0);
    game.debugSetPlayerHealthForTest(1.0f);
    game.debugDamagePlayerWithAmmoForTest(100.0f, ammo::FMJ);
    CHECK(game.debugPlayerHealth() > 0.0f);                  // self-revived once
    CHECK(game.debugRoleAbilityUsesLeftForTest() == -1);     // no charge display

    // ── Recon: motion sensor reveal + target designator strike ──────────────
    prepareRole(game, roles::RECON);
    game.debugSetYawForTest(0.0f);
    game.debugSpawnEnemyForTest(glm::vec3(0.0f));
    const int enemy = game.debugLastSpawnedEnemyForTest();
    CHECK(enemy >= 0);
    glm::vec3 feet, vel; bool onGround = false;
    game.debugPlayerState(feet, vel, onGround);
    game.debugPlaceEnemyForTest(enemy, feet);
    CHECK(game.debugActivateRoleAbilityForTest());
    CHECK(game.debugAbilityGadgetCountForTest(2) == 1);    // MOTION_SENSOR
    game.debugStepForTest(100, kDt);
    CHECK(game.debugEnemyForcedRevealForTest(enemy) > 0.0f ||
          game.debugEnemyRevealBlinkingForTest(enemy));
    game.debugBuyItemForTest(economy::ITEM_ROLE_TARGET_DESIGNATOR);
    CHECK(game.debugRoleAbilityUsesLeftForTest() == 2);
    CHECK(game.debugSecondaryAbilityHudTextForTest());
    {
        game.debugSetYawForTest(0.0f);
        glm::vec3 feet, vel; bool grounded = false;
        game.debugPlayerState(feet, vel, grounded);
        game.debugSpawnEnemyForTest(feet + glm::vec3(18.0f, 0.0f, 0.0f));
        const int target = game.debugLastSpawnedEnemyForTest();
        CHECK(target >= 0);
        const float before = game.debugEnemyHealthForTest(target);
        CHECK(game.debugActivateSecondaryAbilityForTest()); // target designator
        CHECK(game.debugRoleAbilityUsesLeftForTest() == 1);
        CHECK(game.debugAbilityGadgetCountForTest(0) >= 1); // precision AIRSTRIKE
        game.debugStepForTest(100, kDt);
        CHECK(!game.debugEnemyActiveForTest(target) ||
              game.debugEnemyHealthForTest(target) < before);
    }

    // ── Breacher: charges, explosion, extra/shaped shop items ───────────────
    prepareRole(game, roles::BREACHER);
    CHECK(game.debugRoleAbilityUsesLeftForTest() == 2);
    {
        const glm::vec3 target = game.debugAbilityAimPointForTest(4.0f);
        game.debugSpawnEnemyForTest(target);
        const int enemy = game.debugLastSpawnedEnemyForTest();
        CHECK(enemy >= 0);
        const float before = game.debugEnemyHealthForTest(enemy);
        CHECK(game.debugActivateRoleAbilityForTest());
        CHECK(game.debugRoleAbilityUsesLeftForTest() == 1);
        CHECK(game.debugAbilityGadgetCountForTest(6) == 1); // BREACH_CHARGE
        game.debugStepForTest(120, kDt);
        CHECK(game.debugAbilityGadgetCountForTest(6) == 0);
        CHECK(!game.debugEnemyActiveForTest(enemy) ||
              game.debugEnemyHealthForTest(enemy) < before);
    }
    game.debugBuyItemForTest(economy::ITEM_ROLE_BREACH_CHARGES);
    CHECK(game.debugRoleAbilityUsesLeftForTest() == 3);
    game.debugBuyItemForTest(economy::ITEM_ROLE_SHAPED_CHARGE);
    CHECK(game.debugHasRoleItemForTest(economy::ITEM_ROLE_SHAPED_CHARGE));

    // ── Drone Operator: remote select, FPV piloting, shoot down, remote hum ─
    prepareRole(game, roles::DRONE_OPERATOR);
    CHECK(game.debugRoleAbilityUsesLeftForTest() == -1);   // scout always ready
    CHECK(game.debugHasSoundForTest("drone_hum"));
    CHECK(game.debugAgentAbilityKeyForTest(roles::DRONE_OPERATOR) == GLFW_KEY_E);
    CHECK(game.debugSecondaryAbilityKeyForTest() == GLFW_KEY_Q);
    CHECK(game.gameSettings().bindPickup == GLFW_KEY_F);
    {
        game.debugSetYawForTest(0.0f);
        glm::vec3 feet, vel; bool grounded = false;
        game.debugPlayerState(feet, vel, grounded);
        game.debugSpawnEnemyForTest(feet + glm::vec3(2.0f, 0.0f, 0.0f));
        const int enemy = game.debugLastSpawnedEnemyForTest();
        const int key = game.debugAgentAbilityKeyForTest(roles::DRONE_OPERATOR);
        CHECK(key >= 0);
        // Primary ability (E) pulls up the drone remote selector.
        game.debugStepWithKeysForTest(kDt, {key});
        CHECK(game.debugDroneRemoteOpenForTest());
        CHECK(game.debugAbilityGadgetCountForTest(3) == 0);
        CHECK(!game.debugPilotingDroneForTest());
        game.debugStepWithKeysForTest(kDt, {});
        // Select default Scout drone and launch with ENTER.
        game.debugStepWithKeysForTest(kDt, {GLFW_KEY_ENTER});
        CHECK(!game.debugDroneRemoteOpenForTest());
        CHECK(game.debugAbilityGadgetCountForTest(3) == 1); // SCOUT_DRONE
        CHECK(game.debugPilotingDroneForTest());
        CHECK(game.debugDroneHealthForTest(3) > 0.0f);
        game.debugStepWithKeysForTest(kDt, {});
        glm::vec3 posA(0.0f), posB(0.0f);
        CHECK(game.debugAbilityGadgetPositionForTest(3, posA));
        CHECK(glm::length(game.debugCamera().Position - posA) < 0.05f);

        // Leaving / resuming the pilot view with the ability key.
        game.debugStepWithKeysForTest(kDt, {key});
        CHECK(!game.debugPilotingDroneForTest());
        game.debugStepWithKeysForTest(kDt, {});
        game.debugStepWithKeysForTest(kDt, {key});
        CHECK(game.debugPilotingDroneForTest());
        game.debugStepWithKeysForTest(kDt, {});

        // Steer forward with a real movement key: the FPV drone flies.
        const int forwardKey = game.debugForwardKey();
        posA = glm::vec3(0.0f);
        CHECK(game.debugAbilityGadgetPositionForTest(3, posA));
        for (int i = 0; i < 30; ++i)
            game.debugStepWithKeysForTest(kDt, {forwardKey});
        CHECK(game.debugAbilityGadgetPositionForTest(3, posB));
        CHECK(glm::length(posB - posA) > 0.15f);

        // Scout scan still reveals near the drone.
        game.debugPlaceEnemyForTest(enemy, posB - glm::vec3(0.0f, 1.5f, 0.0f));
        game.debugStepForTest(90, kDt);
        CHECK(game.debugEnemyForcedRevealForTest(enemy) > 0.0f ||
              game.debugEnemyRevealBlinkingForTest(enemy));

        // Another player's bullet can shoot the drone down.
        glm::vec3 dronePos(0.0f);
        CHECK(game.debugAbilityGadgetPositionForTest(3, dronePos));
        const float healthBefore = game.debugDroneHealthForTest(3);
        game.debugSpawnProjectileForTest(dronePos + glm::vec3(0.8f, 0.0f, 0.0f),
                                         glm::vec3(-150.0f, 0.0f, 0.0f),
                                         0, ammo::FMJ, 1u);
        game.debugStepForTest(2, kDt);
        CHECK(game.debugDroneHealthForTest(3) < healthBefore);
        CHECK(game.debugAbilityGadgetPositionForTest(3, dronePos));
        game.debugSpawnProjectileForTest(dronePos + glm::vec3(0.8f, 0.0f, 0.0f),
                                         glm::vec3(-150.0f, 0.0f, 0.0f),
                                         0, ammo::FMJ, 1u);
        game.debugStepForTest(2, kDt);
        CHECK(game.debugAbilityGadgetCountForTest(3) == 0);
        CHECK(!game.debugPilotingDroneForTest());

        // A replicated remote drone is audible/shootable on this client too.
        DroneStatePacket remote{};
        remote.ownerId = 4242;
        remote.kind = 3;
        remote.flags = DRONE_NET_ACTIVE;
        remote.posX = feet.x + 1.0f;
        remote.posY = feet.y + 1.6f;
        remote.posZ = feet.z;
        remote.health = remote.maxHealth = 45.0f;
        remote.timer = 12.0f;
        game.debugApplyRemoteDroneStateForTest(remote);
        CHECK(game.debugAbilityGadgetCountForTest(3) == 1);
        game.debugStepForTest(2, kDt);   // rotor hum tick
        game.debugSpawnProjectileForTest(glm::vec3(remote.posX + 0.8f,
                                                   remote.posY, remote.posZ),
                                         glm::vec3(-150.0f, 0.0f, 0.0f),
                                         0, ammo::FMJ, 0u);
        game.debugStepForTest(2, kDt);
        CHECK(game.debugDroneHealthForTest(3) < 45.0f);
    }

    // EMP payload: steered into an enemy (or triggered with fire) stuns it.
    game.debugRespawnForTest();
    game.debugSetRoleItemsMaskForTest(0);
    game.debugBuyItemForTest(economy::ITEM_ROLE_EMP_DRONE);
    CHECK(game.debugRoleAbilityUsesLeftForTest() == 1);
    {
        CHECK(game.debugActivateRoleAbilityForTest());
        CHECK(game.debugDroneRemoteOpenForTest());
        game.debugSetDroneRemoteSelectionForTest(2);         // EMP option
        CHECK(game.debugLaunchSelectedDroneForTest());
        CHECK(!game.debugDroneRemoteOpenForTest());
        CHECK(game.debugPilotingDroneForTest());
        CHECK(game.debugAbilityGadgetCountForTest(5) == 1); // EMP_DRONE
        glm::vec3 dronePos(0.0f);
        CHECK(game.debugAbilityGadgetPositionForTest(5, dronePos));
        game.debugSpawnEnemyForTest(dronePos);
        const int enemy = game.debugLastSpawnedEnemyForTest();
        CHECK(enemy >= 0);
        game.debugPlaceEnemyForTest(enemy, dronePos);
        game.debugStepForTest(2, kDt);
        CHECK(game.debugAbilityGadgetCountForTest(5) == 0);
        CHECK(!game.debugPilotingDroneForTest());
        CHECK(game.debugEnemyFlashTimerForTest(enemy) > 0.0f);
    }

    // Kamikaze payload: manual FPV impact detonates and damages the target.
    game.debugRespawnForTest();
    game.debugSetRoleItemsMaskForTest(0);
    game.debugBuyItemForTest(economy::ITEM_ROLE_KAMIKAZE_DRONE);
    CHECK(game.debugRoleAbilityUsesLeftForTest() == 1);
    {
        CHECK(game.debugActivateRoleAbilityForTest());
        CHECK(game.debugDroneRemoteOpenForTest());
        game.debugSetDroneRemoteSelectionForTest(1);         // Kamikaze option
        CHECK(game.debugLaunchSelectedDroneForTest());
        CHECK(!game.debugDroneRemoteOpenForTest());
        CHECK(game.debugPilotingDroneForTest());
        CHECK(game.debugAbilityGadgetCountForTest(4) == 1); // KAMIKAZE_DRONE
        glm::vec3 dronePos(0.0f);
        CHECK(game.debugAbilityGadgetPositionForTest(4, dronePos));
        game.debugSpawnEnemyForTest(dronePos);
        const int enemy = game.debugLastSpawnedEnemyForTest();
        CHECK(enemy >= 0);
        const float before = game.debugEnemyHealthForTest(enemy);
        game.debugPlaceEnemyForTest(enemy, dronePos);
        game.debugStepForTest(2, kDt);
        CHECK(game.debugAbilityGadgetCountForTest(4) == 0);
        CHECK(!game.debugPilotingDroneForTest());
        CHECK(!game.debugEnemyActiveForTest(enemy) ||
              game.debugEnemyHealthForTest(enemy) < before ||
              game.debugEnemyHealthForTest(enemy) <= 0.0f);
    }

    // ── Grenadier: aim arc toggle + grenade launcher shop ───────────────────
    prepareRole(game, roles::GRENADIER);
    CHECK(game.debugActivateRoleAbilityForTest());         // toggle aim arc
    game.debugBuyItemForTest(economy::ITEM_ROLE_GRENADE_LAUNCHER);
    CHECK(game.debugSecondaryAbilityHudTextForTest());
    CHECK(game.debugActivateSecondaryAbilityForTest());    // secondary: launcher
    glm::vec3 p, v; int type = -1, ammoType = -1;
    CHECK(game.debugLastProjectileForTest(p, v, type, ammoType));
    CHECK(type == 1);                                      // grenade projectile

    // ── Saboteur: trip trap + decoy + extra traps ───────────────────────────
    prepareRole(game, roles::SABOTEUR);
    CHECK(game.debugRoleAbilityUsesLeftForTest() == 2);
    {
        const glm::vec3 minePos = game.debugAbilityAimPointForTest(3.5f);
        game.debugSpawnEnemyForTest(minePos);
        const int victim = game.debugLastSpawnedEnemyForTest();
        CHECK(victim >= 0);
        const float before = game.debugEnemyHealthForTest(victim);
        CHECK(game.debugActivateRoleAbilityForTest());
        CHECK(game.debugPlacedMineCountForTest() == 1);
        CHECK(game.debugRoleAbilityUsesLeftForTest() == 1);
        game.debugStepForTest(55, kDt);                    // let the mine arm
        game.debugPlaceEnemyForTest(victim, minePos);      // step onto it
        game.debugStepForTest(20, kDt);
        CHECK(game.debugPlacedMineCountForTest() == 0);     // triggered
        CHECK(!game.debugEnemyActiveForTest(victim) ||
              game.debugEnemyHealthForTest(victim) < before);
    }
    game.debugBuyItemForTest(economy::ITEM_ROLE_EXTRA_TRAPS);
    game.debugBuyItemForTest(economy::ITEM_ROLE_DECOY);
    CHECK(game.debugRoleAbilityUsesLeftForTest() == 5);    // 1 trap + 2 traps + 2 decoys
    CHECK(game.debugSecondaryAbilityHudTextForTest());
    game.debugResetRoleAbilityStateForTest();
    CHECK(game.debugActivateSecondaryAbilityForTest());    // secondary: decoy
    CHECK(game.debugAbilityGadgetCountForTest(7) == 1);    // DECOY

    // ── Marksman: AP default, faster reload, steady aim, APHE shop ──────────
    prepareRole(game, roles::MARKSMAN);
    game.debugClearWeaponUpgradesForTest();                // clean attachment test
    game.debugSelectWeaponForTest(0);                      // pistol
    CHECK(game.debugAmmoTypeForTest() == static_cast<int>(ammo::AP));
    const float marksmanReload = game.debugWeaponReloadDurationForTest();
    CHECK(marksmanReload > 0.0f && marksmanReload < 1.05f);
    CHECK(game.debugActivateRoleAbilityForTest());
    CHECK(game.debugAbilityBuffTimeForTest() > 0.0f);
    CHECK(std::fabs(game.debugWeaponControlForTest() - 1.0f) < 0.001f);
    game.debugSetPlayerHealthForTest(100.0f);
    game.debugSetArmorForTest(0);
    game.debugDamagePlayerWithAmmoForTest(1.0f, ammo::FMJ);
    CHECK(std::fabs(game.debugWeaponControlForTest() - 1.0f) < 0.001f);
    game.debugBuyItemForTest(economy::ITEM_ROLE_APHE_ROUNDS);
    CHECK(game.debugHasRoleItemForTest(economy::ITEM_ROLE_APHE_ROUNDS));
    CHECK(roles::allowsAmmoInMode(roles::MARKSMAN, ammo::APHE, 0));
    CHECK(!roles::allowsAmmoInMode(roles::SNIPER, ammo::APHE, 0));

    // ── HUD readout exists while a role is active ───────────────────────────
    CHECK(game.debugRoleAbilityHudTextForTest());

    std::printf("role_ability_test: %s (%d failures)\n",
                failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
