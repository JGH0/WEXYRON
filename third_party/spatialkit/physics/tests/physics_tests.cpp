/**
 * @file physics_tests.cpp
 * @brief Unit and behaviour tests for the optional skphysics module.
 */

#include "skphysics/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;
const char* g_currentTest = "";

void checkImpl(bool condition, const char* expression, int line) {
    ++g_checks;
    if (condition) return;
    ++g_failures;
    std::printf("FAIL [%s] line %d: %s\n", g_currentTest, line, expression);
}

#define CHECK(condition) checkImpl((condition), #condition, __LINE__)
#define CHECK_NEAR(actual, expected, epsilon)                                \
    checkImpl(std::fabs((actual) - (expected)) <= (epsilon),                 \
              #actual " ~= " #expected, __LINE__)

using skphysics::Contact;
using skphysics::Mat3;
using skphysics::PhysicsWorld;
using skphysics::Quat;
using skphysics::RigidBody;
using skphysics::Vec3;
using skphysics::WorldConfig;

constexpr float kPi = skphysics::kPi;

bool sameVec(const Vec3& a, const Vec3& b, float epsilon = 1.0e-4f) {
    return std::fabs(a.x - b.x) <= epsilon &&
           std::fabs(a.y - b.y) <= epsilon &&
           std::fabs(a.z - b.z) <= epsilon;
}

WorldConfig testConfig() {
    WorldConfig config;
    config.fixedTimeStep = 1.0f / 120.0f;
    config.maxSubSteps = 8;
    config.velocityIterations = 12;
    config.positionIterations = 3;
    config.enableSleeping = true;
    config.enableCCD = true;
    return config;
}

void settle(PhysicsWorld& world, float seconds, float dt = 1.0f / 120.0f) {
    const int steps = static_cast<int>(seconds / dt + 0.5f);
    for (int i = 0; i < steps; ++i) world.stepFixed(dt);
}

void testQuaternion() {
    g_currentTest = "Quaternion";
    const Quat rotation =
        Quat::fromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), kPi * 0.5f);
    CHECK(sameVec(rotation.rotate(Vec3(1.0f, 0.0f, 0.0f)),
                  Vec3(0.0f, 0.0f, -1.0f), 1.0e-4f));
    CHECK(sameVec(rotation.rotate(Vec3(0.0f, 0.0f, 1.0f)),
                  Vec3(1.0f, 0.0f, 0.0f), 1.0e-4f));
    CHECK(sameVec(rotation.rotate(Vec3(0.0f, 1.0f, 0.0f)),
                  Vec3(0.0f, 1.0f, 0.0f), 1.0e-4f));

    const Mat3 matrix = skphysics::mat3FromQuat(rotation);
    CHECK(sameVec(matrix * Vec3(1.0f, 0.0f, 0.0f),
                  Vec3(0.0f, 0.0f, -1.0f), 1.0e-4f));
}

void testBoxCollision() {
    g_currentTest = "Box collision";

    RigidBody a;
    a.id = 1;
    a.position = Vec3(0.0f, 0.0f, 0.0f);
    a.halfExtents = Vec3(0.5f, 0.5f, 0.5f);
    a.setMass(1.0f);

    RigidBody b = a;
    b.id = 2;
    b.position = Vec3(0.8f, 0.0f, 0.0f);

    Contact contact;
    CHECK(skphysics::collideBoxes(a, b, contact));
    CHECK(contact.pointCount >= 1);
    CHECK_NEAR(contact.normal.length(), 1.0f, 1.0e-4f);
    CHECK(contact.normal.x > 0.9f);
    CHECK(contact.points[0].separation <= 0.0f);

    b.position.x = 1.5f;
    CHECK(!skphysics::collideBoxes(a, b, contact));

    // A 45-degree yawed box still collides through the SAT path.
    RigidBody rotated = a;
    rotated.id = 3;
    rotated.position = Vec3(0.8f, 0.0f, 0.0f);
    rotated.orientation =
        Quat::fromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), kPi * 0.25f);
    CHECK(skphysics::collideBoxes(a, rotated, contact));
    CHECK(contact.pointCount >= 1);
}

