/**
 * @file world.cpp
 * @brief Implementation of the optional skphysics rigid-body world.
 */

#include "skphysics/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace skphysics {

namespace {

constexpr float kAxisEpsilon = 1.0e-8f;

float projectedRadius(const RigidBody& body, const Mat3& rotation,
                      const Vec3& axis) {
    return std::fabs(axis.dot(rotation.c0)) * body.halfExtents.x +
           std::fabs(axis.dot(rotation.c1)) * body.halfExtents.y +
           std::fabs(axis.dot(rotation.c2)) * body.halfExtents.z;
}

Vec3 bodyAxis(const Mat3& rotation, int index) {
    return index == 0 ? rotation.c0 : (index == 1 ? rotation.c1 : rotation.c2);
}

struct Polygon {
    Vec3 points[8];
    int count = 0;
};

void addPoint(Polygon& polygon, const Vec3& point) {
    if (polygon.count < 8) polygon.points[polygon.count++] = point;
}

/// Sutherland-Hodgman clip of `input` against the half-space
/// dot(p, planeNormal) <= planeOffset.
void clipAgainstPlane(const Polygon& input, const Vec3& planeNormal,
                      float planeOffset, Polygon& output) {
    output.count = 0;
    if (input.count == 0) return;

    for (int i = 0; i < input.count; ++i) {
        const Vec3 a = input.points[i];
        const Vec3 b = input.points[(i + 1) % input.count];
        const float da = a.dot(planeNormal) - planeOffset;
        const float db = b.dot(planeNormal) - planeOffset;

        if (da <= 0.0f) addPoint(output, a);
        if ((da < 0.0f && db > 0.0f) || (da > 0.0f && db < 0.0f)) {
            const float t = da / (da - db);
            addPoint(output, a + (b - a) * t);
        }
    }
}

void addContactPoint(Contact& contact, const Vec3& point, float separation) {
    // Merge points that landed on the same spot after clipping.
    for (int i = 0; i < contact.pointCount; ++i) {
        if ((contact.points[i].position - point).lengthSquared() < 1.0e-8f) {
            contact.points[i].separation =
                std::min(contact.points[i].separation, separation);
            return;
        }
    }
    if (contact.pointCount >= 4) return;
    ContactPoint& out = contact.points[contact.pointCount++];
    out.position = point;
    out.separation = separation;
    out.normalImpulse = 0.0f;
    out.tangentImpulse = Vec3(0.0f);
}

/**
 * Build the manifold for a face contact.
 *
 * `referenceNormal` points from the reference box toward the incident box.
 * The public contact normal is recomputed afterwards so it always points from
 * body A to body B.
 */
void buildFaceManifold(const RigidBody& reference, const RigidBody& incident,
                       const Vec3& referenceNormal, Contact& contact) {
    const Mat3 refRotation = reference.rotationMatrix();
    const Mat3 incRotation = incident.rotationMatrix();

    // Reference face: the local axis best aligned with referenceNormal.
    int refAxis = 0;
    float refBest = -1.0f;
    for (int i = 0; i < 3; ++i) {
        const float d = std::fabs(bodyAxis(refRotation, i).dot(referenceNormal));
        if (d > refBest) {
            refBest = d;
            refAxis = i;
        }
    }
    const float refSign =
        bodyAxis(refRotation, refAxis).dot(referenceNormal) >= 0.0f ? 1.0f
                                                                    : -1.0f;
    const Vec3 refAxisDir = bodyAxis(refRotation, refAxis);
    const Vec3 refFaceCenter =
        reference.position +
        refAxisDir * (refSign * reference.halfExtents[refAxis]);

    const int refU = (refAxis + 1) % 3;
    const int refV = (refAxis + 2) % 3;
    const Vec3 u = bodyAxis(refRotation, refU);
    const Vec3 v = bodyAxis(refRotation, refV);
    const float halfU = reference.halfExtents[refU];
    const float halfV = reference.halfExtents[refV];

    // Incident face: the local axis most anti-parallel to referenceNormal.
    int incAxis = 0;
    float incBest = std::numeric_limits<float>::infinity();
    for (int i = 0; i < 3; ++i) {
        const float d = bodyAxis(incRotation, i).dot(referenceNormal);
        if (d < incBest) {
            incBest = d;
            incAxis = i;
        }
    }
    const Vec3 incAxisDir = bodyAxis(incRotation, incAxis);
    const float incSign = incAxisDir.dot(referenceNormal) < 0.0f ? 1.0f : -1.0f;
    const Vec3 incFaceCenter =
        incident.position +
        incAxisDir * (incSign * incident.halfExtents[incAxis]);

    const Vec3 iu = bodyAxis(incRotation, (incAxis + 1) % 3);
    const Vec3 iv = bodyAxis(incRotation, (incAxis + 2) % 3);
    const float halfIU = incident.halfExtents[(incAxis + 1) % 3];
    const float halfIV = incident.halfExtents[(incAxis + 2) % 3];

    Polygon polygon;
    addPoint(polygon, incFaceCenter + iu * halfIU + iv * halfIV);
    addPoint(polygon, incFaceCenter - iu * halfIU + iv * halfIV);
    addPoint(polygon, incFaceCenter - iu * halfIU - iv * halfIV);
    addPoint(polygon, incFaceCenter + iu * halfIU - iv * halfIV);

    // Clip the incident quad against the four side planes of the reference
    // face. The face itself is not used as a clipping plane: the points below
    // it are exactly the ones that generate contacts.
    Polygon scratch;
    clipAgainstPlane(polygon, u, halfU, scratch);
    clipAgainstPlane(scratch, -u, halfU, polygon);
    clipAgainstPlane(polygon, v, halfV, scratch);
    clipAgainstPlane(scratch, -v, halfV, polygon);

    const float tolerance = 0.02f;
    for (int i = 0; i < polygon.count; ++i) {
        const Vec3& point = polygon.points[i];
        const float separation = (point - refFaceCenter).dot(referenceNormal);
        if (separation > tolerance) continue;
        const Vec3 onFace = point - referenceNormal * separation;
        addContactPoint(contact, onFace, std::min(separation, 0.0f));
    }

    if (contact.pointCount == 0) {
        const float separation =
            (incFaceCenter - refFaceCenter).dot(referenceNormal);
        const Vec3 onFace = incFaceCenter - referenceNormal * separation;
        addContactPoint(contact, onFace, std::min(separation, 0.0f));
    }
}

void buildEdgeFallback(const RigidBody& a, const RigidBody& b,
                       const Vec3& normal, Contact& contact) {
    const Mat3 ra = a.rotationMatrix();
    const Mat3 rb = b.rotationMatrix();

    // Support points in +normal on A and -normal on B give the closest pair of
    // features for an edge/edge axis. A single contact is enough there: cubes
    // rarely rest on an edge, and the face path handles the stable cases.
    Vec3 supportA = a.position;
    Vec3 supportB = b.position;
    for (int i = 0; i < 3; ++i) {
        const Vec3 axisA = bodyAxis(ra, i);
        const Vec3 axisB = bodyAxis(rb, i);
        supportA += axisA * (axisA.dot(normal) >= 0.0f ? a.halfExtents[i]
                                                       : -a.halfExtents[i]);
        supportB += axisB * (axisB.dot(normal) >= 0.0f ? -b.halfExtents[i]
                                                       : b.halfExtents[i]);
    }

    const Vec3 point = (supportA + supportB) * 0.5f;
    const float separation = (supportB - supportA).dot(normal);
    addContactPoint(contact, point, std::min(separation, 0.0f));
}

void applyContactImpulse(RigidBody& a, RigidBody& b, const Vec3& impulse,
                         const Vec3& point) {
    // A sleeping body behaves like static support: it must not be pushed by a
    // contact unless it has been woken. Otherwise a slow neighbour can drag it
    // out of the grid (the broad-phase box is only refreshed while awake) and
    // the pile slowly sinks through the floor.
    if (!a.isStatic && a.awake) a.applyImpulse(-impulse, point, false);
    if (!b.isStatic && b.awake) b.applyImpulse(impulse, point, false);
}

float solverInverseMass(const RigidBody& body) {
    return !body.isStatic && body.awake ? body.inverseMass : 0.0f;
}

Mat3 solverInverseInertia(const RigidBody& body) {
    return !body.isStatic && body.awake ? body.worldInverseInertia() : Mat3{};
}

float effectiveMass(const RigidBody& a, const RigidBody& b, const Vec3& rA,
                    const Vec3& rB, const Vec3& direction,
                    const Mat3& invInertiaA, const Mat3& invInertiaB) {
    const Vec3 rnA = cross(rA, direction);
    const Vec3 rnB = cross(rB, direction);
    const float angularA = rnA.dot(invInertiaA * rnA);
    const float angularB = rnB.dot(invInertiaB * rnB);
    return solverInverseMass(a) + solverInverseMass(b) + angularA + angularB;
}

Vec3 tangentVelocity(const Vec3& relativeVelocity, const Vec3& normal) {
    return relativeVelocity - normal * relativeVelocity.dot(normal);
}

} // namespace

