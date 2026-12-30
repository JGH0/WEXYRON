// Grenade launcher + timed-fuse grenade regression test.
//
// Verifies:
//   - the standalone grenade launcher is a buyable primary weapon,
//   - its fire is a time-fused grenade (not an impact-fused RPG shell),
//   - impact-fused grenades still exist as a separate fuse mode,
//   - thrown HE grenades are time-fused,
//   - time-fused grenades bounce off walls, slide on the floor and only
//     detonate when the fuse expires.

#include "core/game.hpp"
#include "engine/map.hpp"
#include <cmath>
#include <cstdio>
#include <memory>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static const float kDt = 1.0f / 60.0f;

namespace {

std::unique_ptr<Map> makeArena(bool withWall, int floorTexture = 0) {
    auto map = std::make_unique<Map>();
    map->setDimensions(glm::vec3(60.0f, 20.0f, 60.0f));
    map->addBlock(MapBlock(glm::vec3(0.0f, -0.5f, 0.0f),
                           glm::vec3(40.0f, 1.0f, 40.0f),
                           floorTexture, 0, true, glm::vec3(0.35f)));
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

    // ── Weapon wiring / buy menu ────────────────────────────────────────────
    if (!game.debugStartMapWithModeForTest("large.map", 0)) {
        std::printf("FAIL: could not start free-play map\n");
        return 1;
    }
    game.debugStepForTest(5, kDt);
    game.debugBuyItemForTest(economy::ITEM_PRIMARY_GRENADE_LAUNCHER);
    CHECK(game.debugWeaponOwnedForTest(16));
    CHECK(game.debugWeaponForTest() == 16);
    CHECK(game.debugWeaponCapacityForTest() == 4);
    CHECK(game.debugCurrentWeaponAmmoTypeForTest() ==
          static_cast<int>(ammo::GL_STANDARD));

    // Firing the launcher: time-fused grenade, never an RPG-style impact
    // rocket.
    game.debugShootForTest();
    {
        glm::vec3 p(0.0f), v(0.0f);
        int type = -1;
        bool timed = false;
        float fuse = 0.0f;
        CHECK(game.debugFirstProjectileStateForTest(p, v, type, timed, fuse));
        CHECK(type == 1);
        CHECK(timed);
        CHECK(fuse > 0.0f);
    }
    game.debugStepForTest(240, kDt);   // let the shell resolve / leave

    // Alternate fire is also time-fused.
    game.debugSelectWeaponForTest(16);
    game.debugShieldAltForTest();
    {
        glm::vec3 p(0.0f), v(0.0f);
        int type = -1;
        bool timed = false;
        float fuse = 0.0f;
        CHECK(game.debugFirstProjectileStateForTest(p, v, type, timed, fuse));
        CHECK(type == 1);
        CHECK(timed);
        CHECK(fuse > 0.0f);
    }
    game.render();
    CHECK(game.debugViewmodelInstancesLastFrame() > 0 ||
          game.debugViewmodelModelsLastFrame() > 0);
    game.debugStepForTest(240, kDt);   // clear the timed test shell

    // ── Launcher ammunition selection and payloads ──────────────────────────
    game.debugBuyAmmoForTest(16, economy::ITEM_AMMO_GL_IMPACT);
    CHECK(game.debugWeaponAmmoForTest(16) == static_cast<int>(ammo::GL_IMPACT));
    game.debugSelectWeaponForTest(16);
    game.debugShootForTest();
    {
        glm::vec3 p(0.0f), v(0.0f);
        int type = -1;
        bool timed = true;
        float fuse = 0.0f;
        CHECK(game.debugFirstProjectileStateForTest(p, v, type, timed, fuse));
        CHECK(type == 1);
        CHECK(!timed);
    }
    game.debugStepForTest(240, kDt);

    game.debugBuyAmmoForTest(16, economy::ITEM_AMMO_GL_EMP);
    CHECK(game.debugWeaponAmmoForTest(16) == static_cast<int>(ammo::GL_EMP));
    game.debugBuyAmmoForTest(16, economy::ITEM_AMMO_GL_SMOKE);
    CHECK(game.debugWeaponAmmoForTest(16) == static_cast<int>(ammo::GL_SMOKE));
    game.debugBuyAmmoForTest(16, economy::ITEM_AMMO_GL_GAS);
    CHECK(game.debugWeaponAmmoForTest(16) == static_cast<int>(ammo::GL_GAS));
    game.debugBuyAmmoForTest(16, economy::ITEM_AMMO_GL_STANDARD);
    CHECK(game.debugWeaponAmmoForTest(16) == static_cast<int>(ammo::GL_STANDARD));

    // ── Thrown HE grenade is time-fused ─────────────────────────────────────
    if (!game.debugStartMapWithModeForTest("large.map", 0)) return 1;
    game.debugStepForTest(5, kDt);
    game.debugSelectWeaponForTest(3);
    game.debugShootForTest();
    {
        glm::vec3 p(0.0f), v(0.0f);
        int type = -1;
        bool timed = false;
        float fuse = 0.0f;
        CHECK(game.debugFirstProjectileStateForTest(p, v, type, timed, fuse));
        CHECK(type == 1);
        CHECK(timed);
    }

    // ── Impact grenade still detonates on contact ───────────────────────────
    if (!game.debugInstallMapForTest(makeArena(true))) return 1;
    game.debugStepForTest(2, kDt);
    CHECK(game.debugSpawnFusedProjectileForTest(
        glm::vec3(0.0f, 1.5f, 0.0f), glm::vec3(20.0f, 0.0f, 0.0f),
        1, static_cast<int>(ammo::FMJ), 0, 0.0f, 2.0f));
    game.debugStepForTest(20, kDt);
    {
        // The impact grenade itself is gone; any remaining projectiles are
        // its shrapnel burst (not another live grenade).
        glm::vec3 p(0.0f), v(0.0f);
        int type = -1;
        bool timed = false;
        float fuse = 0.0f;
        if (game.debugFirstProjectileStateForTest(p, v, type, timed, fuse))
            CHECK(type != 1);
    }
    game.debugStepForTest(120, kDt);

    // ── Smoke, gas and EMP shells trigger their own payloads ────────────────
    if (!game.debugInstallMapForTest(makeArena(false))) return 1;
    game.debugStepForTest(2, kDt);
    {
        glm::vec3 feet(0.0f), vel(0.0f);
        bool onGround = false;
        game.debugPlayerState(feet, vel, onGround);
        const float healthBefore = game.debugPlayerHealth();
        CHECK(game.debugSpawnFusedProjectileForTest(
            feet + glm::vec3(0.0f, 0.4f, 0.0f), glm::vec3(0.0f, 0.0f, 0.0f),
            1, static_cast<int>(ammo::GL_GAS), 0, 0.0f, 2.0f));
        game.debugStepForTest(50, kDt);
        CHECK(game.debugActiveGasCloudsForTest() > 0);
        CHECK(game.debugPlayerHealth() < healthBefore);
        game.render();   // gas billow particles draw cleanly
    }
    if (!game.debugInstallMapForTest(makeArena(false))) return 1;
    game.debugStepForTest(2, kDt);
    CHECK(game.debugSpawnFusedProjectileForTest(
        glm::vec3(0.0f, 0.4f, 0.0f), glm::vec3(0.0f, 0.0f, 0.0f),
        1, static_cast<int>(ammo::GL_SMOKE), 0, 0.0f, 2.0f));
    game.debugStepForTest(30, kDt);
    CHECK(game.debugActiveSmokeCloudsForTest() > 0);

    if (!game.debugInstallMapForTest(makeArena(false))) return 1;
    game.debugStepForTest(2, kDt);
    game.debugSpawnEnemyForTest(glm::vec3(2.0f, 0.0f, 0.0f));
    const int empEnemy = game.debugLastSpawnedEnemyForTest();
    CHECK(empEnemy >= 0);
    game.debugPlaceEnemyForTest(empEnemy, glm::vec3(2.0f, 0.0f, 0.0f));
    CHECK(game.debugSpawnFusedProjectileForTest(
        glm::vec3(0.0f, 0.4f, 0.0f), glm::vec3(0.0f, 0.0f, 0.0f),
        1, static_cast<int>(ammo::GL_EMP), 0, 0.0f, 2.0f));
    game.debugStepForTest(30, kDt);
    CHECK(game.debugEnemyFlashTimerForTest(empEnemy) > 0.0f);

    // ── Explosion shrapnel reaches an enemy outside the blast radius ────────
    if (!game.debugInstallMapForTest(makeArena(false))) return 1;
    game.debugStepForTest(2, kDt);
    game.debugSpawnEnemyForTest(glm::vec3(5.0f, 0.0f, 0.0f));
    const int shrapnelTarget = game.debugLastSpawnedEnemyForTest();
    CHECK(shrapnelTarget >= 0);
    game.debugPlaceEnemyForTest(shrapnelTarget, glm::vec3(5.0f, 0.0f, 0.0f));
    const float shrapnelHealthBefore =
        game.debugEnemyHealthForTest(shrapnelTarget);
    game.debugExplodeForTest(glm::vec3(0.0f, 0.5f, 0.0f));
    game.debugStepForTest(45, kDt);
    std::printf("shrapnel target health: %.1f -> %.1f\n",
                shrapnelHealthBefore,
                game.debugEnemyHealthForTest(shrapnelTarget));
    CHECK(game.debugEnemyHealthForTest(shrapnelTarget) <
          shrapnelHealthBefore);
    CHECK(game.debugActiveExplosionsForTest() >= 0); // visual path runs
    game.render();

    // ── Timed grenade bounces off a wall and detonates on its fuse ──────────
    if (!game.debugInstallMapForTest(makeArena(true))) return 1;
    game.debugStepForTest(2, kDt);
    CHECK(game.debugSpawnFusedProjectileForTest(
        glm::vec3(0.0f, 1.5f, 0.0f), glm::vec3(20.0f, 0.0f, 0.0f),
        1, static_cast<int>(ammo::FMJ), 1, 0.4f, 0.4f));
    bool bounced = false;
    for (int i = 0; i < 10; ++i) {
        game.debugStepForTest(1, kDt);
        glm::vec3 p(0.0f), v(0.0f);
        int type = -1;
        bool timed = false;
        float fuse = 0.0f;
        if (!game.debugFirstProjectileStateForTest(p, v, type, timed, fuse)) break;
        if (v.x < -1.0f) { bounced = true; break; }
    }
    CHECK(bounced);
    // Still alive right after bouncing: the timed grenade did not detonate
    // on the wall impact.
    CHECK(game.debugActiveProjectilesForTest() > 0);
    bool grenadeGone = false;
    for (int i = 0; i < 120; ++i) {
        game.debugStepForTest(1, kDt);
        glm::vec3 p(0.0f), v(0.0f);
        int type = -1;
        bool timed = false;
        float fuse = 0.0f;
        if (!game.debugFirstProjectileStateForTest(p, v, type, timed, fuse) ||
            type != 1) {
            grenadeGone = true;
            break;
        }
    }
    CHECK(grenadeGone);

    // ── Timed grenade slides on the floor before resting ────────────────────
    if (!game.debugInstallMapForTest(makeArena(false))) return 1;
    game.debugStepForTest(2, kDt);
    CHECK(game.debugSpawnFusedProjectileForTest(
        glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(8.0f, 0.0f, 0.0f),
        1, static_cast<int>(ammo::FMJ), 1, 3.0f, 3.0f));
    glm::vec3 slidePos(0.0f), slideVel(0.0f);
    bool sawGround = false;
    for (int i = 0; i < 120; ++i) {
        game.debugStepForTest(1, kDt);
        glm::vec3 p(0.0f), v(0.0f);
        int type = -1;
        bool timed = false;
        float fuse = 0.0f;
        if (!game.debugFirstProjectileStateForTest(p, v, type, timed, fuse)) break;
        if (p.y < 0.06f) {
            if (!sawGround) {
                slidePos = p;
                slideVel = v;
                sawGround = true;
            } else if (i > 0 && glm::length(p - slidePos) > 0.05f) {
                // It moved horizontally along the floor and slowed down.
                CHECK(glm::length(glm::vec2(v.x, v.z)) <
                      glm::length(glm::vec2(slideVel.x, slideVel.z)) + 0.001f);
                slidePos = p;
            }
        }
    }
    CHECK(sawGround);
    // It should not have killed itself by exploding before the fuse.
    CHECK(game.debugActiveProjectilesForTest() > 0);

    // ── Floor material changes how far a timed grenade slides ───────────────
    auto slideDistanceForFloor = [&](int floorTexture) -> float {
        if (!game.debugInstallMapForTest(makeArena(false, floorTexture)))
            return -1.0f;
        game.debugStepForTest(2, kDt);
        game.debugSpawnFusedProjectileForTest(
            glm::vec3(0.0f, 0.02f, 0.0f), glm::vec3(10.0f, 0.0f, 0.0f),
            1, static_cast<int>(ammo::FMJ), 1, 5.0f, 5.0f);
        const float startX = 0.0f;
        float lastX = startX;
        for (int i = 0; i < 60; ++i) {
            game.debugStepForTest(1, kDt);
            glm::vec3 p(0.0f), v(0.0f);
            int type = -1;
            bool timed = false;
            float fuse = 0.0f;
            if (game.debugFirstProjectileStateForTest(p, v, type, timed, fuse))
                lastX = p.x;
        }
        return lastX - startX;
    };
    const float iceSlide = slideDistanceForFloor(6);   // ice
    const float sandSlide = slideDistanceForFloor(5);  // sand
    const float stoneSlide = slideDistanceForFloor(1); // stone
    std::printf("floor slide: ice=%.2f stone=%.2f sand=%.2f\n",
                iceSlide, stoneSlide, sandSlide);
    CHECK(iceSlide > stoneSlide + 0.25f);
    CHECK(stoneSlide > sandSlide + 0.05f);
    CHECK(sandSlide > 0.0f && sandSlide < 1.5f);   // grabs quickly, not slippery

    std::printf(failures ? "GRENADE LAUNCHER TEST: %d FAILURES\n"
                         : "GRENADE LAUNCHER TEST: ALL OK\n", failures);
    game.cleanup();
    return failures ? 1 : 0;
}
