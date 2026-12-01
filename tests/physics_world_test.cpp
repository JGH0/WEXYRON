/**
 * @file physics_world_test.cpp
 * @brief WEXYRON regression test for the optional skphysics module.
 *
 * The test exercises the same rigid-body world the game can use for props:
 * static map-like boxes, falling/stacking bodies, broad phase and CCD. It is
 * deliberately headless (no GL/GLFW) so it can run in CI.
 */

#include "skphysics/world.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    ++g_checks;
    if (condition) return;
    ++g_failures;
    std::printf("FAIL line %d: %s\n", line, expression);
}

#define CHECK(condition) check((condition), #condition, __LINE__)

using skphysics::PhysicsWorld;
using skphysics::RigidBody;
using skphysics::Vec3;
using skphysics::WorldConfig;

WorldConfig config() {
    WorldConfig c;
    c.gravity = Vec3(0.0f, -9.81f, 0.0f);
    c.fixedTimeStep = 1.0f / 120.0f;
    c.maxSubSteps = 8;
    c.velocityIterations = 12;
    c.positionIterations = 3;
    c.enableSleeping = true;
    c.enableCCD = true;
    return c;
}

void testPropsSettleOnMapGeometry() {
    PhysicsWorld world(config());

    // A floor plus four wall blocks, like a small WEXYRON map room.
    world.addStaticBox(900000, Vec3(0.0f, -0.5f, 0.0f), Vec3(5.0f, 0.5f, 5.0f));
    world.addStaticBox(900001, Vec3(-5.5f, 1.5f, 0.0f), Vec3(0.5f, 1.5f, 5.5f));
    world.addStaticBox(900002, Vec3(5.5f, 1.5f, 0.0f), Vec3(0.5f, 1.5f, 5.5f));
    world.addStaticBox(900003, Vec3(0.0f, 1.5f, -5.5f), Vec3(5.5f, 1.5f, 0.5f));
    world.addStaticBox(900004, Vec3(0.0f, 1.5f, 5.5f), Vec3(5.5f, 1.5f, 0.5f));

    std::vector<std::uint32_t> propIds;
    for (int i = 0; i < 12; ++i) {
        RigidBody& prop = world.addBox(
            static_cast<std::uint32_t>(i + 1),
            Vec3(-1.6f + 0.3f * i, 2.0f + 0.45f * i, 0.2f * (i % 3)),
            Vec3(0.25f), 1.0f);
        prop.restitution = 0.05f;
        prop.friction = 0.7f;
        propIds.push_back(prop.id);
    }

    for (int i = 0; i < 600; ++i) world.stepFixed(1.0f / 120.0f);

    for (std::uint32_t id : propIds) {
        const RigidBody* prop = world.body(id);
        CHECK(prop != nullptr);
        if (prop == nullptr) continue;
        // Everything is inside the room and above the floor.
        CHECK(prop->position.y > 0.2f);
        CHECK(prop->position.y < 8.0f);
        CHECK(std::fabs(prop->position.x) < 5.1f);
        CHECK(std::fabs(prop->position.z) < 5.1f);
    }
    CHECK(world.stats().sleepingCount > 0);
}

void testFastPropDoesNotTunnel() {
    WorldConfig c = config();
    c.gravity = Vec3(0.0f);
    c.enableSleeping = false;
    c.enableCCD = true;
    PhysicsWorld world(c);

    // A thin wall at x = 0.
    world.addStaticBox(900000, Vec3(0.0f, 0.0f, 0.0f), Vec3(0.05f, 2.0f, 2.0f));
    RigidBody& prop = world.addBox(1, Vec3(-2.0f, 0.0f, 0.0f), Vec3(0.2f), 1.0f);
    prop.restitution = 0.0f;
    prop.linearVelocity = Vec3(150.0f, 0.0f, 0.0f);

    std::size_t ccdHits = 0;
    for (int i = 0; i < 30; ++i) {
        world.stepFixed(1.0f / 120.0f);
        ccdHits += world.stats().ccdHits;
    }

    CHECK(ccdHits > 0);
    CHECK(prop.position.x < 0.0f);
    CHECK(prop.position.x > -1.0f);
}

void testBroadPhaseOnManyProps() {
    WorldConfig c = config();
    c.gravity = Vec3(0.0f);
    c.enableSleeping = false;
    PhysicsWorld world(c);

    for (int i = 0; i < 80; ++i) {
        world.addBox(static_cast<std::uint32_t>(i + 1),
                     Vec3(static_cast<float>(i % 10) * 2.0f, 0.0f,
                          static_cast<float>(i / 10) * 2.0f),
                     Vec3(0.3f), 1.0f);
    }
    world.stepFixed(1.0f / 120.0f);
    CHECK(world.stats().candidatePairs < 80u * 79u / 2u);
}

} // namespace

int main() {
    testPropsSettleOnMapGeometry();
    testFastPropDoesNotTunnel();
    testBroadPhaseOnManyProps();

    std::printf("%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