// ---------------------------------------------------------------------------
// Narrow phase
// ---------------------------------------------------------------------------

bool collideBoxes(const RigidBody& a, const RigidBody& b, Contact& contact) {
    const Mat3 ra = a.rotationMatrix();
    const Mat3 rb = b.rotationMatrix();
    const Vec3 delta = b.position - a.position;

    contact.a = const_cast<RigidBody*>(&a);
    contact.b = const_cast<RigidBody*>(&b);
    contact.pointCount = 0;
    contact.friction = std::sqrt(std::max(a.friction, 0.0f) *
                                 std::max(b.friction, 0.0f));
    contact.restitution = std::max(a.restitution, b.restitution);

    float bestSeparation = -std::numeric_limits<float>::infinity();
    Vec3 bestAxis;
    int bestOwner = -1; // 0 = face of A, 1 = face of B, 2 = cross axis

    auto testAxis = [&](const Vec3& rawAxis, int owner, int index) {
        const float lengthSquared = rawAxis.lengthSquared();
        if (lengthSquared < kAxisEpsilon) return true; // parallel axes
        const Vec3 axis = rawAxis / std::sqrt(lengthSquared);

        const float radiusA = projectedRadius(a, ra, axis);
        const float radiusB = projectedRadius(b, rb, axis);
        const float distance = std::fabs(delta.dot(axis));
        const float separation = distance - (radiusA + radiusB);
        if (separation > 0.0f) return false;

        // Prefer a face axis over a cross axis when both are nearly equal:
        // face manifolds are much more stable than a single edge point.
        const bool better = separation > bestSeparation + 1.0e-5f ||
                            (std::fabs(separation - bestSeparation) <= 1.0e-5f &&
                             owner != 2 && (bestOwner == 2 || bestOwner < 0));
        if (better) {
            bestSeparation = separation;
            bestAxis = axis;
            bestOwner = owner;
            (void)index;
        }
        return true;
    };

    for (int i = 0; i < 3; ++i) {
        if (!testAxis(bodyAxis(ra, i), 0, i)) return false;
    }
    for (int i = 0; i < 3; ++i) {
        if (!testAxis(bodyAxis(rb, i), 1, i)) return false;
    }
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            if (!testAxis(cross(bodyAxis(ra, i), bodyAxis(rb, j)), 2,
                          i * 3 + j)) {
                return false;
            }
        }
    }

    if (bestOwner < 0) return false;

    // The public normal always points from A to B.
    if (bestAxis.dot(delta) < 0.0f) bestAxis = -bestAxis;
    contact.normal = bestAxis;

    if (bestOwner == 0) {
        buildFaceManifold(a, b, bestAxis, contact);
    } else if (bestOwner == 1) {
        buildFaceManifold(b, a, -bestAxis, contact);
    } else {
        buildEdgeFallback(a, b, bestAxis, contact);
    }

    // The face builder may have found no point after clipping (e.g. numerical
    // grazing contact); fall back to the edge support point.
    if (contact.pointCount == 0) {
        buildEdgeFallback(a, b, bestAxis, contact);
    }

    return contact.pointCount > 0;
}

