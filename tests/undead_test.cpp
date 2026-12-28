// Undead mode smoke / regression test.
//
// Verifies the data-driven wave rules, starter loadout, typed undead stats and
// kill rewards, wave progression (spawn -> clear -> reward -> next wave),
// melee chase/attack AI, and paid cargo-drop delivery (money deducted when
// ordered, gear applied only once the parachute crate lands).

#include "core/game.hpp"
#include "game/undead.hpp"
#include "engine/map.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static const float kDt = 1.0f / 60.0f;

namespace {
std::unique_ptr<Map> makeFloorMap() {
    auto map = std::make_unique<Map>();
    map->setDimensions(glm::vec3(60.0f, 20.0f, 60.0f));
    map->addBlock(MapBlock(glm::vec3(0.0f, -0.5f, 0.0f),
                           glm::vec3(50.0f, 1.0f, 50.0f),
                           0, 0, true, glm::vec3(0.35f)));
    return map;
}

std::unique_ptr<Map> makeRotatedBarrierMap() {
    auto map = makeFloorMap();
    // Thick yawed slab directly on the straight line between (-4,0,0) and
    // (4,0,0). A direct chase gets pinned; pathfinding must go around it.
    map->addBlock(MapBlock(glm::vec3(0.0f, 2.0f, 0.0f),
                           glm::vec3(1.2f, 4.0f, 5.0f),
                           1, 1, true, glm::vec3(0.5f), 45.0f, 0.0f));
    return map;
}

std::unique_ptr<Map> makeStairMap() {
    auto map = std::make_unique<Map>();
    // Odd cell count keeps 1 m nav cell centres on integer coordinates, so
    // every 1 m stair tread gets its own node.
    map->setDimensions(glm::vec3(61.0f, 20.0f, 61.0f));
    map->addBlock(MapBlock(glm::vec3(0.0f, -0.5f, 0.0f),
                           glm::vec3(61.0f, 1.0f, 61.0f),
                           0, 0, true, glm::vec3(0.35f)));
    // Six 0.30-high steps rising toward -Z, leading to a 1.8-high platform.
    for (int i = 0; i < 6; ++i) {
        const float top = 0.30f * static_cast<float>(i + 1);
        const float z = 4.0f - static_cast<float>(i);
        map->addBlock(MapBlock(glm::vec3(0.0f, top * 0.5f, z),
                               glm::vec3(4.0f, top, 1.0f),
                               1, 1, true, glm::vec3(0.5f)));
    }
    map->addBlock(MapBlock(glm::vec3(0.0f, 0.9f, -4.5f),
                           glm::vec3(4.0f, 1.8f, 6.0f),
                           1, 1, true, glm::vec3(0.5f)));
    return map;
}

std::unique_ptr<Map> makeIsolatedPlayerMap() {
    auto map = makeFloorMap();
    // Player inside a closed room; enemies outside cannot path to that nav
    // component. They must fall back to cheap wandering toward the player,
    // without hammering A* every frame.
    const float wallH = 4.0f;
    map->addBlock(MapBlock(glm::vec3(2.2f, wallH * 0.5f, 0.0f),
                           glm::vec3(0.4f, wallH, 4.8f),
                           1, 1, true, glm::vec3(0.5f)));
    map->addBlock(MapBlock(glm::vec3(-2.2f, wallH * 0.5f, 0.0f),
                           glm::vec3(0.4f, wallH, 4.8f),
                           1, 1, true, glm::vec3(0.5f)));
    map->addBlock(MapBlock(glm::vec3(0.0f, wallH * 0.5f, 2.2f),
                           glm::vec3(4.8f, wallH, 0.4f),
                           1, 1, true, glm::vec3(0.5f)));
    map->addBlock(MapBlock(glm::vec3(0.0f, wallH * 0.5f, -2.2f),
                           glm::vec3(4.8f, wallH, 0.4f),
                           1, 1, true, glm::vec3(0.5f)));
    return map;
}

std::unique_ptr<Map> makeCeilingMap() {
    auto map = makeFloorMap();
    // A platform with its walkable top at y = 3.0 and underside at y = 2.2.
    map->addBlock(MapBlock(glm::vec3(0.0f, 2.6f, 0.0f),
                           glm::vec3(6.0f, 0.8f, 6.0f),
                           1, 1, true, glm::vec3(0.5f)));
    return map;
}
} // namespace

