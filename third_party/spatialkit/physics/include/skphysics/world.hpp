/**
 * @file world.hpp
 * @brief A small, deterministic rigid-body world for box-shaped bodies.
 *
 * This is an optional add-on, not part of the SpatialKit library. It uses
 * spatialkit::SpatialGrid for the broad phase and adds:
 *   - oriented-box (SAT) collision with a clipped contact manifold,
 *   - sequential impulses with accumulated normal/tangent impulses,
 *   - warm starting, Coulomb friction and restitution,
 *   - Baumgarte position correction,
 *   - sleeping and simple swept-CCD against static boxes,
 *   - fixed-step integration.
 */

#pragma once

#include "skphysics/body.hpp"
#include "spatialkit/spatial_grid.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace skphysics {

struct WorldConfig {
    Vec3 gravity{0.0f, -9.81f, 0.0f};

    /// Simulation step used by step()'s accumulator.
    float fixedTimeStep = 1.0f / 120.0f;
    int maxSubSteps = 8;
    float maxFrameTime = 0.10f;

    int velocityIterations = 12;
    int positionIterations = 3;

    float baumgarte = 0.20f;
    float penetrationSlop = 0.005f;
    float maxPositionCorrection = 0.20f;

    float restitutionThreshold = 1.0f;

    bool enableSleeping = true;
    float sleepTime = 0.20f;
    /// A body must stay inside this radius for `sleepTime` before it may
    /// sleep. This is much more robust for deep stacks than an instantaneous
    /// velocity test: slow contact creep no longer keeps a pile awake.
    float sleepMoveTolerance = 0.06f;
    /// A slow body that has been awake for this long is forced to sleep even
    /// if its cluster is still jittering. This clears the last stragglers in
    /// very large piles.
    float sleepForceTime = 1.00f;
    float sleepForceLinearSpeed = 0.90f;
    float sleepForceAngularSpeed = 1.80f;
    /// Island-average speed below which a connected group is a sleep
    /// candidate. Averaging tolerates the internal jitter of a big pile.
    float sleepLinearThreshold = 0.40f;
    float sleepAngularThreshold = 1.00f;
    /// Hard per-body caps. Faster bodies are split out of the sleep clusters
    /// (a falling or thrown box must not keep a settled pile awake).
    float sleepMaxLinearSpeed = 1.00f;
    float sleepMaxAngularSpeed = 2.00f;
    /// Edge length of the spatial cluster used for sleep decisions. Bodies
    /// in the same cell form a cluster; this is stable while a pile settles.
    float sleepClusterSize = 8.0f;

    /// A sleeping body is only woken by a contact with a body that is actually
    /// moving. Waking on every contact with any awake neighbour makes a large
    /// pile wake itself in a loop.
    float wakeLinearThreshold = 1.00f;
    float wakeAngularThreshold = 2.00f;

    /// Damping applied to bodies that are in contact and already nearly at
    /// rest. It removes the small solver jitter that otherwise keeps a large
    /// stack awake forever.
    bool enableContactDamping = true;
    float contactLinearDamping = 20.0f;
    float contactAngularDamping = 40.0f;
    float contactDampingLinearSpeed = 0.50f;
    float contactDampingAngularSpeed = 1.00f;

    bool enableCCD = true;
    float ccdMotionThreshold = 0.25f;
    float ccdSafeMargin = 0.002f;

    /// Broad-phase cell size. A value around the typical box size works well.
    float broadPhaseCellSize = 2.0f;

    float linearDamping = 0.02f;
    float angularDamping = 0.04f;
};

struct ContactPoint {
    Vec3 position;          ///< world-space contact point
    float separation = 0.0f;///< negative when penetrating
    float normalImpulse = 0.0f;
    Vec3 tangentImpulse;    ///< accumulated friction impulse
    /// Separating speed the normal impulse drives towards (restitution).
    float targetNormalVelocity = 0.0f;
};

struct Contact {
    RigidBody* a = nullptr;
    RigidBody* b = nullptr;
    Vec3 normal;            ///< unit normal pointing from a to b
    float friction = 0.0f;
    float restitution = 0.0f;
    ContactPoint points[4];
    int pointCount = 0;
};

