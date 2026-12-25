#pragma once
// Double-precision vector / quaternion / matrix types for the simulation core.
// Conventions: right-handed frames. Ship body: +Z thrust, +Y dorsal, +X left.
// Quaternions rotate local -> world (v_world = q.rotate(v_local)).

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sj {

inline constexpr double kPi = std::numbers::pi;
inline constexpr double kDeg = kPi / 180.0;

struct Vec3 {
    double x = 0, y = 0, z = 0;
    constexpr Vec3() = default;
    constexpr Vec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
    constexpr Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator-() const { return {-x, -y, -z}; }
    constexpr Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator/(double s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(double s) { x *= s; y *= s; z *= s; return *this; }
    constexpr double operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
};
inline constexpr Vec3 operator*(double s, const Vec3& v) { return v * s; }
inline constexpr double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline constexpr Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline constexpr double norm2(const Vec3& v) { return dot(v, v); }
inline double norm(const Vec3& v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalized(const Vec3& v, const Vec3& fallback = {0, 0, 1}) {
    const double n = norm(v);
    return n > 1e-12 ? v / n : fallback;
}

struct Mat3 {
    double m[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    static Mat3 diag(double a, double b, double c) {
        Mat3 r; r.m[0][0] = a; r.m[1][1] = b; r.m[2][2] = c; return r;
    }
    Vec3 operator*(const Vec3& v) const {
        return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
                m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
    }
    Mat3 operator+(const Mat3& o) const {
        Mat3 r;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r.m[i][j] = m[i][j] + o.m[i][j];
        return r;
    }
    Mat3 inverse() const {
        const double a = m[0][0], b = m[0][1], c = m[0][2];
        const double d = m[1][0], e = m[1][1], f = m[1][2];
        const double g = m[2][0], h = m[2][1], i = m[2][2];
        const double A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
        const double det = a * A + b * B + c * C;
        const double s = 1.0 / det;
        Mat3 r;
        r.m[0][0] = A * s; r.m[0][1] = -(b * i - c * h) * s; r.m[0][2] = (b * f - c * e) * s;
        r.m[1][0] = B * s; r.m[1][1] = (a * i - c * g) * s;  r.m[1][2] = -(a * f - c * d) * s;
        r.m[2][0] = C * s; r.m[2][1] = -(a * h - b * g) * s; r.m[2][2] = (a * e - b * d) * s;
        return r;
    }
};

struct Quat {
    double w = 1, x = 0, y = 0, z = 0;
    constexpr Quat() = default;
    constexpr Quat(double w_, double x_, double y_, double z_) : w(w_), x(x_), y(y_), z(z_) {}

    static Quat fromAxisAngle(const Vec3& axis, double angle) {
        const Vec3 a = sj::normalized(axis);
        const double s = std::sin(angle * 0.5);
        return {std::cos(angle * 0.5), a.x * s, a.y * s, a.z * s};
    }
    // Exponential map: rotation vector (axis * angle) -> quaternion.
    static Quat fromRotationVector(const Vec3& r) {
        const double th = norm(r);
        if (th < 1e-12) return Quat{1, r.x * 0.5, r.y * 0.5, r.z * 0.5}.normalized();
        return fromAxisAngle(r / th, th);
    }
    // Rotation whose columns are the given orthonormal basis vectors (local X, Y, Z in world).
    static Quat fromBasis(const Vec3& X, const Vec3& Y, const Vec3& Z) {
        const double m00 = X.x, m01 = Y.x, m02 = Z.x;
        const double m10 = X.y, m11 = Y.y, m12 = Z.y;
        const double m20 = X.z, m21 = Y.z, m22 = Z.z;
        const double tr = m00 + m11 + m22;
        Quat q;
        if (tr > 0) {
            const double s = 0.5 / std::sqrt(tr + 1.0);
            q = {0.25 / s, (m21 - m12) * s, (m02 - m20) * s, (m10 - m01) * s};
        } else if (m00 > m11 && m00 > m22) {
            const double s = 2.0 * std::sqrt(1.0 + m00 - m11 - m22);
            q = {(m21 - m12) / s, 0.25 * s, (m01 + m10) / s, (m02 + m20) / s};
        } else if (m11 > m22) {
            const double s = 2.0 * std::sqrt(1.0 + m11 - m00 - m22);
            q = {(m02 - m20) / s, (m01 + m10) / s, 0.25 * s, (m12 + m21) / s};
        } else {
            const double s = 2.0 * std::sqrt(1.0 + m22 - m00 - m11);
            q = {(m10 - m01) / s, (m02 + m20) / s, (m12 + m21) / s, 0.25 * s};
        }
        return q.normalized();
    }
    constexpr Quat operator*(const Quat& b) const {
        return {w * b.w - x * b.x - y * b.y - z * b.z,
                w * b.x + x * b.w + y * b.z - z * b.y,
                w * b.y - x * b.z + y * b.w + z * b.x,
                w * b.z + x * b.y - y * b.x + z * b.w};
    }
    constexpr Quat operator-() const { return {-w, -x, -y, -z}; }
    constexpr Quat conj() const { return {w, -x, -y, -z}; }
    Quat normalized() const {
        const double n = std::sqrt(w * w + x * x + y * y + z * z);
        return n > 0 ? Quat{w / n, x / n, y / n, z / n} : Quat{};
    }
    Vec3 rotate(const Vec3& v) const {
        const Vec3 u{x, y, z};
        const Vec3 t = cross(u, v) * 2.0;
        return v + t * w + cross(u, t);
    }
    void toMatrix(double m[3][3]) const {
        const double xx = x * x, yy = y * y, zz = z * z, xy = x * y, xz = x * z, yz = y * z;
        const double wx = w * x, wy = w * y, wz = w * z;
        m[0][0] = 1 - 2 * (yy + zz); m[0][1] = 2 * (xy - wz);     m[0][2] = 2 * (xz + wy);
        m[1][0] = 2 * (xy + wz);     m[1][1] = 1 - 2 * (xx + zz); m[1][2] = 2 * (yz - wx);
        m[2][0] = 2 * (xz - wy);     m[2][1] = 2 * (yz + wx);     m[2][2] = 1 - 2 * (xx + yy);
    }
};

inline double qdot(const Quat& a, const Quat& b) { return a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z; }
inline double angleBetween(const Quat& a, const Quat& b) {
    return 2.0 * std::acos(std::min(1.0, std::fabs(qdot(a, b))));
}

// Euler angles for the rotation R = Rx(x) * Ry(y) * Rz(z) (outer gimbal X, middle Y, inner Z).
inline Vec3 eulerXYZ(const Quat& q) {
    double m[3][3];
    q.toMatrix(m);
    const double y = std::asin(std::clamp(m[0][2], -1.0, 1.0));
    if (std::fabs(m[0][2]) < 0.9999999)
        return {std::atan2(-m[1][2], m[2][2]), y, std::atan2(-m[0][1], m[0][0])};
    return {std::atan2(m[2][1], m[1][1]), y, 0.0};
}

} // namespace sj