int main() {
    // ── Data table ──────────────────────────────────────────────────────────
    CHECK(undead::def(undead::WALKER).reward > 0);
    CHECK(undead::def(undead::BOSS).boss);
    CHECK(undead::def(undead::GHOST_LADY).boss);
    CHECK(!undead::def(undead::PHIL_THE_STICK).boss);
    CHECK(undead::isBossBarKind(undead::GHOST_LADY));
    CHECK(undead::isBossBarKind(undead::PHIL_THE_STICK));
    CHECK(std::fabs(undead::philSizeHealthMult(1.0f) - 1.0f) < 0.001f);
    CHECK(std::fabs(undead::philSizeSpeedMult(1.0f) - 1.0f) < 0.001f);
    CHECK(std::fabs(undead::philSizeDamageMult(1.0f) - 1.0f) < 0.001f);
    CHECK(undead::philSizeHealthMult(1.5f) > 1.5f);
    CHECK(undead::philSizeSpeedMult(1.5f) > 1.0f);
    CHECK(undead::philSizeDamageMult(1.5f) > 1.0f);
    CHECK(undead::healthScale(5) > undead::healthScale(1));
    CHECK(undead::damageScale(5) > undead::damageScale(1));
    CHECK(undead::waveClearReward(5) > undead::waveClearReward(1));
    CHECK(undead::composition(1).bosses == 0);
    CHECK(undead::composition(3).brutes > 0);
    CHECK(undead::composition(5).phils == 1);
    CHECK(undead::composition(5).total() == 1);
    CHECK(undead::composition(5).bosses == 0);
    CHECK(undead::composition(10).ghostLadies == 1);
    CHECK(undead::composition(10).phils >= 1);
    CHECK(undead::composition(10).bosses == 0);
    CHECK(undead::composition(11).phils >= 1);
    CHECK(undead::composition(15).bosses >= 1);
    CHECK(undead::composition(15).total() > undead::composition(1).total());

    Game game(800, 600);
    game.init();

    // ── Mode start: starter loadout + paid economy ──────────────────────────
    if (!game.debugStartMapWithModeForTest("large.map", Game::UNDEAD)) {
        std::printf("FAIL: could not start undead map\n");
        return 1;
    }
    CHECK(game.debugGameMode() == Game::UNDEAD);
    CHECK(game.debugMoneyForTest() == economy::kStartingMoney);
    CHECK(game.debugWeaponOwnedForTest(0));    // pistol
    CHECK(game.debugWeaponOwnedForTest(5));    // knife
    CHECK(!game.debugWeaponOwnedForTest(1));   // no free shotgun
    CHECK(!game.debugWeaponOwnedForTest(2));   // no free sniper
    CHECK(!game.debugWeaponOwnedForTest(3));   // no free HE
    CHECK(!game.debugWeaponOwnedForTest(4));   // no free flashbang
    CHECK(game.debugWeaponForTest() == 0);
    CHECK(!game.debugUndeadWaveActiveForTest());
    CHECK(game.debugUndeadWaveForTest() == 0);

    // Infinite ammo must stay off in the paid survival mode.
    game.gameSettings().infiniteAmmo = true;
    game.applySettingsForTest();
    game.debugSelectWeaponForTest(0);
    CHECK(!game.debugWeaponInfiniteForTest());
    game.gameSettings().infiniteAmmo = false;
    game.applySettingsForTest();

    // ── Cargo drop: order charges immediately, crate waits to be opened ─────
    if (!game.debugInstallMapForTest(makeFloorMap())) {
        std::printf("FAIL: could not install floor map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    const int moneyBeforeOrder = game.debugMoneyForTest();
    game.debugBuyItemForTest(economy::ITEM_KEVLAR);
    CHECK(game.debugMoneyForTest() == moneyBeforeOrder - economy::price(economy::ITEM_KEVLAR));
    CHECK(game.debugArmorForTest() == 0);                 // not applied yet
    CHECK(game.debugSupplyDropCountForTest() == 1);
    CHECK(game.debugSupplyPlaneActiveForTest());
    CHECK(game.debugCanOpenBuyMenuForTest());

    glm::vec3 crate0 = game.debugSupplyDropPositionForTest(0);
    bool landedAtSomePoint = false;
    for (int i = 0; i < 900 && !landedAtSomePoint; ++i) {
        game.debugStepForTest(1, kDt);
        landedAtSomePoint = game.debugSupplyDropLandedForTest(0);
    }
    const glm::vec3 crate1 = game.debugSupplyDropPositionForTest(0);
    CHECK(landedAtSomePoint);
    CHECK(crate1.y < crate0.y - 5.0f);
    // Landing alone must not grant the gear: the crate stays on the ground
    // until the player walks over and opens it with E.
    CHECK(game.debugArmorForTest() == 0);
    CHECK(!game.debugSupplyDropDeliveredForTest(0));
    CHECK(!game.debugOpenSupplyCrateForTest());          // too far away
    game.debugSetFeetForTest(glm::vec3(crate1.x, 0.0f, crate1.z));
    game.debugStepForTest(1, kDt);
    CHECK(game.debugOpenSupplyCrateForTest());
    CHECK(game.debugArmorForTest() == 100);
    CHECK(game.debugSupplyDropDeliveredForTest(0));
    // Once opened the payload is consumed; it cannot be collected twice.
    CHECK(!game.debugOpenSupplyCrateForTest());
    for (int i = 0; i < 150; ++i) game.debugStepForTest(1, kDt);
    CHECK(game.debugSupplyDropCountForTest() == 0);
    CHECK(game.debugArmorForTest() == 100);

    // ── Typed undead stats + kill reward + boss reward ──────────────────────
    if (!game.debugInstallMapForTest(makeFloorMap())) {
        std::printf("FAIL: could not reinstall floor map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);

    const int moneyBeforeKills = game.debugMoneyForTest();
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(6.0f, 0.0f, 6.0f));
    const int walker = game.debugLastSpawnedEnemyForTest();
    CHECK(walker >= 0);
    CHECK(game.debugEnemyKindForTest(walker) == undead::WALKER);
    CHECK(std::fabs(game.debugEnemyHealthForTest(walker) - 80.0f) < 0.01f);
    game.debugDamageEnemyForTest(walker, 999.0f);
    CHECK(game.debugMoneyForTest() ==
          std::min(economy::kMaxMoney,
                   moneyBeforeKills + undead::def(undead::WALKER).reward));

    // Clear dead body slots so the boss can spawn.
    for (int i = 0; i < 240; ++i) game.debugStepForTest(1, kDt);
    const int moneyBeforeBoss = game.debugMoneyForTest();
    game.debugSpawnUndeadForTest(undead::BOSS, glm::vec3(-6.0f, 0.0f, 6.0f));
    const int boss = game.debugLastSpawnedEnemyForTest();
    CHECK(boss >= 0);
    CHECK(game.debugEnemyKindForTest(boss) == undead::BOSS);
    CHECK(game.debugEnemyMaxHealthForTest(boss) > 1000.0f);
    game.debugDamageEnemyForTest(boss, 99999.0f);
    CHECK(game.debugMoneyForTest() ==
          std::min(economy::kMaxMoney,
                   moneyBeforeBoss + undead::def(undead::BOSS).reward));

    // ── Chase + melee attack AI ─────────────────────────────────────────────
    if (!game.debugInstallMapForTest(makeFloorMap())) {
        std::printf("FAIL: could not install AI test map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    glm::vec3 playerFeet, playerVel;
    bool playerGround = false;
    game.debugPlayerState(playerFeet, playerVel, playerGround);
    const glm::vec3 startFeet = playerFeet + glm::vec3(3.0f, 0.0f, 0.0f);
    game.debugSpawnUndeadForTest(undead::WALKER, startFeet);
    const int chaser = game.debugLastSpawnedEnemyForTest();
    CHECK(chaser >= 0);
    const glm::vec3 beforeChase = game.debugEnemyPositionForTest(chaser);
    for (int i = 0; i < 45; ++i) game.debugStepForTest(1, kDt);
    const glm::vec3 afterChase = game.debugEnemyPositionForTest(chaser);
    const float beforeDist = glm::length(beforeChase - playerFeet);
    const float afterDist = glm::length(afterChase - playerFeet);
    CHECK(afterDist < beforeDist - 0.2f);

    // Put it in reach: the next attack must damage the player.
    game.debugPlaceEnemyForTest(chaser, playerFeet + glm::vec3(1.0f, 0.0f, 0.0f));
    const float healthBefore = game.debugPlayerHealth();
    for (int i = 0; i < 120; ++i) game.debugStepForTest(1, kDt);
    CHECK(game.debugPlayerHealth() < healthBefore);

    // Screamers (and Bloaters) must walk toward the player before their fuse
    // triggers; the melee-only branches used to swallow their movement.
    if (!game.debugInstallMapForTest(makeFloorMap())) {
        std::printf("FAIL: could not install screamer walk map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugStepForTest(2, kDt);
    game.debugSpawnUndeadForTest(undead::SCREAMER, glm::vec3(0.0f, 0.0f, 4.0f));
    const int screamer = game.debugLastSpawnedEnemyForTest();
    CHECK(screamer >= 0);
    const glm::vec3 screamerBefore = game.debugEnemyPositionForTest(screamer);
    for (int i = 0; i < 60; ++i) game.debugStepForTest(1, kDt);
    const glm::vec3 screamerAfter = game.debugEnemyPositionForTest(screamer);
    const float screamerDistBefore = glm::length(screamerBefore - glm::vec3(0.0f));
    const float screamerDistAfter = glm::length(screamerAfter - glm::vec3(0.0f));
    std::printf("screamer walk: %.2f -> %.2f\n", screamerDistBefore,
                screamerDistAfter);
    CHECK(screamerDistAfter < screamerDistBefore - 0.5f);

    // ── Crawler pounce + Thrower hurl abilities ─────────────────────────────
    if (!game.debugInstallMapForTest(makeFloorMap())) {
        std::printf("FAIL: could not install crawler/thrower test map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugSetYawForTest(0.0f);
    game.debugStepForTest(2, kDt);
    game.debugSpawnUndeadForTest(undead::CRAWLER, glm::vec3(8.0f, 0.0f, 0.0f));
    const int crawler = game.debugLastSpawnedEnemyForTest();
    CHECK(crawler >= 0);
    bool crawlerLeapt = false;
    float crawlerPeakY = 0.0f;
    for (int i = 0; i < 180; ++i) {
        game.debugStepForTest(1, kDt);
        crawlerPeakY = std::max(crawlerPeakY,
                                game.debugEnemyPositionForTest(crawler).y);
        crawlerLeapt = crawlerLeapt || game.debugEnemyAirborneForTest(crawler);
        if (crawlerLeapt && crawlerPeakY > 0.30f) break;
    }
    std::printf("crawler leap=%d peakY=%.2f\n", crawlerLeapt ? 1 : 0,
                crawlerPeakY);
    CHECK(crawlerLeapt);
    CHECK(crawlerPeakY > 0.30f);

    if (!game.debugInstallMapForTest(makeFloorMap())) {
        std::printf("FAIL: could not install thrower test map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugSetYawForTest(0.0f);
    game.debugStepForTest(2, kDt);
    // The ally starts outside grab radius: the Thrower must approach it,
    // grab it and hurl it toward the player.
    game.debugSpawnUndeadForTest(undead::THROWER, glm::vec3(8.0f, 0.0f, 0.0f));
    const int thrower = game.debugLastSpawnedEnemyForTest();
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(16.0f, 0.0f, 0.0f));
    const int thrownAlly = game.debugLastSpawnedEnemyForTest();
    CHECK(thrower >= 0);
    CHECK(thrownAlly >= 0);
    bool throwerThrew = false;
    float thrownPeakY = 0.0f;
    for (int i = 0; i < 300; ++i) {
        game.debugStepForTest(1, kDt);
        thrownPeakY = std::max(thrownPeakY,
                               game.debugEnemyPositionForTest(thrownAlly).y);
        throwerThrew = throwerThrew ||
                       (game.debugEnemyAirborneForTest(thrownAlly) &&
                        game.debugEnemyThrownAirborneForTest(thrownAlly));
        if (throwerThrew && thrownPeakY > 0.30f) break;
    }
    std::printf("thrower throw=%d allyPeakY=%.2f\n", throwerThrew ? 1 : 0,
                thrownPeakY);
    CHECK(throwerThrew);
    CHECK(thrownPeakY > 0.30f);

    // ── Pathfinding around a yaw-rotated obstacle ───────────────────────────
    if (!game.debugInstallMapForTest(makeRotatedBarrierMap())) {
        std::printf("FAIL: could not install rotated-barrier map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(4.0f, 0.0f, 0.0f));
    game.debugStepForTest(2, kDt);
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(-4.0f, 0.0f, 0.0f));
    const int pathEnemy = game.debugLastSpawnedEnemyForTest();
    CHECK(pathEnemy >= 0);
    bool hadPath = false;
    float maxBarrierJump = 0.0f;
    glm::vec3 barrierPrev = game.debugEnemyPositionForTest(pathEnemy);
    for (int i = 0; i < 360; ++i) {
        game.debugStepForTest(1, kDt);
        const glm::vec3 now = game.debugEnemyPositionForTest(pathEnemy);
        maxBarrierJump = std::max(maxBarrierJump, glm::length(now - barrierPrev));
        barrierPrev = now;
        hadPath = hadPath || game.debugEnemyHasNavPathForTest(pathEnemy);
    }
    const glm::vec3 pathFeet = game.debugEnemyPositionForTest(pathEnemy);
    const float pathDist = std::sqrt((pathFeet.x - 4.0f) * (pathFeet.x - 4.0f) +
                                     (pathFeet.z - 0.0f) * (pathFeet.z - 0.0f));
    std::printf("rotated barrier: enemy=(%.2f, %.2f, %.2f) dist=%.2f nav=%d\n",
                pathFeet.x, pathFeet.y, pathFeet.z, pathDist,
                game.debugUndeadNavNodeCountForTest());
    CHECK(game.debugUndeadNavReadyForTest());
    CHECK(game.debugUndeadNavNodeCountForTest() > 100);
    CHECK(hadPath);
    CHECK(pathDist < 2.0f);   // routed around the rotated slab, not pinned at it
    CHECK(maxBarrierJump < 0.5f);   // continuous movement, no teleport
    CHECK(!game.debugEnemyActiveForTest(pathEnemy) ||
          (pathFeet.y > -0.5f && pathFeet.y < 0.5f));

    // ── Walking up stairs (no jumping) ──────────────────────────────────────
    if (!game.debugInstallMapForTest(makeStairMap())) {
        std::printf("FAIL: could not install stair map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 1.8f, -4.0f));
    game.debugStepForTest(2, kDt);
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(0.0f, 0.0f, 6.0f));
    const int stairEnemy = game.debugLastSpawnedEnemyForTest();
    CHECK(stairEnemy >= 0);
    float maxStairJump = 0.0f;
    glm::vec3 stairPrev = game.debugEnemyPositionForTest(stairEnemy);
    for (int i = 0; i < 360; ++i) {
        game.debugStepForTest(1, kDt);
        const glm::vec3 now = game.debugEnemyPositionForTest(stairEnemy);
        maxStairJump = std::max(maxStairJump, glm::length(now - stairPrev));
        stairPrev = now;
    }
    const glm::vec3 stairFeet = game.debugEnemyPositionForTest(stairEnemy);
    std::printf("stairs: enemy=(%.2f, %.2f, %.2f) path=%d\n",
                stairFeet.x, stairFeet.y, stairFeet.z,
                game.debugEnemyHasNavPathForTest(stairEnemy) ? 1 : 0);
    CHECK(stairFeet.y > 1.5f);   // reached the top platform by walking up
    CHECK(maxStairJump < 0.8f);  // stair steps are climbed, not teleported

    // ── Melee cannot reach through a ceiling between storeys ────────────────
    if (!game.debugInstallMapForTest(makeCeilingMap())) {
        std::printf("FAIL: could not install ceiling map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 3.0f, 0.0f));   // on the platform
    game.debugStepForTest(2, kDt);
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(0.0f, 0.0f, 0.0f));
    const int ceilingEnemy = game.debugLastSpawnedEnemyForTest();
    CHECK(ceilingEnemy >= 0);
    const float ceilingHealth = game.debugPlayerHealth();
    // Stay below the stuck-recovery timeout so this isolates the melee
    // vertical check itself.
    for (int i = 0; i < 90; ++i) game.debugStepForTest(1, kDt);
    std::printf("ceiling: player health %.0f -> %.0f, enemy y=%.2f\n",
                ceilingHealth, game.debugPlayerHealth(),
                game.debugEnemyPositionForTest(ceilingEnemy).y);
    CHECK(game.debugPlayerHealth() >= ceilingHealth - 0.01f);

    // Same horizontal distance on the same floor must still hit.
    const float sameFloorHealth = game.debugPlayerHealth();
    game.debugSetFeetForTest(glm::vec3(1.0f, 0.0f, 0.0f));
    game.debugStepForTest(2, kDt);
    for (int i = 0; i < 90; ++i) game.debugStepForTest(1, kDt);
    CHECK(game.debugPlayerHealth() < sameFloorHealth);

    // ── Stationary reveal: 5 s wait -> 3 short blinks -> wait 5 s again ────
    if (!game.debugInstallMapForTest(makeCeilingMap())) {
        std::printf("FAIL: could not install reveal test map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 3.0f, 0.0f));
    game.debugStepForTest(2, kDt);
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(0.0f, 0.0f, 0.0f));
    const int revealEnemy = game.debugLastSpawnedEnemyForTest();
    CHECK(revealEnemy >= 0);

    int revealPulses = 0;
    bool prevRevealVisible = false;
    bool prevRevealBlinking = false;
    bool renderedReveal = false;
    float revealTime = 0.0f;
    float firstRevealVisible = -1.0f;
    float firstRevealEnd = -1.0f;
    float secondSequenceStart = -1.0f;
    for (int i = 0; i < 60 * 14; ++i) {
        game.debugStepForTest(1, kDt);
        revealTime += kDt;
        const bool blinking = game.debugEnemyRevealBlinkingForTest(revealEnemy);
        const bool visible = game.debugEnemyRevealVisibleForTest(revealEnemy);
        if (visible && !prevRevealVisible) {
            ++revealPulses;
            if (firstRevealVisible < 0.0f) firstRevealVisible = revealTime;
            if (revealPulses == 4) secondSequenceStart = revealTime;
            if (!renderedReveal) {
                game.render();   // through-wall silhouette draw path
                renderedReveal = true;
            }
        }
        if (prevRevealBlinking && !blinking && firstRevealEnd < 0.0f) {
            firstRevealEnd = revealTime;
        }
        prevRevealVisible = visible;
        prevRevealBlinking = blinking;
    }
    std::printf("reveal: pulses=%d first=%.2f end=%.2f next=%.2f\n",
                revealPulses, firstRevealVisible, firstRevealEnd,
                secondSequenceStart);
    CHECK(revealPulses == 6);   // two complete 3-blink sequences in 14 s
    CHECK(firstRevealVisible >= 4.90f && firstRevealVisible < 5.30f);
    CHECK(firstRevealEnd > firstRevealVisible + 1.0f &&
          firstRevealEnd < firstRevealVisible + 1.4f);
    CHECK(secondSequenceStart - firstRevealEnd >= 4.90f &&
          secondSequenceStart - firstRevealEnd <= 5.35f);
    CHECK(game.debugEnemyStationaryTimeForTest(revealEnemy) >= 0.0f);

    // ── Unreachable player: path-search backoff + wandering toward player ──
    if (!game.debugInstallMapForTest(makeIsolatedPlayerMap())) {
        std::printf("FAIL: could not install isolated-player map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugStepForTest(2, kDt);
    const int searchesBefore = game.debugUndeadPathSearchesForTest();
    for (int i = 0; i < 8; ++i) {
        game.debugSpawnUndeadForTest(
            undead::WALKER,
            glm::vec3(8.0f + static_cast<float>(i % 2) * 1.5f, 0.0f,
                      -4.0f + static_cast<float>(i) * 1.2f));
    }
    const int wanderingEnemy = game.debugLastSpawnedEnemyForTest();
    CHECK(wanderingEnemy >= 0);
    const glm::vec3 wanderStart =
        game.debugEnemyPositionForTest(game.debugLastSpawnedEnemyForTest());
    // Keep a separate reference to the first spawned enemy (slot 0).
    const int firstWanderEnemy = game.debugLastSpawnedEnemyForTest() - 7;
    CHECK(firstWanderEnemy >= 0);
    const glm::vec3 firstWanderStart =
        game.debugEnemyPositionForTest(firstWanderEnemy);
    for (int i = 0; i < 90; ++i) game.debugStepForTest(1, kDt);
    const int searchesDuring = game.debugUndeadPathSearchesForTest() - searchesBefore;
    const glm::vec3 firstWanderEnd =
        game.debugEnemyPositionForTest(firstWanderEnemy);
    const glm::vec3 wanderEnd =
        game.debugEnemyPositionForTest(wanderingEnemy);
    std::printf("unreachable wander: searches=%d moved=%.2f/%.2f\n",
                searchesDuring,
                glm::length(glm::vec2(firstWanderEnd.x - firstWanderStart.x,
                                      firstWanderEnd.z - firstWanderStart.z)),
                glm::length(glm::vec2(wanderEnd.x - wanderStart.x,
                                      wanderEnd.z - wanderStart.z)));
    // At most one cooldown-gated attempt per enemy in this 1.5 s window.
    CHECK(searchesDuring > 0);
    CHECK(searchesDuring <= 10);
    CHECK(glm::length(glm::vec2(firstWanderEnd.x - firstWanderStart.x,
                                firstWanderEnd.z - firstWanderStart.z)) > 0.4f);

    // ── Wave flow: start -> spawns -> clear -> reward -> next wave ──────────
    if (!game.debugInstallMapForTest(makeFloorMap())) {
        std::printf("FAIL: could not install wave test map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    const int startMoney = game.debugMoneyForTest();
    game.debugSetUndeadIntermissionForTest(0.0f);
    game.debugStepForTest(1, kDt);
    CHECK(game.debugUndeadWaveForTest() == 1);
    CHECK(game.debugUndeadWaveActiveForTest());
    const int wave1Total = game.debugUndeadWaveTotalForTest();
    CHECK(wave1Total == undead::composition(1).total());

    bool waveCleared = false;
    for (int frame = 0; frame < 60 * 40 && !waveCleared; ++frame) {
        game.debugStepForTest(1, kDt);
        for (int i = 0; i < 10; ++i) {
            if (game.debugEnemyActiveForTest(i))
                game.debugDamageEnemyForTest(i, 99999.0f);
        }
        waveCleared = !game.debugUndeadWaveActiveForTest() &&
                      game.debugUndeadWaveForTest() == 1;
    }
    CHECK(waveCleared);
    CHECK(game.debugMoneyForTest() >
          startMoney + wave1Total * undead::def(undead::WALKER).reward);
    CHECK(game.debugUndeadIntermissionForTest() > 0.0f);

    game.debugSetUndeadIntermissionForTest(0.0f);
    game.debugStepForTest(1, kDt);
    CHECK(game.debugUndeadWaveForTest() == 2);
    CHECK(game.debugUndeadWaveActiveForTest());
    CHECK(game.debugUndeadWaveTotalForTest() == undead::composition(2).total());

    // Real large multi-storey map: navigation builds cleanly with its yawed
    // blocks, stairs, towers and tunnels.
    if (!game.debugStartMapWithModeForTest("large.map", Game::UNDEAD)) {
        std::printf("FAIL: could not start large undead map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    std::printf("large.map nav nodes: %d\n", game.debugUndeadNavNodeCountForTest());
    CHECK(game.debugUndeadNavReadyForTest());
    CHECK(game.debugUndeadNavNodeCountForTest() > 1000);

    // Real large-map staircase with low side walls: an enemy below must walk
    // up the actual stairs to the raised landing, without any teleport.
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(-10.0f, 3.6f, 12.5f));
    game.debugStepForTest(2, kDt);
    game.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(-10.0f, 0.0f, 24.5f));
    const int largeStairEnemy = game.debugLastSpawnedEnemyForTest();
    CHECK(largeStairEnemy >= 0);
    float maxLargeStairJump = 0.0f;
    glm::vec3 largeStairPrev = game.debugEnemyPositionForTest(largeStairEnemy);
    bool climbedLargeStairs = false;
    for (int i = 0; i < 720 && !climbedLargeStairs; ++i) {
        game.debugStepForTest(1, kDt);
        const glm::vec3 now = game.debugEnemyPositionForTest(largeStairEnemy);
        maxLargeStairJump = std::max(maxLargeStairJump,
                                     glm::length(now - largeStairPrev));
        largeStairPrev = now;
        climbedLargeStairs = now.y > 3.2f;
    }
    const glm::vec3 largeStairFeet =
        game.debugEnemyPositionForTest(largeStairEnemy);
    std::printf("large stairs enemy: pos=(%.2f, %.2f, %.2f) climbed=%d maxJump=%.2f\n",
                largeStairFeet.x, largeStairFeet.y, largeStairFeet.z,
                climbedLargeStairs ? 1 : 0, maxLargeStairJump);
    CHECK(climbedLargeStairs);
    CHECK(maxLargeStairJump < 0.8f);

    // Regression: walking on the large-map stairs next to the 0.7-high side
    // wall could lower the body into the wall and repeatedly lift it on top
    // (UNSTUCK loop at about x=-11.7, y=0.602, z=22.8). Horizontal resolution
    // must clear it once without lifting/looping.
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(-11.701f, 0.602f, 22.835f));
    game.debugStepForTest(30, kDt);
    glm::vec3 stairPlayerFeet, stairPlayerVel;
    bool stairPlayerGround = false;
    game.debugPlayerState(stairPlayerFeet, stairPlayerVel, stairPlayerGround);
    std::printf("large stair overlap fix: feet=(%.3f, %.3f, %.3f) stuck=%d\n",
                stairPlayerFeet.x, stairPlayerFeet.y, stairPlayerFeet.z,
                game.debugPlayerStuck() ? 1 : 0);
    CHECK(!game.debugPlayerStuck());
    CHECK(stairPlayerFeet.x > -11.62f);   // pushed clear of the side wall
    CHECK(std::abs(stairPlayerFeet.y - 0.60f) < 0.12f);  // not lifted onto 0.7 wall
    game.debugStepForTest(60, kDt);
    CHECK(!game.debugPlayerStuck());
    CHECK(std::abs(game.debugFeetY() - 0.60f) < 0.12f);

    // ── Ghost Lady wave-10 boss: solo wave, boss bar, animation states ──────
    if (!game.debugInstallMapForTest(makeFloorMap())) {
        std::printf("FAIL: could not install boss test map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugSetYawForTest(0.0f);
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadWaveForTest(9);
    game.debugSetUndeadIntermissionForTest(0.0f);
    game.debugStepForTest(1, kDt);
    CHECK(game.debugUndeadWaveForTest() == 10);
    CHECK(game.debugUndeadWaveTotalForTest() == undead::composition(10).total());
    CHECK(undead::composition(10).ghostLadies == 1);
    CHECK(undead::composition(10).phils == 1);
    for (int i = 0; i < 240 &&
                     game.debugUndeadAliveForTest() < 2; ++i)
        game.debugStepForTest(1, kDt);
    CHECK(game.debugUndeadAliveForTest() == 2);
    CHECK(game.debugUndeadSpawnsRemainingForTest() == 0);
    int ghost = -1;
    int normalPhil = -1;
    for (int i = 0; i < 10; ++i) {
        if (!game.debugEnemyActiveForTest(i)) continue;
        if (game.debugEnemyKindForTest(i) == static_cast<int>(undead::GHOST_LADY))
            ghost = i;
        if (game.debugEnemyKindForTest(i) == static_cast<int>(undead::PHIL_THE_STICK))
            normalPhil = i;
    }
    CHECK(ghost >= 0);
    CHECK(normalPhil >= 0);
    CHECK(game.debugUndeadBossBarActiveForTest());
    CHECK(game.debugUndeadBossKindForTest() == static_cast<int>(undead::GHOST_LADY));
    CHECK(std::fabs(game.debugUndeadBossHealthFractionForTest() - 1.0f) < 0.01f);
    // Remove the normal-enemy Phil so the Ghost Lady state test is isolated.
    game.debugDamageEnemyForTest(normalPhil, 99999.0f);

    // Put the boss in a deterministic open spot and drive the clip state
    // machine. Mines only deal damage; Cackle is standing-only.
    game.debugPlaceEnemyForTest(ghost, glm::vec3(12.0f, 0.0f, 0.0f));
    game.debugStepForTest(1, kDt);
    CHECK(game.debugEnemyBossActionForTest(ghost) != 0);
    CHECK(game.debugEnemyBossAnimForTest(ghost) ==
          static_cast<int>(undead::BossAnim::Beckon));

    auto waitForBossAnim = [&](int index, undead::BossAnim wanted, int maxFrames) {
        for (int i = 0; i < maxFrames; ++i) {
            if (game.debugEnemyBossAnimForTest(index) == static_cast<int>(wanted))
                return true;
            game.debugStepForTest(1, kDt);
        }
        return game.debugEnemyBossAnimForTest(index) == static_cast<int>(wanted);
    };
    // Stepping on an AP mine only deals blast damage now: no Pratfall/GetUp
    // or forced standing-up interaction.
    const float healthBeforeMine = game.debugEnemyHealthForTest(ghost);
    CHECK(game.debugPlaceApMineForTest(glm::vec3(12.0f, 0.0f, 0.0f)));
    for (int i = 0; i < 100 &&
                     game.debugEnemyHealthForTest(ghost) >= healthBeforeMine; ++i)
        game.debugStepForTest(1, kDt);
    CHECK(game.debugEnemyHealthForTest(ghost) < healthBeforeMine);
    CHECK(game.debugEnemyBossAnimForTest(ghost) ==
          static_cast<int>(undead::BossAnim::Beckon));
    CHECK(waitForBossAnim(ghost, undead::BossAnim::Catwalk, 360));

    const float ghostMaxHealth = game.debugEnemyMaxHealthForTest(ghost);
    const float ghostHealth = game.debugEnemyHealthForTest(ghost);
    game.debugDamageEnemyForTest(ghost, ghostHealth - ghostMaxHealth * 0.60f);
    game.debugStepForTest(1, kDt);
    CHECK(game.debugEnemyBossPhaseForTest(ghost) == 1);
    CHECK(game.debugEnemyBossAnimForTest(ghost) ==
          static_cast<int>(undead::BossAnim::Cackle));
    CHECK(waitForBossAnim(ghost, undead::BossAnim::IdleToCrawl, 280));
    CHECK(waitForBossAnim(ghost, undead::BossAnim::Crawl, 300));

    // Crawling melee uses the dedicated low CrawlAttack clip, not a Rise +
    // standing Lunge.
    game.debugPlaceEnemyForTest(ghost, glm::vec3(2.0f, 0.0f, 0.0f));
    CHECK(waitForBossAnim(ghost, undead::BossAnim::CrawlAttack, 90));
    for (int i = 0; i < 180 && game.debugEnemyBossActionForTest(ghost) != 0; ++i)
        game.debugStepForTest(1, kDt);

    game.debugPlaceEnemyForTest(ghost, glm::vec3(18.0f, 0.0f, 0.0f));
    const float ghostHealth2 = game.debugEnemyHealthForTest(ghost);
    game.debugDamageEnemyForTest(ghost, ghostHealth2 - ghostMaxHealth * 0.25f);
    game.debugStepForTest(1, kDt);
    CHECK(game.debugEnemyBossPhaseForTest(ghost) == 2);
    // Enraging mid-crawl stands up first; Cackle plays only once standing.
    CHECK(game.debugEnemyBossAnimForTest(ghost) ==
          static_cast<int>(undead::BossAnim::Rise));
    CHECK(waitForBossAnim(ghost, undead::BossAnim::Cackle, 300));
    CHECK(waitForBossAnim(ghost, undead::BossAnim::Run, 420));

    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugSetPlayerHealthForTest(100.0f);
    game.debugPlaceEnemyForTest(ghost, glm::vec3(2.2f, 0.0f, 0.0f));
    CHECK(waitForBossAnim(ghost, undead::BossAnim::Lunge, 90));
    // Lunge is speed-up and skips its long wind-up: the hit must land within
    // a few dozen frames instead of after more than a second.
    for (int i = 0; i < 45; ++i) game.debugStepForTest(1, kDt);
    CHECK(game.debugPlayerHealth() < 100.0f);
    CHECK(game.debugUndeadBossHealthFractionForTest() > 0.0f);
    game.render();   // boss model clip + boss bar render path
    game.debugDamageEnemyForTest(ghost, 99999.0f);
    CHECK(!game.debugUndeadBossBarActiveForTest());

    // ── Phil the Stick: round-5 boss, normal enemy from round 10 ────────────
    if (!game.debugInstallMapForTest(makeFloorMap())) {
        std::printf("FAIL: could not install Phil test map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugSetYawForTest(0.0f);
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadWaveForTest(4);
    game.debugSetUndeadIntermissionForTest(0.0f);
    game.debugStepForTest(1, kDt);
    CHECK(game.debugUndeadWaveForTest() == 5);
    CHECK(game.debugUndeadWaveTotalForTest() == 1);
    for (int i = 0; i < 90 && game.debugUndeadAliveForTest() == 0; ++i)
        game.debugStepForTest(1, kDt);
    CHECK(game.debugUndeadAliveForTest() == 1);
    const int phil = game.debugLastSpawnedEnemyForTest();
    CHECK(phil >= 0);
    CHECK(game.debugEnemyKindForTest(phil) == static_cast<int>(undead::PHIL_THE_STICK));
    const float philSize = game.debugEnemySizeScaleForTest(phil);
    CHECK(philSize >= undead::kPhilMinSizeScale - 0.001f);
    CHECK(philSize <= undead::kPhilMaxSizeScale + 0.001f);
    const float philBaseHealth =
        undead::def(undead::PHIL_THE_STICK).health * undead::healthScale(5);
    CHECK(std::fabs(game.debugEnemyMaxHealthForTest(phil) -
                    philBaseHealth * undead::philSizeHealthMult(philSize)) < 0.1f);
    CHECK(game.debugUndeadBossBarActiveForTest());
    CHECK(game.debugUndeadBossKindForTest() == static_cast<int>(undead::PHIL_THE_STICK));
    game.debugPlaceEnemyForTest(phil, glm::vec3(2.0f, 0.0f, 0.0f));
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugSetPlayerHealthForTest(100.0f);
    for (int i = 0; i < 90 &&
                    game.debugEnemyBossAnimForTest(phil) !=
                        static_cast<int>(undead::StickAnim::Attack); ++i)
        game.debugStepForTest(1, kDt);
    CHECK(game.debugEnemyBossAnimForTest(phil) ==
          static_cast<int>(undead::StickAnim::Attack));
    CHECK(game.debugEnemyBossActionForTest(phil) != 0);
    for (int i = 0; i < 70; ++i) game.debugStepForTest(1, kDt);
    CHECK(game.debugPlayerHealth() < 100.0f);
    for (int i = 0; i < 180 && game.debugEnemyBossActionForTest(phil) != 0; ++i)
        game.debugStepForTest(1, kDt);
    const float philHealthBefore = game.debugEnemyHealthForTest(phil);
    game.debugDamageEnemyForTest(phil, 10.0f);
    game.debugStepForTest(1, kDt);
    CHECK(game.debugEnemyHealthForTest(phil) < philHealthBefore);
    CHECK(game.debugEnemyBossAnimForTest(phil) ==
          static_cast<int>(undead::StickAnim::Damage));
    game.render();   // Phil model, Damage clip and boss bar path
    game.debugDamageEnemyForTest(phil, 99999.0f);
    CHECK(!game.debugUndeadBossBarActiveForTest());

    // ── Bespoke undead / boss glTF models ───────────────────────────────────
    for (int k = 0; k < undead::KIND_COUNT; ++k) {
        const std::string path = std::string("assets/models/undead_") +
            undead::modelStem(static_cast<undead::Kind>(k)) + ".glb";
        const bool present = std::filesystem::exists(path) &&
            std::filesystem::file_size(path) > 5000;
        if (!present) std::printf("FAIL: missing bespoke model %s\n", path.c_str());
        CHECK(present);
    }
    CHECK(std::string(undead::modelStem(undead::BOSS)) == "boss");
    CHECK(std::string(undead::modelStem(undead::HOUND)) == "hound");
    CHECK(std::string(undead::modelStem(undead::GHOST_LADY)) == "ghost_lady");
    CHECK(std::string(undead::modelStem(undead::PHIL_THE_STICK)) == "phil_the_stick");
    CHECK(game.debugGhostLadyClipsReadyForTest());
    CHECK(game.debugPhilStickClipsReadyForTest());
    CHECK(sizeof(UndeadStatePacket) <= MAX_PACKET_SIZE);
    CHECK(sizeof(UndeadFxPacket) <= MAX_PACKET_SIZE);

    // Dedicated undead / supply audio assets (including the previously
    // missing weapon effects used by gear bought in Undead mode).
    static const char* const kSoundFiles[] = {
        "undead_groan_1", "undead_groan_2", "undead_groan_3",
        "undead_attack", "undead_death", "undead_boss_roar",
        "undead_special", "undead_howl", "undead_screamer", "supply_plane",
        "supply_radio", "supply_open", "ammo_pickup", "gatling_fire",
        "rpg_launch", "ap_mine_place",
        "undead_walker_voice", "undead_runner_screech", "undead_brute_roar",
        "undead_crawler_chitter", "undead_spitter_hiss",
        "undead_bloater_gurgle", "undead_stalker_hiss",
        "undead_shielder_grumble", "undead_howler_howl",
        "undead_wraith_wail", "undead_juggernaut_roar",
        "undead_necromancer_chant", "undead_hound_bark",
        "undead_gas_ghoul_hiss", "undead_banshee_scream",
        "undead_behemoth_roar", "undead_thrower_growl",
        "undead_crawler_leap", "undead_thrower_throw",
        "undead_necromancer_raise", "undead_spitter_spit",
        "undead_bloater_burst", "undead_stalker_dash",
        "undead_behemoth_charge", "undead_shielder_clang",
        "undead_ghost_lady_voice", "undead_ghost_lady_cackle",
        "undead_ghost_lady_lunge", "undead_phil_voice", "undead_phil_attack"
    };
    for (const char* sound : kSoundFiles) {
        const std::string path = std::string("assets/audio/effects/") +
                                 sound + ".wav";
        const bool present = std::filesystem::exists(path) &&
            std::filesystem::file_size(path) > 1000;
        if (!present) std::printf("FAIL: missing sound %s\n", path.c_str());
        CHECK(present);
    }

    // ── Dropped ammo pickups ────────────────────────────────────────────────
    if (!game.debugInstallMapForTest(makeFloorMap())) {
        std::printf("FAIL: could not install ammo drop map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, 0.0f));
    game.debugStepForTest(2, kDt);
    game.debugSetWeaponReserveForTest(0, 9);   // pistol: room for a pickup
    CHECK(game.debugWeaponReserveForTest(0) == 9);
    CHECK(game.debugSpawnAmmoDropForTest(glm::vec3(0.4f, 0.3f, 0.0f), 0, 5));
    CHECK(game.debugDroppedAmmoCountForTest() == 1);
    const int reserveBeforePickup = game.debugWeaponReserveForTest(0);
    CHECK(game.debugPickupAmmoForTest());
    CHECK(game.debugWeaponReserveForTest(0) == reserveBeforePickup + 5);
    CHECK(game.debugDroppedAmmoCountForTest() == 0);

    // A boss kill always drops a supply box (even if no random roll needed).
    const int dropsBeforeBossKill = game.debugDroppedAmmoCountForTest();
    game.debugSpawnUndeadForTest(undead::BOSS, glm::vec3(5.0f, 0.0f, 5.0f));
    const int ammoBoss = game.debugLastSpawnedEnemyForTest();
    CHECK(ammoBoss >= 0);
    game.debugDamageEnemyForTest(ammoBoss, 999999.0f);
    CHECK(game.debugDroppedAmmoCountForTest() > dropsBeforeBossKill);

    // ── Inventory slot rules: 1 primary, 1 sidearm, 2 grenades, 1 melee ────
    // Overflowing a slot drops the previous weapon on the ground instead of
    // silently keeping two copies of the same category.
    game.debugAcquireWeaponForTest(1);                 // pump shotgun
    CHECK(game.debugWeaponOwnedForTest(1));
    const int droppedBeforePrimarySwap = game.debugDroppedWeaponCountForTest();
    game.debugAcquireWeaponForTest(2);                 // sniper replaces it
    CHECK(game.debugWeaponOwnedForTest(2));
    CHECK(!game.debugWeaponOwnedForTest(1));
    CHECK(game.debugDroppedWeaponCountForTest() == droppedBeforePrimarySwap + 1);
    bool droppedShotgun = false;
    for (int i = 0; i < 8; ++i)
        if (game.debugDroppedWeaponTypeForTest(i) == 1) droppedShotgun = true;
    CHECK(droppedShotgun);

    // One sidearm: pro pistol replaces the starter pistol, no double pistol.
    const int droppedBeforeSidearm = game.debugDroppedWeaponCountForTest();
    game.debugAcquireWeaponForTest(9);                 // pro pistol
    CHECK(game.debugWeaponOwnedForTest(9));
    CHECK(!game.debugWeaponOwnedForTest(0));
    CHECK(game.debugDroppedWeaponCountForTest() == droppedBeforeSidearm + 1);
    game.debugSelectWeaponSlotForTest(1);
    CHECK(game.debugWeaponForTest() == 9);
    game.debugSelectWeaponSlotForTest(1);
    CHECK(game.debugWeaponForTest() == 9);

    // One melee weapon: each new melee replaces the old one; the starter knife
    // is fallback gear and is not dropped, while a real replacement (axe) is.
    const int droppedBeforeAxe = game.debugDroppedWeaponCountForTest();
    game.debugAcquireWeaponForTest(6);                 // battle axe
    CHECK(game.debugWeaponOwnedForTest(6));
    CHECK(!game.debugWeaponOwnedForTest(5));
    CHECK(game.debugDroppedWeaponCountForTest() == droppedBeforeAxe);
    game.debugAcquireWeaponForTest(7);                 // mace replaces axe
    CHECK(game.debugWeaponOwnedForTest(7));
    CHECK(!game.debugWeaponOwnedForTest(6));
    CHECK(game.debugDroppedWeaponCountForTest() == droppedBeforeAxe + 1);

    // At most two different grenade types; a third replaces and drops one.
    game.debugAcquireWeaponForTest(3);                 // HE
    game.debugAcquireWeaponForTest(4);                 // flashbang
    CHECK(game.debugWeaponOwnedForTest(3));
    CHECK(game.debugWeaponOwnedForTest(4));
    const int droppedBeforeGrenade = game.debugDroppedWeaponCountForTest();
    game.debugAcquireWeaponForTest(12);                // AP mine (third)
    CHECK(game.debugWeaponOwnedForTest(12));
    const int grenadeTypesOwned =
        (game.debugWeaponOwnedForTest(3) ? 1 : 0) +
        (game.debugWeaponOwnedForTest(4) ? 1 : 0) +
        (game.debugWeaponOwnedForTest(12) ? 1 : 0) +
        (game.debugWeaponOwnedForTest(13) ? 1 : 0);
    CHECK(grenadeTypesOwned == 2);
    CHECK(game.debugDroppedWeaponCountForTest() == droppedBeforeGrenade + 1);

    // ── Co-op network snapshot application (peer side) ──────────────────────
    if (!game.debugInstallMapForTest(makeFloorMap())) {
        std::printf("FAIL: could not install co-op state map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);
    const int coopMoneyBefore = game.debugMoneyForTest();
    game.debugSetPlayerHealthForTest(40.0f);
    game.debugApplyUndeadNetworkStateForTest(
        4, true, 2, static_cast<int>(undead::BOSS),
        glm::vec3(3.0f, 0.0f, 3.0f), 500.0f);
    CHECK(game.debugUndeadWaveForTest() == 4);
    CHECK(game.debugUndeadWaveActiveForTest());
    CHECK(game.debugUndeadSpawnsRemainingForTest() == 2);
    CHECK(game.debugUndeadAliveForTest() == 1);
    CHECK(game.debugEnemyActiveForTest(0));
    CHECK(game.debugEnemyKindForTest(0) == static_cast<int>(undead::BOSS));
    CHECK(std::fabs(game.debugEnemyHealthForTest(0) - 500.0f) < 0.01f);
    CHECK(game.debugEnemyMaxHealthForTest(0) >= 500.0f);

    // Host signals wave clear: the peer gets the wave-clear reward and heal.
    game.debugApplyUndeadNetworkStateForTest(
        4, false, 0, static_cast<int>(undead::BOSS),
        glm::vec3(3.0f, 0.0f, 3.0f), 0.0f);
    CHECK(!game.debugUndeadWaveActiveForTest());
    CHECK(game.debugMoneyForTest() ==
          std::min(economy::kMaxMoney,
                   coopMoneyBefore + undead::waveClearReward(4)));
    CHECK(game.debugPlayerHealth() > 40.0f);
    CHECK(game.debugUndeadIsHostForTest());   // offline = local host

    // Supply-shop polish / pending-order state: order kevlar, verify the tile
    // reports INBOUND instead of offering a duplicate purchase, then render
    // the full shop overlay (dispatch manifest + selected detail card).
    game.debugBuyItemForTest(economy::ITEM_KEVLAR);
    CHECK(game.debugSupplyDropCountForTest() >= 1);
    CHECK(game.debugBuyEntryValueForTest(economy::ITEM_KEVLAR) == "INBOUND");
    game.debugOpenBuyMenuForTest();
    CHECK(game.debugBuyMenuOpenForTest());
    game.render();
    game.debugCloseBuyMenuForTest();

    game.render();   // HUD / enemy rendering path must not crash in Undead mode

    std::printf(failures ? "UNDEAD TEST: %d FAILURES\n" : "UNDEAD TEST: ALL OK\n",
                failures);
    game.cleanup();
    return failures ? 1 : 0;
}
