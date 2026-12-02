/**
 * @file body.hpp
 * @brief Rigid body state used by the optional skphysics module.
 */

#pragma once

#include "skphysics/math.hpp"
#include "spatialkit/geometry.hpp"

#include <cstdint>

namespace skphysics {

/**
 * @brief A box-shaped rigid body.
 *
 * The body stores its centre of mass, orientation and both linear and angular
 * velocity. Static bodies use `inverseMass == 0`; the same type is used for map
 * geometry and for moving props, which keeps the broad phase and the solver
 * simple.
 */
struct RigidBody {
    std::uint32_t id = 0;

    Vec3 position;                       ///< centre of mass, world space
    Quat orientation;                    ///< body -> world rotation
    Vec3 linearVelocity;                 ///< world units per second
    Vec3 angularVelocity;                ///< world radians per second
    Vec3 halfExtents{0.5f, 0.5f, 0.5f};  ///< box half size in local space

    float inverseMass = 0.0f;
    Vec3 inverseInertiaLocal{0.0f, 0.0f, 0.0f};

    float restitution = 0.10f;
    float friction = 0.60f;
    float linearDamping = 0.02f;
    float angularDamping = 0.04f;

    bool isStatic = true;
    bool awake = false;
    bool allowSleep = true;
    float sleepTime = 0.0f;
    /// How long the body has been continuously awake (safety net for bodies
    /// that keep jittering below the cluster-average threshold).
    float awakeTime = 0.0f;
    /// Stable spatial-cluster anchor. It only follows a body when it moves
    /// significantly, so a box on a cell boundary does not flip clusters and
    /// reset its sleep timer every frame.
    Vec3 sleepAnchorPosition;


    /// User payload; the demo uses it for colour indices, WEXYRON for block
    /// indices. The physics code never interprets it.
    std::uint32_t userData = 0;

    float mass() const {
        return inverseMass > 0.0f ? 1.0f / inverseMass : 0.0f;
    }

    /// Set the mass and the principal inertia of a uniform box.
    void setMass(float newMass) {
        if (!(newMass > 0.0f) || !std::isfinite(newMass)) {
            isStatic = true;
            inverseMass = 0.0f;
            inverseInertiaLocal = Vec3(0.0f, 0.0f, 0.0f);
            return;
        }
        isStatic = false;
        inverseMass = 1.0f / newMass;

        const float sx = 2.0f * halfExtents.x;
        const float sy = 2.0f * halfExtents.y;
        const float sz = 2.0f * halfExtents.z;
        const float ix = newMass * (sy * sy + sz * sz) / 12.0f;
        const float iy = newMass * (sx * sx + sz * sz) / 12.0f;
        const float iz = newMass * (sx * sx + sy * sy) / 12.0f;
        inverseInertiaLocal =
            Vec3(ix > 1.0e-9f ? 1.0f / ix : 0.0f,
                 iy > 1.0e-9f ? 1.0f / iy : 0.0f,
                 iz > 1.0e-9f ? 1.0f / iz : 0.0f);
    }

    void setStatic() {
        isStatic = true;
        inverseMass = 0.0f;
        inverseInertiaLocal = Vec3(0.0f, 0.0f, 0.0f);
        linearVelocity = Vec3(0.0f, 0.0f, 0.0f);
        angularVelocity = Vec3(0.0f, 0.0f, 0.0f);
        awake = false;
        sleepTime = 0.0f;
    }

    Mat3 rotationMatrix() const { return mat3FromQuat(orientation); }

    /// World-space inverse inertia tensor: R * invI_local * R^T.
    Mat3 worldInverseInertia() const {
        if (isStatic) return Mat3{};
        const Mat3 r = rotationMatrix();
        const Mat3 local = Mat3{Vec3(inverseInertiaLocal.x, 0.0f, 0.0f),
                                Vec3(0.0f, inverseInertiaLocal.y, 0.0f),
                                Vec3(0.0f, 0.0f, inverseInertiaLocal.z)};
        return r * local * r.transpose();
    }

    /// World-space axis-aligned bounds around the oriented box.
    spatialkit::AABB worldAABB() const {
        const Mat3 r = rotationMatrix();
        const Vec3 extent(
            std::fabs(r.c0.x) * halfExtents.x +
                std::fabs(r.c1.x) * halfExtents.y +
                std::fabs(r.c2.x) * halfExtents.z,
            std::fabs(r.c0.y) * halfExtents.x +
                std::fabs(r.c1.y) * halfExtents.y +
                std::fabs(r.c2.y) * halfExtents.z,
            std::fabs(r.c0.z) * halfExtents.x +
                std::fabs(r.c1.z) * halfExtents.y +
                std::fabs(r.c2.z) * halfExtents.z);
        return spatialkit::AABB::fromCenterHalfExtents(position, extent);
    }

    /// Velocity of the material point `worldPoint` (linear + angular).
    Vec3 pointVelocity(const Vec3& worldPoint) const {
        return linearVelocity + cross(angularVelocity, worldPoint - position);
    }

    void applyImpulse(const Vec3& impulse, const Vec3& worldPoint,
                      bool wakeBody = true) {
        if (isStatic) return;
        linearVelocity += impulse * inverseMass;
        const Vec3 r = worldPoint - position;
        angularVelocity += worldInverseInertia() * cross(r, impulse);
        if (wakeBody) wake();
    }

    void applyCentralImpulse(const Vec3& impulse, bool wakeBody = true) {
        if (isStatic) return;
        linearVelocity += impulse * inverseMass;
        if (wakeBody) wake();
    }

    void applyTorqueImpulse(const Vec3& impulse, bool wakeBody = true) {
        if (isStatic) return;
        angularVelocity += worldInverseInertia() * impulse;
        if (wakeBody) wake();
    }

    void wake() {
        if (isStatic) return;
        awake = true;
        sleepTime = 0.0f;
        awakeTime = 0.0f;
        sleepAnchorPosition = position;
    }
};

} // namespace skphysics