void testFreeFallAndResting() {
    g_currentTest = "Free fall/resting";
    PhysicsWorld world(testConfig());
    // Floor top at y = 0.
    world.addStaticBox(1000, Vec3(0.0f, -0.5f, 0.0f),
                       Vec3(4.0f, 0.5f, 4.0f));
    RigidBody& box =
        world.addBox(1, Vec3(0.0f, 2.0f, 0.0f), Vec3(0.5f), 1.0f);
    box.restitution = 0.0f;
    box.friction = 0.6f;

    settle(world, 2.0f);
    CHECK_NEAR(box.position.y, 0.5f, 0.03f);
    CHECK(std::fabs(box.linearVelocity.y) < 0.2f);
    CHECK(box.awake == false);
    CHECK(world.stats().sleepingCount >= 1);
}

void testRestitution() {
    g_currentTest = "Restitution";
    WorldConfig config = testConfig();
    config.enableSleeping = false;
    PhysicsWorld world(config);
    world.addStaticBox(1000, Vec3(0.0f, -0.5f, 0.0f),
                       Vec3(4.0f, 0.5f, 4.0f));
    RigidBody& box =
        world.addBox(1, Vec3(0.0f, 0.51f, 0.0f), Vec3(0.5f), 1.0f);
    box.restitution = 0.8f;
    box.linearVelocity = Vec3(0.0f, -2.0f, 0.0f);
    for (int i = 0; i < 4; ++i) world.stepFixed(1.0f / 120.0f);
    // The box should be moving up again after the impact.
    CHECK(box.linearVelocity.y > 0.0f);
}

void testStacking() {
    g_currentTest = "Stacking";
    PhysicsWorld world(testConfig());
    world.addStaticBox(1000, Vec3(0.0f, -0.5f, 0.0f),
                       Vec3(4.0f, 0.5f, 4.0f));

    RigidBody* boxes[3];
    for (int i = 0; i < 3; ++i) {
        boxes[i] = &world.addBox(static_cast<std::uint32_t>(i + 1),
                                 Vec3(0.0f, 0.5f + i * 1.01f, 0.0f),
                                 Vec3(0.5f), 1.0f);
        boxes[i]->restitution = 0.0f;
        boxes[i]->friction = 0.8f;
    }

    settle(world, 3.0f);
    CHECK_NEAR(boxes[0]->position.y, 0.5f, 0.08f);
    CHECK_NEAR(boxes[1]->position.y, 1.5f, 0.12f);
    CHECK_NEAR(boxes[2]->position.y, 2.5f, 0.15f);
    CHECK(std::fabs(boxes[0]->position.x) < 0.05f);
    CHECK(std::fabs(boxes[1]->position.x) < 0.05f);
    CHECK(std::fabs(boxes[2]->position.x) < 0.05f);
}

void testFriction() {
    g_currentTest = "Friction";
    WorldConfig config = testConfig();
    config.gravity = Vec3(0.0f, -9.81f, 0.0f);
    config.enableSleeping = false;
    PhysicsWorld world(config);

    // Static horizontal floor; a box with horizontal velocity must slow down.
    world.addStaticBox(1000, Vec3(0.0f, -0.5f, 0.0f),
                       Vec3(4.0f, 0.5f, 4.0f));
    RigidBody& box =
        world.addBox(1, Vec3(0.0f, 0.5f, 0.0f), Vec3(0.5f), 1.0f);
    box.friction = 0.8f;
    box.linearVelocity = Vec3(3.0f, 0.0f, 0.0f);

    settle(world, 0.5f);
    CHECK(box.linearVelocity.x < 2.0f);
    CHECK(box.linearVelocity.x >= 0.0f);
}

void testCCD() {
    g_currentTest = "CCD";
    WorldConfig config = testConfig();
    config.gravity = Vec3(0.0f);
    config.enableSleeping = false;
    config.enableCCD = true;
    PhysicsWorld world(config);

    // Thin wall at x = 0.
    world.addStaticBox(1000, Vec3(0.0f, 0.0f, 0.0f),
                       Vec3(0.05f, 2.0f, 2.0f));
    RigidBody& box =
        world.addBox(1, Vec3(-2.0f, 0.0f, 0.0f), Vec3(0.2f), 1.0f);
    box.restitution = 0.0f;
    box.linearVelocity = Vec3(120.0f, 0.0f, 0.0f);

    std::size_t ccdHits = 0;
    for (int i = 0; i < 30; ++i) {
        world.stepFixed(1.0f / 120.0f);
        ccdHits += world.stats().ccdHits;
    }
    CHECK(box.position.x < 0.0f);
    CHECK(box.position.x > -1.0f);
    CHECK(ccdHits > 0);
}

