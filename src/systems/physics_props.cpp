/**
 * @file physics_props.cpp
 * @brief Optional rigid-body props for WEXYRON (skphysics sandbox).
 *
 * The sandbox is deliberately small: static map blocks become collision boxes
 * and the player can drop a handful of dynamic boxes with F8/F9. It exercises
 * the same broad phase, contact solver, friction and sleeping code as the
 * SpatialKit demo, without changing the player movement physics.
 */

#include "../core/game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <random>
#include <string>

namespace {

constexpr std::uint32_t kStaticBodyBase = 1'000'000u;
constexpr std::size_t kMaxDynamicProps = 160;

spatialkit::Vec3 toSpatial(const glm::vec3& value) {
    return spatialkit::Vec3(value.x, value.y, value.z);
}

glm::vec3 toGlm(const spatialkit::Vec3& value) {
    return glm::vec3(value.x, value.y, value.z);
}

glm::vec3 propColor(std::uint32_t id) {
    // A stable HSV-ish palette; the same id always gets the same colour.
    const float hue = static_cast<float>(id) * 0.137f;
    const float h = hue - std::floor(hue);
    const float r = std::fabs(h * 6.0f - 3.0f) - 1.0f;
    const float g = 2.0f - std::fabs(h * 6.0f - 2.0f);
    const float b = 2.0f - std::fabs(h * 6.0f - 4.0f);
    return glm::clamp(glm::vec3(r, g, b), 0.0f, 1.0f) * 0.85f +
           glm::vec3(0.15f);
}

std::mt19937& propRng() {
    static std::mt19937 rng{0x5EA71A1u};
    return rng;
}

float randomFloat(float low, float high) {
    std::uniform_real_distribution<float> dist(low, high);
    return dist(propRng());
}

} // namespace

void Game::initPhysicsProps() {
    physicsProps_.reset();
    physicsPropColors_.clear();
    physicsPropsEnabled_ = false;
    nextPhysicsPropId_ = 1;

    if (!currentMap) return;

    skphysics::WorldConfig config;
    config.gravity = spatialkit::Vec3(0.0f, -9.81f, 0.0f);
    config.fixedTimeStep = 1.0f / 120.0f;
    config.maxSubSteps = 6;
    config.velocityIterations = 12;
    config.positionIterations = 3;
    config.enableSleeping = true;
    config.enableCCD = true;
    config.broadPhaseCellSize = 2.0f;
    physicsProps_ =
        std::make_unique<skphysics::PhysicsWorld>(config);

    // Every solid map block becomes a static collider. The map is already
    // rendered once by the engine, so these bodies only feed the broad phase.
    const auto& blocks = currentMap->getCollisionBlocks();
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        const MapBlock& block = blocks[i];
        if (!block.solid) continue;
        if (block.scale.x <= 0.0f || block.scale.y <= 0.0f ||
            block.scale.z <= 0.0f) {
            continue;
        }
        if (i >= static_cast<std::size_t>(0xffffffffu - kStaticBodyBase)) break;

        const skphysics::Quat orientation = skphysics::Quat::fromEuler(
            glm::radians(block.rotation), glm::radians(block.pitch), 0.0f);
        try {
            physicsProps_->addStaticBox(
                kStaticBodyBase + static_cast<std::uint32_t>(i),
                toSpatial(block.position), toSpatial(block.scale * 0.5f),
                orientation);
        } catch (const std::exception&) {
            // A pathological block extent (e.g. a world-spanning box) would
            // exceed the broad-phase cell guard. Skip it rather than failing
            // the whole map load.
        }
    }

    const char* env = std::getenv("WEXYRON_PHYSICS_PROPS");
    if (env != nullptr && *env != '\0' && std::string(env) != "0") {
        physicsPropsEnabled_ = true;
        throwPhysicsProps();
    }
}

void Game::togglePhysicsProps() {
    if (!physicsProps_ || !physicsPropsEnabled_) {
        initPhysicsProps();
        physicsPropsEnabled_ = true;
        throwPhysicsProps();
    } else {
        physicsPropsEnabled_ = false;
        physicsProps_.reset();
        physicsPropColors_.clear();
    }
}