// ---------------------------------------------------------------------------
// World
// ---------------------------------------------------------------------------

PhysicsWorld::PhysicsWorld(const WorldConfig& config)
    : config_(config), grid_(config.broadPhaseCellSize) {
    stats_ = WorldStats{};
}

std::uint64_t PhysicsWorld::pairKey(const RigidBody& a,
                                    const RigidBody& b) const {
    const std::uint32_t low = std::min(a.id, b.id);
    const std::uint32_t high = std::max(a.id, b.id);
    return (static_cast<std::uint64_t>(low) << 32) |
           static_cast<std::uint64_t>(high);
}

RigidBody& PhysicsWorld::addBodyInternal(std::uint32_t id, const Vec3& position,
                                         const Vec3& halfExtents, float mass,
                                         const Quat& orientation,
                                         bool isStatic) {
    const auto existing = indexById_.find(id);
    if (existing != indexById_.end()) {
        grid_.remove(id);
        bodies_.erase(bodies_.begin() +
                      static_cast<std::ptrdiff_t>(existing->second));
        indexById_.clear();
        for (std::size_t i = 0; i < bodies_.size(); ++i) {
            indexById_[bodies_[i].id] = i;
        }
        // `contacts_` stores raw pointers into `bodies_`; erasing an element
        // invalidates all of them.
        contacts_.clear();
        contactFlags_.clear();
    }

    RigidBody body;
    body.id = id;
    body.position = position;
    body.sleepAnchorPosition = position;
    body.orientation = orientation.normalized();
    body.halfExtents = halfExtents;
    body.restitution = 0.10f;
    body.friction = 0.60f;
    body.linearDamping = config_.linearDamping;
    body.angularDamping = config_.angularDamping;
    if (isStatic || !(mass > 0.0f)) {
        body.setStatic();
    } else {
        body.setMass(mass);
        body.awake = true;
    }

    const std::size_t index = bodies_.size();
    bodies_.push_back(body);
    indexById_[id] = index;
    grid_.insert(id, bodies_.back().worldAABB());
    globalSleepTimer_ = 0.0f;
    return bodies_.back();
}

RigidBody& PhysicsWorld::addBox(std::uint32_t id, const Vec3& position,
                                const Vec3& halfExtents, float mass,
                                const Quat& orientation) {
    return addBodyInternal(id, position, halfExtents, mass, orientation, false);
}

RigidBody& PhysicsWorld::addStaticBox(std::uint32_t id, const Vec3& center,
                                      const Vec3& halfExtents,
                                      const Quat& orientation) {
    return addBodyInternal(id, center, halfExtents, 0.0f, orientation, true);
}