void testDeterminism() {
    g_currentTest = "Determinism";
    PhysicsWorld first(testConfig());
    PhysicsWorld second(testConfig());

    for (PhysicsWorld* world : {&first, &second}) {
        world->addStaticBox(1000, Vec3(0.0f, -0.5f, 0.0f),
                            Vec3(4.0f, 0.5f, 4.0f));
        for (int i = 0; i < 8; ++i) {
            RigidBody& body = world->addBox(
                static_cast<std::uint32_t>(i + 1),
                Vec3(-1.5f + 0.4f * i, 1.0f + 0.6f * i, 0.2f * i),
                Vec3(0.25f), 1.0f);
            body.linearVelocity = Vec3(0.2f * i, 0.0f, -0.1f * i);
        }
    }

    settle(first, 2.0f);
    settle(second, 2.0f);

    CHECK(first.bodies().size() == second.bodies().size());
    for (std::size_t i = 0; i < first.bodies().size(); ++i) {
        CHECK(sameVec(first.bodies()[i].position,
                      second.bodies()[i].position, 1.0e-5f));
        CHECK(sameVec(first.bodies()[i].linearVelocity,
                      second.bodies()[i].linearVelocity, 1.0e-5f));
    }
}

void testBroadPhase() {
    g_currentTest = "Broad phase";
    WorldConfig config = testConfig();
    config.gravity = Vec3(0.0f);
    config.enableSleeping = false;
    PhysicsWorld world(config);

    for (int i = 0; i < 64; ++i) {
        world.addBox(static_cast<std::uint32_t>(i + 1),
                     Vec3(static_cast<float>(i % 8) * 3.0f, 0.0f,
                          static_cast<float>(i / 8) * 3.0f),
                     Vec3(0.4f), 1.0f);
    }

    world.stepFixed(1.0f / 120.0f);
    // No body is near another (spacing 3.0 > 0.8), so the grid must not test
    // the quadratic number of pairs.
    CHECK(world.stats().candidatePairs < 64u * 63u / 2u);
    CHECK(world.stats().contactPairs == 0);
}


void testWakeFromSleep() {
    g_currentTest = "Wake from sleep";
    PhysicsWorld world(testConfig());
    world.addStaticBox(1000, Vec3(0.0f, -0.5f, 0.0f),
                       Vec3(4.0f, 0.5f, 4.0f));
    RigidBody& box =
        world.addBox(1, Vec3(0.0f, 0.5f, 0.0f), Vec3(0.5f), 1.0f);
    box.restitution = 0.0f;

    settle(world, 2.0f);
    CHECK(box.awake == false);

    box.applyCentralImpulse(Vec3(0.0f, 5.0f, 0.0f));
    CHECK(box.awake == true);
    world.stepFixed(1.0f / 120.0f);
    CHECK(box.awake == true);
    CHECK(box.linearVelocity.y > 0.0f);
}

/// A contact may only push an awake body. If a sleeping body can be moved
/// without waking, its broad-phase box goes stale and a deep pile slowly sinks
/// through the floor.
void testSleepingBodyStaysPut() {
    g_currentTest = "Sleeping body is static";
    WorldConfig config = testConfig();
    config.gravity = Vec3(0.0f);

    PhysicsWorld world(config);
    world.addStaticBox(1000, Vec3(0.0f, -0.5f, 0.0f),
                       Vec3(4.0f, 0.5f, 4.0f));
    RigidBody& bottom =
        world.addBox(1, Vec3(0.0f, 0.5f, 0.0f), Vec3(0.5f), 1.0f);
    bottom.restitution = 0.0f;
    bottom.friction = 0.8f;

    settle(world, 2.0f);
    CHECK(bottom.awake == false);
    const float restingY = bottom.position.y;

    // A second box descends slowly enough that it must not wake the sleeper.
    RigidBody& top =
        world.addBox(2, Vec3(0.0f, 1.55f, 0.0f), Vec3(0.5f), 1.0f);
    top.restitution = 0.0f;
    top.friction = 0.8f;
    top.linearVelocity = Vec3(0.0f, -0.20f, 0.0f);

    settle(world, 1.0f);
    CHECK(bottom.awake == false);
    CHECK_NEAR(bottom.position.y, restingY, 1.0e-4f);
}