void Game::spawnPhysicsProp(const glm::vec3& position,
                            const glm::vec3& velocity) {
    if (!physicsProps_ || !physicsPropsEnabled_) return;

    std::size_t dynamicCount = 0;
    for (const skphysics::RigidBody& body : physicsProps_->bodies()) {
        if (!body.isStatic) ++dynamicCount;
    }
    if (dynamicCount >= kMaxDynamicProps) return;

    const std::uint32_t id = nextPhysicsPropId_++;
    const float half = randomFloat(0.18f, 0.30f);
    skphysics::RigidBody& body = physicsProps_->addBox(
        id, toSpatial(position), spatialkit::Vec3(half, half, half), 1.0f);
    body.restitution = 0.08f;
    body.friction = 0.65f;
    body.linearDamping = 0.03f;
    body.angularDamping = 0.05f;
    body.linearVelocity = toSpatial(velocity);
    body.userData = id;
    physicsPropColors_[id] = propColor(id);
}

void Game::throwPhysicsProps() {
    if (!physicsProps_ || !physicsPropsEnabled_) return;

    // Build the direction from the authored yaw/pitch instead of camera.Front:
    // initPhysicsProps() runs during map install, before updatePlayerPhysics()
    // refreshes the camera basis for the new spawn.
    const float yaw = glm::radians(camera.Yaw);
    const float pitch = glm::radians(camera.Pitch);
    const glm::vec3 forward(std::cos(pitch) * std::cos(yaw),
                            std::sin(pitch),
                            std::cos(pitch) * std::sin(yaw));
    const glm::vec3 eye(playerPos.x, playerPos.y + eyeHeight, playerPos.z);
    const glm::vec3 origin = eye + forward * 1.2f;

    for (int i = 0; i < 5; ++i) {
        const glm::vec3 offset(randomFloat(-0.35f, 0.35f),
                               randomFloat(-0.10f, 0.35f),
                               randomFloat(-0.35f, 0.35f));
        const glm::vec3 velocity =
            forward * randomFloat(3.5f, 6.0f) +
            glm::vec3(0.0f, randomFloat(0.2f, 1.6f), 0.0f);
        spawnPhysicsProp(origin + offset, velocity);
    }
}

void Game::updatePhysicsProps(float deltaTime) {
    if (!physicsProps_ || !physicsPropsEnabled_) return;

    physicsProps_->step(deltaTime);

    // Recycle props that left the playable volume, so a long sandbox session
    // cannot accumulate bodies below the map.
    std::vector<std::uint32_t> remove;
    const glm::vec3 half =
        currentMap ? currentMap->getDimensions() * 0.5f
                   : glm::vec3(100.0f);
    for (const skphysics::RigidBody& body : physicsProps_->bodies()) {
        if (body.isStatic) continue;
        if (body.position.y < -30.0f ||
            std::fabs(body.position.x) > half.x + 20.0f ||
            std::fabs(body.position.z) > half.z + 20.0f) {
            remove.push_back(body.id);
        }
    }
    for (std::uint32_t id : remove) {
        physicsProps_->removeBody(id);
        physicsPropColors_.erase(id);
    }
}

void Game::renderPhysicsProps() {
    if (!physicsProps_ || !physicsPropsEnabled_) return;

    for (const skphysics::RigidBody& body : physicsProps_->bodies()) {
        if (body.isStatic) continue;

        const auto colorIt = physicsPropColors_.find(body.id);
        const glm::vec3 color =
            colorIt == physicsPropColors_.end() ? glm::vec3(0.85f)
                                                : colorIt->second;

        const skphysics::Mat3 rotation = body.rotationMatrix();
        const glm::vec3 axisX =
            toGlm(rotation.c0) * (2.0f * body.halfExtents.x);
        const glm::vec3 axisY =
            toGlm(rotation.c1) * (2.0f * body.halfExtents.y);
        const glm::vec3 axisZ =
            toGlm(rotation.c2) * (2.0f * body.halfExtents.z);

        renderer.submitOrientedBox(toGlm(body.position), axisX, axisY, axisZ,
                                   color, BlendMode::Alpha);
    }
}