bool PhysicsWorld::removeBody(std::uint32_t id) {
    const auto it = indexById_.find(id);
    if (it == indexById_.end()) return false;

    grid_.remove(id);
    bodies_.erase(bodies_.begin() + static_cast<std::ptrdiff_t>(it->second));
    indexById_.clear();
    for (std::size_t i = 0; i < bodies_.size(); ++i) {
        indexById_[bodies_[i].id] = i;
    }

    // `contacts_` stores raw pointers into `bodies_`; erasing an element
    // invalidates all of them. The next step rebuilds the list.
    contacts_.clear();
    contactFlags_.clear();

    // Drop cached impulses that mention the removed body.
    for (auto cacheIt = cache_.begin(); cacheIt != cache_.end();) {
        const std::uint32_t low =
            static_cast<std::uint32_t>(cacheIt->first >> 32);
        const std::uint32_t high =
            static_cast<std::uint32_t>(cacheIt->first & 0xffffffffu);
        if (low == id || high == id) {
            cacheIt = cache_.erase(cacheIt);
        } else {
            ++cacheIt;
        }
    }
    return true;
}

RigidBody* PhysicsWorld::body(std::uint32_t id) {
    const auto it = indexById_.find(id);
    return it == indexById_.end() ? nullptr : &bodies_[it->second];
}

const RigidBody* PhysicsWorld::body(std::uint32_t id) const {
    const auto it = indexById_.find(id);
    return it == indexById_.end() ? nullptr : &bodies_[it->second];
}

void PhysicsWorld::clear() {
    bodies_.clear();
    indexById_.clear();
    awakeIndices_.clear();
    contactFlags_.clear();
    contacts_.clear();
    cache_.clear();
    clusterSleepTimers_.clear();
    globalSleepTimer_ = 0.0f;
    stats_ = WorldStats{};
    accumulator_ = 0.0f;
    grid_ = spatialkit::SpatialGrid(config_.broadPhaseCellSize);
}

void PhysicsWorld::wakeAll() {
    for (RigidBody& body : bodies_) {
        if (!body.isStatic) body.wake();
    }
    clusterSleepTimers_.clear();
    globalSleepTimer_ = 0.0f;
}

void PhysicsWorld::updateAwakeAABBs() {
    for (std::size_t index : awakeIndices_) {
        RigidBody& body = bodies_[index];
        grid_.update(body.id, body.worldAABB());
    }
}

void PhysicsWorld::step(float frameTime) {
    if (!(frameTime > 0.0f) || !std::isfinite(frameTime)) return;

    frameTime = std::min(frameTime, config_.maxFrameTime);
    accumulator_ += frameTime;

    int substeps = 0;
    while (accumulator_ + 1.0e-7f >= config_.fixedTimeStep &&
           substeps < config_.maxSubSteps) {
        stepFixed(config_.fixedTimeStep);
        accumulator_ -= config_.fixedTimeStep;
        ++substeps;
    }

    // Do not let a long frame build an ever-growing debt (spiral of death).
    if (substeps == config_.maxSubSteps && accumulator_ > 4.0f * config_.fixedTimeStep) {
        accumulator_ = 0.0f;
    }
    stats_.substeps = static_cast<std::size_t>(substeps);
}

void PhysicsWorld::stepFixed(float dt) {
    if (!(dt > 0.0f) || !std::isfinite(dt)) return;

    stats_ = WorldStats{};
    stats_.bodyCount = bodies_.size();
    awakeIndices_.clear();
    awakeIndices_.reserve(bodies_.size());
    for (std::size_t i = 0; i < bodies_.size(); ++i) {
        const RigidBody& body = bodies_[i];
        if (body.isStatic) {
            ++stats_.staticCount;
        } else if (body.awake) {
            awakeIndices_.push_back(i);
        }
    }
    stats_.awakeCount = awakeIndices_.size();
    stats_.sleepingCount =
        stats_.bodyCount - stats_.staticCount - stats_.awakeCount;

    // Nothing moves when every dynamic body is asleep. This is the common case
    // for a settled scene and keeps a large pile cheap.
    if (awakeIndices_.empty()) return;

    contactFlags_.assign(bodies_.size(), 0);

    // ── Forces ──────────────────────────────────────────────────────────────
    const float linearDamping = std::exp(-config_.linearDamping * dt);
    const float angularDamping = std::exp(-config_.angularDamping * dt);
    for (std::size_t index : awakeIndices_) {
        RigidBody& body = bodies_[index];
        body.linearVelocity += config_.gravity * dt;
        body.linearVelocity *= linearDamping;
        body.angularVelocity *= angularDamping;

        // Sleep thresholds are squared below; clamp tiny velocities to zero so
        // a resting stack does not keep itself awake through rounding noise.
        if (body.linearVelocity.lengthSquared() < 1.0e-8f) {
            body.linearVelocity = Vec3(0.0f);
        }
        if (body.angularVelocity.lengthSquared() < 1.0e-8f) {
            body.angularVelocity = Vec3(0.0f);
        }
    }

    if (config_.enableCCD) {
        applyCCD(dt);
        // CCD moved awake bodies before the contact pass; refresh their
        // broad-phase entries so the first contact query sees the post-CCD
        // positions.
        updateAwakeAABBs();
    }

    collectContacts();
    warmStart();
    solveVelocities();
    applyContactDamping(dt);
    integratePositions(dt);
    correctPositions();

    updateAwakeAABBs();
    updateSleeping(dt);

    // Sleeping transitions happen during the step; refresh the counters so the
    // HUD reports the state the next frame actually starts from.
    stats_.awakeCount = 0;
    for (std::size_t index : awakeIndices_) {
        if (bodies_[index].awake) ++stats_.awakeCount;
    }
    stats_.sleepingCount =
        stats_.bodyCount - stats_.staticCount - stats_.awakeCount;

    // Keep the warm-start cache bounded even in a long-running game.
    if (cache_.size() > 100000) cache_.clear();
}