/// Regression for large stacks: the lattice must not overlap at spawn, must
/// not leak through the floor, and must almost completely go to sleep.
void testLargePileSleeps() {
    g_currentTest = "Large pile sleeps";
    WorldConfig config;
    config.fixedTimeStep = 1.0f / 60.0f;
    config.maxSubSteps = 4;
    config.velocityIterations = 4;
    config.positionIterations = 2;
    config.enableSleeping = true;
    config.enableCCD = true;
    config.broadPhaseCellSize = 1.0f;

    PhysicsWorld world(config);
    const float inner = 14.0f;
    const float outer = inner + 0.6f;
    world.addStaticBox(1'000'000, Vec3(0.0f, -1.0f, 0.0f),
                       Vec3(outer, 1.0f, outer));
    world.addStaticBox(1'000'001, Vec3(-outer, 6.0f, 0.0f),
                       Vec3(0.6f, 6.0f, outer));
    world.addStaticBox(1'000'002, Vec3(outer, 6.0f, 0.0f),
                       Vec3(0.6f, 6.0f, outer));
    world.addStaticBox(1'000'003, Vec3(0.0f, 6.0f, -outer),
                       Vec3(outer, 6.0f, 0.6f));
    world.addStaticBox(1'000'004, Vec3(0.0f, 6.0f, outer),
                       Vec3(outer, 6.0f, 0.6f));

    const float spacing = 0.98f;
    const float area = inner * 0.70f;
    const int side = static_cast<int>(std::floor(2.0f * area / spacing));
    const int perLayer = side * side;
    const int count = 2000;
    for (int i = 0; i < count; ++i) {
        const int layer = i / perLayer;
        const int rem = i % perLayer;
        const float x =
            -area + (static_cast<float>(rem % side) + 0.5f) * spacing;
        const float z =
            -area + (static_cast<float>(rem / side) + 0.5f) * spacing;
        const float y = 0.5f * spacing + static_cast<float>(layer) * spacing;
        RigidBody& body = world.addBox(static_cast<std::uint32_t>(i + 1),
                                       Vec3(x, y, z), Vec3(0.45f), 1.0f);
        body.restitution = 0.0f;
        body.friction = 0.3f;
    }

    settle(world, 10.0f, 1.0f / 60.0f);

    float lowest = 1.0e9f;
    for (const RigidBody& body : world.bodies()) {
        if (!body.isStatic) lowest = std::min(lowest, body.position.y);
    }
    CHECK(lowest > -0.5f);
    CHECK(world.stats().sleepingCount >=
          static_cast<std::size_t>(count) * 98u / 100u);
    CHECK(world.stats().awakeCount <= 40u);
}

void testRotationAndInertia() {
    g_currentTest = "Rotation/inertia";
    RigidBody body;
    body.halfExtents = Vec3(0.5f, 1.0f, 2.0f);
    body.setMass(3.0f);
    CHECK(body.inverseMass > 0.0f);
    CHECK(body.inverseInertiaLocal.x > 0.0f);
    CHECK(body.inverseInertiaLocal.y > 0.0f);
    CHECK(body.inverseInertiaLocal.z > 0.0f);

    // A world-space impulse at an offset must create angular velocity.
    body.position = Vec3(0.0f);
    body.applyImpulse(Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f));
    CHECK(body.linearVelocity.x > 0.0f);
    CHECK(body.angularVelocity.z < 0.0f);
}

struct TestCase {
    const char* name;
    void (*run)();
};

} // namespace

int main() {
    const TestCase tests[] = {
        {"Quaternion", testQuaternion},
        {"Box collision", testBoxCollision},
        {"Free fall/resting", testFreeFallAndResting},
        {"Restitution", testRestitution},
        {"Stacking", testStacking},
        {"Friction", testFriction},
        {"CCD", testCCD},
        {"Determinism", testDeterminism},
        {"Broad phase", testBroadPhase},
        {"Wake from sleep", testWakeFromSleep},
        {"Sleeping body is static", testSleepingBodyStaysPut},
        {"Large pile sleeps", testLargePileSleeps},
        {"Rotation/inertia", testRotationAndInertia},
    };

    for (const TestCase& test : tests) {
        const int before = g_failures;
        test.run();
        std::printf("%-22s %s\n", test.name,
                    g_failures == before ? "ok" : "FAILED");
    }

    std::printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
