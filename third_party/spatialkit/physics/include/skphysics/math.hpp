/**
 * @file math.hpp
 * @brief Small rotation/quaternion helpers for the optional rigid-body module.
 *
 * The module deliberately uses spatialkit::Vec3 only, so the physics code stays
 * independent of GLM, OpenGL and any game engine. It is not part of the
 * header-only SpatialKit library: `skphysics` is an optional add-on used by the
 * demo and by WEXYRON.
 */

#pragma once

#include "spatialkit/geometry.hpp"

#include <cmath>

namespace skphysics {

using spatialkit::Vec3;

constexpr float kPi = 3.14159265358979323846f;

inline constexpr Vec3 cross(const Vec3& a, const Vec3& b) {
    return Vec3(a.y * b.z - a.z * b.y,
                a.z * b.x - a.x * b.z,
                a.x * b.y - a.y * b.x);
}

inline constexpr float dot(const Vec3& a, const Vec3& b) {
    return a.dot(b);
}

/// Unit quaternion. The default value is the identity rotation.
struct Quat {
    float w = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Quat() = default;
    constexpr Quat(float wValue, float xValue, float yValue, float zValue)
        : w(wValue), x(xValue), y(yValue), z(zValue) {}

    static constexpr Quat identity() { return Quat{}; }

    static Quat fromAxisAngle(const Vec3& axis, float angleRadians) {
        const Vec3 unit = axis.normalized();
        if (unit.lengthSquared() <= spatialkit::kEpsilon) {
            return Quat{};
        }
        const float half = angleRadians * 0.5f;
        const float s = std::sin(half);
        return Quat(std::cos(half), unit.x * s, unit.y * s, unit.z * s);
    }

    static Quat fromEuler(float yawRadians, float pitchRadians,
                          float rollRadians) {
        // Yaw (Y), pitch (X), roll (Z), matching the engine's usual order.
        const Quat yaw = fromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), yawRadians);
        const Quat pitch = fromAxisAngle(Vec3(1.0f, 0.0f, 0.0f), pitchRadians);
        const Quat roll = fromAxisAngle(Vec3(0.0f, 0.0f, 1.0f), rollRadians);
        return yaw * pitch * roll;
    }

    float lengthSquared() const { return w * w + x * x + y * y + z * z; }

    Quat normalized() const {
        const float len2 = lengthSquared();
        if (len2 <= spatialkit::kEpsilon) return Quat{};
        const float inv = 1.0f / std::sqrt(len2);
        return Quat(w * inv, x * inv, y * inv, z * inv);
    }

    Quat conjugate() const { return Quat(w, -x, -y, -z); }

    Quat operator*(const Quat& other) const {
        return Quat(w * other.w - x * other.x - y * other.y - z * other.z,
                    w * other.x + x * other.w + y * other.z - z * other.y,
                    w * other.y - x * other.z + y * other.w + z * other.x,
                    w * other.z + x * other.y - y * other.x + z * other.w);
    }

    Quat& operator*=(const Quat& other) {
        *this = *this * other;
        return *this;
    }

    /// Rotate `value` by this (assumed unit) quaternion.
    Vec3 rotate(const Vec3& value) const {
        const Vec3 qv(x, y, z);
        const Vec3 t = cross(qv, value) * 2.0f;
        return value + t * w + cross(qv, t);
    }
};

inline Quat operator*(float scalar, const Quat& q) {
    return Quat(q.w * scalar, q.x * scalar, q.y * scalar, q.z * scalar);
}

inline Quat normalize(const Quat& q) { return q.normalized(); }

/// Row-major-free 3x3 matrix stored as three column vectors.
struct Mat3 {
    Vec3 c0{1.0f, 0.0f, 0.0f};
    Vec3 c1{0.0f, 1.0f, 0.0f};
    Vec3 c2{0.0f, 0.0f, 1.0f};

    static constexpr Mat3 identity() { return Mat3{}; }

    Vec3 operator*(const Vec3& v) const {
        return c0 * v.x + c1 * v.y + c2 * v.z;
    }

    Mat3 operator*(const Mat3& other) const {
        Mat3 result;
        result.c0 = (*this) * other.c0;
        result.c1 = (*this) * other.c1;
        result.c2 = (*this) * other.c2;
        return result;
    }

    Mat3 operator*(float scalar) const {
        Mat3 result;
        result.c0 = c0 * scalar;
        result.c1 = c1 * scalar;
        result.c2 = c2 * scalar;
        return result;
    }

    Mat3 operator+(const Mat3& other) const {
        Mat3 result;
        result.c0 = c0 + other.c0;
        result.c1 = c1 + other.c1;
        result.c2 = c2 + other.c2;
        return result;
    }

    Mat3 transpose() const {
        Mat3 result;
        result.c0 = Vec3(c0.x, c1.x, c2.x);
        result.c1 = Vec3(c0.y, c1.y, c2.y);
        result.c2 = Vec3(c0.z, c1.z, c2.z);
        return result;
    }

    /// Element access with row `r` and column `c`.
    float at(int r, int c) const {
        const Vec3 column = c == 0 ? c0 : (c == 1 ? c1 : c2);
        return r == 0 ? column.x : (r == 1 ? column.y : column.z);
    }
};

inline Vec3 column(const Mat3& m, int index) {
    return index == 0 ? m.c0 : (index == 1 ? m.c1 : m.c2);
}

inline Mat3 mat3FromQuat(const Quat& q) {
    const Quat n = q.normalized();
    const float xx = n.x * n.x;
    const float yy = n.y * n.y;
    const float zz = n.z * n.z;
    const float xy = n.x * n.y;
    const float xz = n.x * n.z;
    const float yz = n.y * n.z;
    const float wx = n.w * n.x;
    const float wy = n.w * n.y;
    const float wz = n.w * n.z;

    Mat3 r;
    r.c0 = Vec3(1.0f - 2.0f * (yy + zz),
                2.0f * (xy + wz),
                2.0f * (xz - wy));
    r.c1 = Vec3(2.0f * (xy - wz),
                1.0f - 2.0f * (xx + zz),
                2.0f * (yz + wx));
    r.c2 = Vec3(2.0f * (xz + wy),
                2.0f * (yz - wx),
                1.0f - 2.0f * (xx + yy));
    return r;
}

/// Rotate a world-space vector into a body's local space.
inline Vec3 toLocal(const Mat3& rotation, const Vec3& world) {
    return rotation.transpose() * world;
}

/// Rotate a body-local vector into world space.
inline Vec3 toWorld(const Mat3& rotation, const Vec3& local) {
    return rotation * local;
}

/// Keep a quaternion from drifting away from unit length.
inline void renormalize(Quat& q) {
    q = q.normalized();
}

/// Integrate a quaternion by a world-space angular velocity over `dt`.
inline Quat integrateAngular(const Quat& orientation, const Vec3& angularVelocity,
                             float dt) {
    const Quat spin(0.0f, angularVelocity.x, angularVelocity.y,
                    angularVelocity.z);
    const Quat delta = spin * orientation;
    Quat result(orientation.w + 0.5f * delta.w * dt,
                orientation.x + 0.5f * delta.x * dt,
                orientation.y + 0.5f * delta.y * dt,
                orientation.z + 0.5f * delta.z * dt);
    return result.normalized();
}

} // namespace skphysics