void PhysicsWorld::collectContacts() {
    contacts_.clear();

    // Canonical candidate pairs: (low id, high id). Sort/unique so a pair that
    // shares a cell is only tested once even if both queries find it.
    std::vector<std::uint64_t> candidates;
    candidates.reserve(bodies_.size() * 4);

    for (std::size_t index : awakeIndices_) {
        const RigidBody& body = bodies_[index];
        const std::vector<std::uint32_t> neighbours =
            grid_.queryOverlap(body.worldAABB());
        for (std::uint32_t otherId : neighbours) {
            if (otherId == body.id) continue;
            const std::uint32_t low = std::min(body.id, otherId);
            const std::uint32_t high = std::max(body.id, otherId);
            candidates.push_back((static_cast<std::uint64_t>(low) << 32) |
                                 static_cast<std::uint64_t>(high));
        }
    }

    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()),
                     candidates.end());
    stats_.candidatePairs = candidates.size();

    for (std::uint64_t key : candidates) {
        const std::uint32_t low = static_cast<std::uint32_t>(key >> 32);
        const std::uint32_t high =
            static_cast<std::uint32_t>(key & 0xffffffffu);
        RigidBody* a = body(low);
        RigidBody* b = body(high);
        if (a == nullptr || b == nullptr) continue;
        const bool aActive = !a->isStatic && a->awake;
        const bool bActive = !b->isStatic && b->awake;
        // Static-static, sleeping-static and sleeping-sleeping pairs need no
        // contact. A sleeping body is only processed when an awake body can
        // wake it below.
        if (!aActive && !bActive) continue;

        Contact contact;
        if (!collideBoxes(*a, *b, contact)) continue;

        // Cache the pre-solve separating speed for restitution. Doing this
        // once (instead of using the current speed in every iteration) keeps
        // later iterations from removing the bounce.
        for (int i = 0; i < contact.pointCount; ++i) {
            ContactPoint& point = contact.points[i];
            const Vec3 relative =
                b->pointVelocity(point.position) -
                a->pointVelocity(point.position);
            const float normalSpeed = relative.dot(contact.normal);
            if (normalSpeed < -config_.restitutionThreshold) {
                point.targetNormalVelocity =
                    -contact.restitution * normalSpeed;
            }
        }

        // Only a moving body should wake a sleeping one. Waking on every
        // contact with any awake neighbour makes a large, calm pile wake
        // itself forever: one awake box resets its neighbours' sleep timers.
        if (!a->isStatic && !b->isStatic) {
            const float wakeLinear =
                config_.wakeLinearThreshold * config_.wakeLinearThreshold;
            const float wakeAngular =
                config_.wakeAngularThreshold * config_.wakeAngularThreshold;
            auto moving = [wakeLinear, wakeAngular](const RigidBody& body) {
                return body.awake &&
                       (body.linearVelocity.lengthSquared() >= wakeLinear ||
                        body.angularVelocity.lengthSquared() >= wakeAngular);
            };
            if (!b->awake && moving(*a)) { b->wake(); globalSleepTimer_ = 0.0f; }
            if (!a->awake && moving(*b)) { a->wake(); globalSleepTimer_ = 0.0f; }
        }

        stats_.contactPoints += static_cast<std::size_t>(contact.pointCount);
        if (!a->isStatic) {
            contactFlags_[static_cast<std::size_t>(a - bodies_.data())] = 1;
        }
        if (!b->isStatic) {
            contactFlags_[static_cast<std::size_t>(b - bodies_.data())] = 1;
        }
        contacts_.push_back(contact);
    }
    stats_.contactPairs = contacts_.size();

    // Drop warm-start entries that no longer touch; keeping them is harmless
    // but the map would grow with the number of pairs ever seen.
    std::unordered_map<std::uint64_t, CachedContact> nextCache;
    nextCache.reserve(contacts_.size());
    for (const Contact& contact : contacts_) {
        const std::uint64_t key = pairKey(*contact.a, *contact.b);
        const auto old = cache_.find(key);
        if (old != cache_.end()) nextCache.emplace(key, old->second);
    }
    cache_.swap(nextCache);
}

