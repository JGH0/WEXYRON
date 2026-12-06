// Wall-penetration regression test.
//
// Bullets may punch through cover; the cost depends on material, the path
// length through the wall (which grows at oblique angles) and the ammunition.
// Grenades and rockets never penetrate.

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

std::unique_ptr<Map> makeWallMap() {
    auto map = std::make_unique<Map>();
    map->setDimensions(glm::vec3(60.0f, 20.0f, 60.0f));
    map->addBlock(MapBlock(glm::vec3(0.0f, -0.5f, 0.0f),
                           glm::vec3(40.0f, 1.0f, 40.0f),
                           0, 0, true, glm::vec3(0.35f, 0.35f, 0.35f)));
    // texture id: 1 stone, 3 metal, 4 wood (see map_loader.cpp).
    map->addBlock(MapBlock(glm::vec3(0.0f, 2.0f, -8.0f), glm::vec3(1.0f, 4.0f, 4.0f),
                           4, 1, true, glm::vec3(0.5f)));   // wood, 1.0 thick
    map->addBlock(MapBlock(glm::vec3(0.0f, 2.0f, -4.0f), glm::vec3(1.0f, 4.0f, 4.0f),
                           1, 1, true, glm::vec3(0.5f)));   // stone, 1.0 thick
    map->addBlock(MapBlock(glm::vec3(0.0f, 2.0f, 0.0f), glm::vec3(0.3f, 4.0f, 4.0f),
                           1, 1, true, glm::vec3(0.5f)));   // stone, 0.3 thick
    map->addBlock(MapBlock(glm::vec3(0.0f, 2.0f, 4.0f), glm::vec3(1.0f, 4.0f, 4.0f),
                           3, 1, true, glm::vec3(0.5f)));   // metal
    map->addBlock(MapBlock(glm::vec3(0.0f, 2.0f, 8.0f), glm::vec3(1.0f, 4.0f, 8.0f),
                           4, 1, true, glm::vec3(0.5f)));   // wood, angle lane
    return map;
}

struct Shot {
    const char* name;
    float laneZ;
    glm::vec3 direction;
    int projectileType;
    ammo::Type ammo;
    bool shouldPenetrate;
};

int fireAndReport(Game& game, const Shot& shot) {
    const glm::vec3 dir = glm::normalize(shot.direction);
    const glm::vec3 eye(-3.0f, 2.0f, shot.laneZ);
    const float yaw = glm::degrees(std::atan2(dir.z, dir.x));
    const float pitch = glm::degrees(std::asin(glm::clamp(dir.y, -1.0f, 1.0f)));
    game.debugSetViewForTest(eye, yaw, pitch);

    game.createProjectile(eye, dir * 100.0f, 2.0f, 0, shot.projectileType,
                          shot.ammo);
    // 12 frames is 0.2 s; the wall is ~3 units away and the far boundary is
    // still ahead, so an active projectile means the wall was penetrated.
    for (int i = 0; i < 12; ++i) game.debugStepForTest(1, kDt);
    const int active = game.getActiveProjectiles();
    // Let any surviving round leave the map before the next case.
    for (int i = 0; i < 120 && game.getActiveProjectiles() > 0; ++i) {
        game.debugStepForTest(1, kDt);
    }
    return active;
}

} // namespace

int main() {
    Game game(800, 600);
    game.init();
    if (!game.debugInstallMapForTest(makeWallMap())) {
        std::printf("FAIL: could not install wall map\n");
        return 1;
    }
    game.debugStepForTest(5, kDt);

    // Thermal occlusion uses the real wall path length: 1 m walls hide a body,
    // the 0.3 m wall only fades it, and clear air has no attenuation.
    CHECK(game.debugWallThicknessForTest(glm::vec3(-3, 2, -4),
                                         glm::vec3(3, 2, -4)) >= 0.99f);
    CHECK(game.debugWallThicknessForTest(glm::vec3(-3, 2, -8),
                                         glm::vec3(3, 2, -8)) >= 0.99f);
    const float thin = game.debugWallThicknessForTest(glm::vec3(-3, 2, 0),
                                                      glm::vec3(3, 2, 0));
    CHECK(thin > 0.25f && thin < 0.4f);
    CHECK(game.debugWallThicknessForTest(glm::vec3(-3, 6, -2),
                                         glm::vec3(3, 6, -2)) < 0.01f);

    const Shot shots[] = {
        {"pistol FMJ / wood",       -8.0f, {1, 0, 0}, 0, ammo::FMJ,  true},
        {"pistol FMJ / stone",      -4.0f, {1, 0, 0}, 0, ammo::FMJ,  false},
        {"pistol AP / stone",       -4.0f, {1, 0, 0}, 0, ammo::AP,   false},
        {"sniper AP / stone",       -4.0f, {1, 0, 0}, 4, ammo::AP,   true},
        {"pistol FMJ / thin stone",  0.0f, {1, 0, 0}, 0, ammo::FMJ,  true},
        {"pistol FMJ / metal",       4.0f, {1, 0, 0}, 0, ammo::FMJ,  false},
        {"shotgun pellet / wood",   -8.0f, {1, 0, 0}, 3, ammo::FMJ,  false},
        {"pistol FMJ / wood angle",  5.0f, {0.5f, 0, 0.866f}, 0, ammo::FMJ, false},
    };

    for (const Shot& shot : shots) {
        const int active = fireAndReport(game, shot);
        std::printf("%-26s active=%d expected=%s\n", shot.name, active,
                    shot.shouldPenetrate ? "penetrated" : "stopped");
        CHECK((active > 0) == shot.shouldPenetrate);
    }

    std::printf(failures ? "WALL TEST: %d FAILURES\n" : "WALL TEST: ALL OK\n", failures);
    game.cleanup();
    return failures ? 1 : 0;
}