struct WorldStats {
    std::size_t bodyCount = 0;
    std::size_t staticCount = 0;
    std::size_t awakeCount = 0;
    std::size_t sleepingCount = 0;
    std::size_t candidatePairs = 0;
    std::size_t contactPairs = 0;
    std::size_t contactPoints = 0;
    std::size_t solverIterations = 0;
    std::size_t ccdHits = 0;
    std::size_t substeps = 0;
};

struct CachedContact {
    float normalImpulse = 0.0f;
    Vec3 tangentImpulse;
    int pointCount = 0;
};

class PhysicsWorld {
public:
    explicit PhysicsWorld(const WorldConfig& config = WorldConfig{});

    /// Add a dynamic box. Replaces an existing body with the same id.
    RigidBody& addBox(std::uint32_t id, const Vec3& position,
                      const Vec3& halfExtents, float mass,
                      const Quat& orientation = Quat{});

    /// Add a static box (map geometry).
    RigidBody& addStaticBox(std::uint32_t id, const Vec3& center,
                            const Vec3& halfExtents,
                            const Quat& orientation = Quat{});

    /// Remove a body by id. Unknown ids are ignored.
    bool removeBody(std::uint32_t id);

    RigidBody* body(std::uint32_t id);
    const RigidBody* body(std::uint32_t id) const;

    /// Advance the simulation by `frameTime` using fixed sub-steps.
    void step(float frameTime);

    /// Advance exactly one fixed step. Useful for tests and deterministic
    /// replays.
    void stepFixed(float dt);

    /// Throw away every body, contact and cached impulse.
    void clear();

    void setGravity(const Vec3& gravity) { config_.gravity = gravity; }
    const WorldConfig& config() const { return config_; }
    WorldConfig& config() { return config_; }

    const std::vector<RigidBody>& bodies() const { return bodies_; }
    std::vector<RigidBody>& bodies() { return bodies_; }
    const std::vector<Contact>& contacts() const { return contacts_; }
    const spatialkit::SpatialGrid& broadPhase() const { return grid_; }
    const WorldStats& stats() const { return stats_; }

    /// Wake every dynamic body (used after teleporting the scene).
    void wakeAll();

private:
    RigidBody& addBodyInternal(std::uint32_t id, const Vec3& position,
                               const Vec3& halfExtents, float mass,
                               const Quat& orientation, bool isStatic);

    void rebuildAABB(RigidBody& body);
    /// Update only awake dynamic bodies; sleeping bodies do not move and keep
    /// their existing grid entries.
    void updateAwakeAABBs();

    void collectContacts();
    void warmStart();
    void solveVelocities();
    void applyContactDamping(float dt);
    void integratePositions(float dt);
    void correctPositions();
    void updateSleeping(float dt);
    void applyCCD(float dt);

    std::uint64_t pairKey(const RigidBody& a, const RigidBody& b) const;

    WorldConfig config_;
    spatialkit::SpatialGrid grid_;
    std::vector<RigidBody> bodies_;
    std::unordered_map<std::uint32_t, std::size_t> indexById_;
    /// Scratch list of awake dynamic body indices, rebuilt once per step so
    /// sleeping bodies are not visited by every solver phase.
    std::vector<std::size_t> awakeIndices_;
    /// Per-body contact marker, rebuilt once per step from the contact list.
    /// Used by contact damping and by the sleep heuristic (a body may only
    /// sleep while something supports it).
    std::vector<unsigned char> contactFlags_;
    std::vector<Contact> contacts_;
    std::unordered_map<std::uint64_t, CachedContact> cache_;
    std::unordered_map<std::uint64_t, float> clusterSleepTimers_;
    float globalSleepTimer_ = 0.0f;
    WorldStats stats_;
    float accumulator_ = 0.0f;
};

// ---------------------------------------------------------------------------
// Narrow phase (exposed for tests and tools)
// ---------------------------------------------------------------------------

/**
 * @brief Test two oriented boxes and build a contact manifold.
 *
 * Returns false when the boxes are separated. On a hit `contact.normal` points
 * from `a` to `b`, and `contact.points` contains up to four world-space points
 * with negative separation (penetration). `a` and `b` must outlive the call.
 */
bool collideBoxes(const RigidBody& a, const RigidBody& b, Contact& contact);

} // namespace skphysics