void PhysicsWorld::warmStart() {
    for (Contact& contact : contacts_) {
        const std::uint64_t key = pairKey(*contact.a, *contact.b);
        const auto cached = cache_.find(key);
        if (cached == cache_.end() || contact.pointCount == 0) continue;

        const float normalShare =
            cached->second.normalImpulse /
            static_cast<float>(contact.pointCount);
        const Vec3 tangentShare =
            cached->second.tangentImpulse /
            static_cast<float>(contact.pointCount);
        for (int i = 0; i < contact.pointCount; ++i) {
            ContactPoint& point = contact.points[i];
            point.normalImpulse = normalShare;
            point.tangentImpulse = tangentShare;
            const Vec3 impulse =
                contact.normal * normalShare + tangentShare;
            applyContactImpulse(*contact.a, *contact.b, impulse, point.position);
        }
    }
}

void PhysicsWorld::solveVelocities() {
    stats_.solverIterations = 0;

    for (int iteration = 0; iteration < config_.velocityIterations; ++iteration) {
        for (Contact& contact : contacts_) {
            RigidBody& a = *contact.a;
            RigidBody& b = *contact.b;
            const Vec3 normal = contact.normal;
            const Mat3 invInertiaA = solverInverseInertia(a);
            const Mat3 invInertiaB = solverInverseInertia(b);

            for (int i = 0; i < contact.pointCount; ++i) {
                ContactPoint& point = contact.points[i];
                const Vec3 rA = point.position - a.position;
                const Vec3 rB = point.position - b.position;

                const Vec3 relativeVelocity =
                    b.pointVelocity(point.position) -
                    a.pointVelocity(point.position);
                const float normalSpeed = relativeVelocity.dot(normal);

                const float kNormal =
                    effectiveMass(a, b, rA, rB, normal, invInertiaA,
                                  invInertiaB);
                if (kNormal <= 0.0f) continue;

                const float lambda =
                    (point.targetNormalVelocity - normalSpeed) / kNormal;
                const float oldImpulse = point.normalImpulse;
                point.normalImpulse =
                    std::max(oldImpulse + lambda, 0.0f);
                const float delta = point.normalImpulse - oldImpulse;
                applyContactImpulse(a, b, normal * delta, point.position);

                // Friction: solve against the current tangential velocity and
                // clamp the accumulated impulse to the Coulomb cone.
                const Vec3 relativeAfter =
                    b.pointVelocity(point.position) -
                    a.pointVelocity(point.position);
                const Vec3 tangent = tangentVelocity(relativeAfter, normal);
                const float tangentLength = tangent.length();
                if (tangentLength > 1.0e-5f) {
                    const Vec3 tangentDir = tangent / tangentLength;
                    const float kTangent =
                        effectiveMass(a, b, rA, rB, tangentDir, invInertiaA,
                                      invInertiaB);
                    if (kTangent > 0.0f) {
                        const float lambdaT =
                            -relativeAfter.dot(tangentDir) / kTangent;
                        const Vec3 oldTangent = point.tangentImpulse;
                        Vec3 newTangent = oldTangent + tangentDir * lambdaT;
                        const float limit =
                            contact.friction * point.normalImpulse;
                        const float length = newTangent.length();
                        if (length > limit && length > 0.0f) {
                            newTangent *= limit / length;
                        }
                        point.tangentImpulse = newTangent;
                        applyContactImpulse(a, b, newTangent - oldTangent,
                                            point.position);
                    }
                }
            }
        }
        ++stats_.solverIterations;
    }

    // Store the accumulated impulses for warm starting next frame.
    for (const Contact& contact : contacts_) {
        CachedContact cached;
        cached.pointCount = contact.pointCount;
        for (int i = 0; i < contact.pointCount; ++i) {
            cached.normalImpulse += contact.points[i].normalImpulse;
            cached.tangentImpulse += contact.points[i].tangentImpulse;
        }
        cache_[pairKey(*contact.a, *contact.b)] = cached;
    }
}

void PhysicsWorld::applyContactDamping(float dt) {
    if (!config_.enableContactDamping || contacts_.empty()) return;

    const float linearFactor =
        std::exp(-config_.contactLinearDamping * dt);
    const float angularFactor =
        std::exp(-config_.contactAngularDamping * dt);
    const float linearLimit =
        config_.contactDampingLinearSpeed * config_.contactDampingLinearSpeed;
    const float angularLimit =
        config_.contactDampingAngularSpeed * config_.contactDampingAngularSpeed;

    for (std::size_t i : awakeIndices_) {
        RigidBody& body = bodies_[i];
        if (!contactFlags_[i]) continue;
        if (body.linearVelocity.lengthSquared() >= linearLimit) continue;
        if (body.angularVelocity.lengthSquared() >= angularLimit) continue;
        body.linearVelocity *= linearFactor;
        body.angularVelocity *= angularFactor;
    }
}

void PhysicsWorld::integratePositions(float dt) {
    for (std::size_t index : awakeIndices_) {
        RigidBody& body = bodies_[index];
        body.position += body.linearVelocity * dt;
        body.orientation = integrateAngular(body.orientation,
                                            body.angularVelocity, dt);
    }
}

