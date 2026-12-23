// Flamethrower simulation regression test.
//
// Verifies the weapon wiring (buy / equip / HUD viewmodel) and the new physics
// elements: fuel-jet drag + buoyancy, direct flame hits with burn DoT, burning
// fuel pooling into ground fire, and solid cover stopping the stream.

#include "core/game.hpp"
#include "engine/map.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static const float kDt = 1.0f / 60.0f;

namespace {

std::unique_ptr<Map> makeFloorMap(bool withWall) {
    auto map = std::make_unique<Map>();
    map->setDimensions(glm::vec3(60.0f, 20.0f, 60.0f));
    map->addBlock(MapBlock(glm::vec3(0.0f, -0.5f, 0.0f),
                           glm::vec3(40.0f, 1.0f, 40.0f),
                           0, 0, true, glm::vec3(0.35f)));
    if (withWall) {
        map->addBlock(MapBlock(glm::vec3(3.0f, 2.0f, 0.0f),
                               glm::vec3(0.4f, 4.0f, 8.0f),
                               1, 1, true, glm::vec3(0.5f)));
    }
    return map;
}

} // namespace

int main() {
    Game game(800, 600);
    game.init();

    // ── Buying / equipping / viewmodel ──────────────────────────────────────
    if (!game.debugStartMapWithModeForTest("simple.map", 0)) {
        std::printf("FAIL: could not start free-play map\n");
        return 1;
    }
    game.debugStepForTest(5, kDt);
    game.debugBuyItemForTest(economy::ITEM_PRIMARY_FLAMETHROWER);
    CHECK(game.debugWeaponOwnedForTest(14));
    CHECK(game.debugWeaponForTest() == 14);
    CHECK(game.debugWeaponCapacityForTest() == 100);
    CHECK(game.debugWeaponReserveForTest() == 300);
    game.debugBuyUpgradeForTest(14, weapon_defs::UPG_EXTENDED_MAG);
    CHECK(game.debugWeaponCapacityForTest() == 150);
    game.render();
    CHECK(game.debugViewmodelInstancesLastFrame() > 0 ||
          game.debugViewmodelModelsLastFrame() > 0);

    // ── Fuel jet physics: drag brakes it, buoyancy lifts hot gas ────────────
    CHECK(game.debugInstallMapForTest(makeFloorMap(false)));
    game.debugStepForTest(2, kDt);
    CHECK(game.debugSpawnFlameForTest(glm::vec3(0.0f, 6.0f, 0.0f),
                                      glm::vec3(0.0f, 0.0f, -24.0f)));
    glm::vec3 pos0(0.0f), vel0(0.0f);
    CHECK(game.debugFirstFlameForTest(pos0, vel0));
    game.debugStepForTest(12, kDt);
    glm::vec3 pos1(0.0f), vel1(0.0f);
    CHECK(game.debugFirstFlameForTest(pos1, vel1));
    CHECK(glm::length(vel1) < glm::length(vel0) * 0.75f);
    CHECK(pos1.z < pos0.z - 0.5f);
    CHECK(vel1.y > 0.01f);   // hot gas rises once ignited
    game.debugStepForTest(120, kDt);   // burn out

    // ── Direct hit + burn DoT ────────────────────────────────────────────────
    game.debugSpawnEnemyForTest(glm::vec3(1.0f, 0.0f, 0.0f));
    const int target = game.debugLastSpawnedEnemyForTest();
    CHECK(target >= 0);
    game.debugPlaceEnemyForTest(target, glm::vec3(1.0f, 0.0f, 0.0f));
    const float beforeHit = game.debugEnemyHealthForTest(target);
    CHECK(game.debugSpawnFlameForTest(glm::vec3(0.2f, 1.0f, 0.0f),
                                      glm::vec3(20.0f, 0.0f, 0.0f), 0.5f));
    game.debugStepForTest(8, kDt);
    CHECK(game.debugEnemyHealthForTest(target) < beforeHit);
    CHECK(game.debugEnemyBurnForTest(target) > 0.0f);
    const float afterDirect = game.debugEnemyHealthForTest(target);
    game.debugStepForTest(30, kDt);
    CHECK(game.debugEnemyHealthForTest(target) < afterDirect);

    // ── Burning fuel pools on the floor and burns bodies standing in it ────
    if (!game.debugInstallMapForTest(makeFloorMap(false))) {
        std::printf("FAIL: could not install floor map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSpawnEnemyForTest(glm::vec3(6.0f, 0.0f, 0.0f));
    const int fireTarget = game.debugLastSpawnedEnemyForTest();
    game.debugPlaceEnemyForTest(fireTarget, glm::vec3(6.0f, 0.0f, 0.0f));
    const float beforeFire = game.debugEnemyHealthForTest(fireTarget);
    CHECK(game.debugSpawnFlameForTest(glm::vec3(6.0f, 1.2f, 0.0f),
                                      glm::vec3(0.0f, -14.0f, 0.0f), 0.5f));
    game.debugStepForTest(12, kDt);
    CHECK(game.debugActiveFirePatchesForTest() > 0);
    game.debugStepForTest(45, kDt);
    CHECK(game.debugEnemyHealthForTest(fireTarget) < beforeFire);
    CHECK(game.debugEnemyBurnForTest(fireTarget) > 0.0f);

    // ── Solid wall stops the jet (no pooling on the vertical face) ──────────
    if (!game.debugInstallMapForTest(makeFloorMap(true))) {
        std::printf("FAIL: could not install wall map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    CHECK(game.debugSpawnFlameForTest(glm::vec3(0.0f, 1.5f, 0.0f),
                                      glm::vec3(30.0f, 0.0f, 0.0f), 0.5f));
    game.debugStepForTest(8, kDt);
    CHECK(game.debugActiveFlameProjectilesForTest() == 0);
    CHECK(game.debugActiveFirePatchesForTest() == 0);

    // ── Sustained trigger stream consumes fuel and spawns puffs ─────────────
    if (!game.debugStartMapWithModeForTest("simple.map", 0)) {
        std::printf("FAIL: could not restart free-play map\n");
        return 1;
    }
    game.gameSettings().infiniteAmmo = false;
    game.applySettingsForTest();
    game.debugStepForTest(2, kDt);
    game.debugBuyItemForTest(economy::ITEM_PRIMARY_FLAMETHROWER);
    CHECK(game.debugWeaponForTest() == 14);
    CHECK(game.debugCurrentAmmo() == 100);
    game.debugSetViewForTest(glm::vec3(0.0f, 1.7f, 0.0f), 0.0f, 0.0f);
    int maxFlames = 0;
    for (int i = 0; i < 40; ++i) {
        game.debugShootForTest();
        game.debugStepForTest(1, kDt);
        maxFlames = std::max(maxFlames, game.debugActiveFlameProjectilesForTest());
    }
    CHECK(maxFlames > 4);
    CHECK(game.debugCurrentAmmo() < 100);
    game.render();   // active flame puffs / alpha-blended volumes draw cleanly

    std::printf(failures ? "FLAMETHROWER TEST: %d FAILURES\n"
                         : "FLAMETHROWER TEST: ALL OK\n", failures);
    game.cleanup();
    return failures ? 1 : 0;
}