void PhysicsWorld::correctPositions() {
    if (config_.positionIterations <= 0) return;

    // Split the correction across iterations; each pass uses the remaining
    // penetration so repeated passes do not over-correct the same contact.
    for (int iteration = 0; iteration < config_.positionIterations; ++iteration) {
        float maxCorrection = 0.0f;
        for (Contact& contact : contacts_) {
            RigidBody& a = *contact.a;
            RigidBody& b = *contact.b;
            const float invA = solverInverseMass(a);
            const float invB = solverInverseMass(b);
            const float invSum = invA + invB;
            if (invSum <= 0.0f) continue;

            for (int i = 0; i < contact.pointCount; ++i) {
                ContactPoint& point = contact.points[i];
                const float penetration = -point.separation;
                if (penetration <= config_.penetrationSlop) continue;

                const float correction = std::min(
                    (penetration - config_.penetrationSlop) *
                        config_.baumgarte / invSum,
                    config_.maxPositionCorrection);
                if (correction <= 0.0f) continue;

                a.position -= contact.normal * (correction * invA);
                b.position += contact.normal * (correction * invB);
                point.separation += correction * invSum;
                maxCorrection = std::max(maxCorrection, correction);
            }
        }
        if (maxCorrection < 1.0e-5f) break;
    }
}

void PhysicsWorld::updateSleeping(float dt) {
    if (!config_.enableSleeping) return;

    const float clusterSize =
        config_.sleepClusterSize > 0.0f ? config_.sleepClusterSize : 4.0f;
    const float linearLimit =
        config_.sleepLinearThreshold * config_.sleepLinearThreshold;
    const float angularLimit =
        config_.sleepAngularThreshold * config_.sleepAngularThreshold;
    const float maxLinear =
        config_.sleepMaxLinearSpeed * config_.sleepMaxLinearSpeed;
    const float maxAngular =
        config_.sleepMaxAngularSpeed * config_.sleepMaxAngularSpeed;
    const float moveTolerance =
        config_.sleepMoveTolerance > 0.0f ? config_.sleepMoveTolerance : 0.05f;
    const float moveToleranceSquared = moveTolerance * moveTolerance;

    auto clusterKey = [clusterSize](const Vec3& position) {
        const std::int32_t x =
            static_cast<std::int32_t>(std::floor(position.x / clusterSize));
        const std::int32_t y =
            static_cast<std::int32_t>(std::floor(position.y / clusterSize));
        const std::int32_t z =
            static_cast<std::int32_t>(std::floor(position.z / clusterSize));
        std::uint64_t hash = 1469598103934665603ull;
        const auto mix = [&hash](std::int32_t value) {
            hash ^= static_cast<std::uint32_t>(value);
            hash *= 1099511628211ull;
            hash ^= hash >> 32;
        };
        mix(x);
        mix(y);
        mix(z);
        return hash;
    };

    struct ClusterStats {
        float sumLinear = 0.0f;
        float sumAngular = 0.0f;
        std::size_t contactingCount = 0;
        bool allowSleep = true;
        bool disturbed = false;
    };

    std::unordered_map<std::uint64_t, ClusterStats> clusters;
    clusters.reserve(bodies_.size() / 8 + 8);

    // Pass 1: per-body sleep timer and cluster aggregation. A body only
    // accumulates sleep time while it is supported by a contact and stays
    // inside a small radius. Displacement is far more reliable in a deep
    // stack than an instantaneous velocity threshold.
    for (std::size_t index : awakeIndices_) {
        RigidBody& body = bodies_[index];
        const bool fast =
            body.linearVelocity.lengthSquared() >= maxLinear ||
            body.angularVelocity.lengthSquared() >= maxAngular;
        const bool supported = contactFlags_[index] != 0;

        bool displaced = false;
        if (fast) {
            body.sleepAnchorPosition = body.position;
            body.sleepTime = 0.0f;
            body.awakeTime = 0.0f;
        } else {
            displaced =
                (body.position - body.sleepAnchorPosition).lengthSquared() >
                moveToleranceSquared;
            if (displaced) body.sleepAnchorPosition = body.position;
            if (!supported || displaced) {
                body.sleepTime = 0.0f;
            } else {
                body.sleepTime += dt;
            }
        }

        ClusterStats& cluster =
            clusters[clusterKey(body.sleepAnchorPosition)];
        if (!body.allowSleep) cluster.allowSleep = false;
        if (fast) continue;
        if (displaced) cluster.disturbed = true;
        if (!supported) continue;
        ++cluster.contactingCount;
        cluster.sumLinear += body.linearVelocity.lengthSquared();
        cluster.sumAngular += body.angularVelocity.lengthSquared();
    }

    std::unordered_map<std::uint64_t, float> timers;
    timers.reserve(clusters.size());
    std::unordered_map<std::uint64_t, float> nextTimers;
    nextTimers.reserve(clusters.size());

    for (const auto& entry : clusters) {
        const std::uint64_t key = entry.first;
        const ClusterStats& cluster = entry.second;
        const auto previous = clusterSleepTimers_.find(key);
        float timer = previous == clusterSleepTimers_.end()
                          ? 0.0f
                          : previous->second;

        const bool calm =
            cluster.allowSleep && !cluster.disturbed &&
            cluster.contactingCount > 0 &&
            cluster.sumLinear /
                    static_cast<float>(cluster.contactingCount) <=
                linearLimit &&
            cluster.sumAngular /
                    static_cast<float>(cluster.contactingCount) <=
                angularLimit;

        timer = calm ? timer + dt : 0.0f;
        timers.emplace(key, timer);
        nextTimers.emplace(key, timer);
    }
    clusterSleepTimers_.swap(nextTimers);

    float globalSumLinear = 0.0f;
    float globalSumAngular = 0.0f;
    std::size_t globalContacting = 0;
    bool globalAllowSleep = true;
    bool globalDisturbed = false;
    for (const auto& entry : clusters) {
        const ClusterStats& cluster = entry.second;
        globalSumLinear += cluster.sumLinear;
        globalSumAngular += cluster.sumAngular;
        globalContacting += cluster.contactingCount;
        if (!cluster.allowSleep) globalAllowSleep = false;
        if (cluster.disturbed) globalDisturbed = true;
    }

    const bool globalCalm =
        globalAllowSleep && !globalDisturbed && globalContacting > 0 &&
        globalSumLinear / static_cast<float>(globalContacting) <= linearLimit &&
        globalSumAngular / static_cast<float>(globalContacting) <= angularLimit;
    if (!globalCalm) {
        globalSleepTimer_ = 0.0f;
    } else {
        globalSleepTimer_ += dt;
    }
    const bool globalTriggered = globalSleepTimer_ >= config_.sleepTime;

    // Pass 2: sleep a body when its own timer, its spatial cluster or the
    // whole scene has been calm long enough. Contact damping has already
    // removed the residual jitter, so this mostly closes the last bodies of a
    // big pile at once instead of leaving a few stragglers awake forever.
    for (std::size_t index : awakeIndices_) {
        RigidBody& body = bodies_[index];
        const bool fast =
            body.linearVelocity.lengthSquared() >= maxLinear ||
            body.angularVelocity.lengthSquared() >= maxAngular;
        if (fast) continue;

        const bool supported = contactFlags_[index] != 0;
        if (!supported) continue;

        const auto timerIt =
            timers.find(clusterKey(body.sleepAnchorPosition));
        const bool bodyCalm = body.sleepTime >= config_.sleepTime * 0.5f;
        const bool clusterReady = bodyCalm && timerIt != timers.end() &&
                                  timerIt->second >= config_.sleepTime;
        const bool individualReady = body.sleepTime >= config_.sleepTime;

        body.awakeTime += dt;
        const bool forceSleep =
            body.awakeTime >= config_.sleepForceTime &&
            body.linearVelocity.lengthSquared() <
                config_.sleepForceLinearSpeed *
                    config_.sleepForceLinearSpeed &&
            body.angularVelocity.lengthSquared() <
                config_.sleepForceAngularSpeed *
                    config_.sleepForceAngularSpeed;

        if (individualReady || clusterReady ||
            (globalTriggered && bodyCalm) || forceSleep) {
            body.awake = false;
            body.linearVelocity = Vec3(0.0f);
            body.angularVelocity = Vec3(0.0f);
            body.sleepTime = 0.0f;
            body.awakeTime = 0.0f;
            body.sleepAnchorPosition = body.position;
        }
    }
}

void PhysicsWorld::applyCCD(float dt) {
    if (!(dt > 0.0f)) return;

    for (std::size_t index : awakeIndices_) {
        RigidBody& body = bodies_[index];
        const Vec3 delta = body.linearVelocity * dt;
        if (delta.lengthSquared() <
            config_.ccdMotionThreshold * config_.ccdMotionThreshold) {
            continue;
        }

        const spatialkit::AABB start = body.worldAABB();
        const spatialkit::AABB swept = start.merged(start.translated(delta));
        const std::vector<std::uint32_t> candidates =
            grid_.queryOverlap(swept);

        float bestT = 1.0f;
        Vec3 bestNormal;
        bool hit = false;

        for (std::uint32_t otherId : candidates) {
            if (otherId == body.id) continue;
            const RigidBody* other = this->body(otherId);
            if (other == nullptr || !other->isStatic) continue;

            const spatialkit::RayHit result =
                spatialkit::sweepAABB(start, delta, other->worldAABB());
            if (!result.hit) continue;
            if (result.t < bestT) {
                bestT = result.t;
                bestNormal = result.normal;
                hit = true;
            }
        }

        if (!hit) continue;

        const Vec3 center = start.center();
        const Vec3 target = center + delta * std::max(bestT, 0.0f);
        body.position = target - bestNormal * config_.ccdSafeMargin;

        const float normalSpeed = body.linearVelocity.dot(bestNormal);
        if (normalSpeed < 0.0f) {
            body.linearVelocity -=
                bestNormal * ((1.0f + body.restitution) * normalSpeed);
        }
        ++stats_.ccdHits;
    }
}

} // namespace skphysics
