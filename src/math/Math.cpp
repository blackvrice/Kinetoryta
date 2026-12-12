#include <kinetoryta/math/Math.hpp>
#include <kinetoryta/math/Matrix.hpp>

#include <array>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

f32 wrapAngle(f32 a) noexcept {
    a = std::fmod(a + kPi, kTwoPi);
    if (a <= 0.f) {
        a += kTwoPi;
    }
    return a - kPi;
}

Vec3 anyPerpendicular(Vec3 v) noexcept {
    const Vec3 a = absv(v);
    const Vec3 other = (a.x <= a.y && a.x <= a.z) ? Vec3{1.f, 0.f, 0.f}
                       : (a.y <= a.z)             ? Vec3{0.f, 1.f, 0.f}
                                                  : Vec3{0.f, 0.f, 1.f};
    return safeNormalize(cross(v, other), {1.f, 0.f, 0.f});
}

Quat inverse(Quat q) noexcept {
    const f32 n = dot(q, q);
    if (n <= 0.f || !std::isfinite(n)) {
        return Quat::identity();
    }
    const f32 inv = 1.f / n;
    return {-q.x * inv, -q.y * inv, -q.z * inv, q.w * inv};
}

bool sameRotation(Quat a, Quat b, f32 tolRadians) noexcept {
    return angleBetween(a, b) <= tolRadians;
}

// acos(|dot|) 는 작은 각에서 잡음을 키운다 (dot = 1 - 6e-8 → 7e-4 rad). a⁻¹b 의 벡터부 · 스칼라부로 atan2 를 쓴다
f32 angleBetween(Quat a, Quat b) noexcept {
    const Quat r = conjugate(normalize(a)) * normalize(b);
    const f32 v = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
    return 2.f * std::atan2(v, std::abs(r.w));
}

Quat nlerp(Quat a, Quat b, f32 t) noexcept {
    b = alignHemisphere(a, b);
    return normalize(Quat{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t});
}

Quat fromAxisAngle(Vec3 axis, f32 angle) noexcept {
    const Vec3 n = safeNormalize(axis, {0.f, 1.f, 0.f});
    const f32 h = angle * 0.5f;
    const f32 s = std::sin(h);
    return {n.x * s, n.y * s, n.z * s, std::cos(h)};
}

AxisAngle toAxisAngle(Quat q) noexcept {
    q = normalize(q);
    if (q.w < 0.f) {
        q = negate(q);
    }
    const f32 s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    AxisAngle r;
    r.angle = 2.f * std::atan2(s, q.w);
    if (s < 1e-9f) {
        r.axis = {0.f, 1.f, 0.f};
        r.angle = 0.f;
    } else {
        r.axis = {q.x / s, q.y / s, q.z / s};
    }
    return r;
}

Quat fromToRotation(Vec3 from, Vec3 to) noexcept {
    const Vec3 f = safeNormalize(from, {0.f, 0.f, -1.f});
    const Vec3 t = safeNormalize(to, {0.f, 0.f, -1.f});
    const f32 d = dot(f, t);
    if (d >= 1.f - 1e-7f) {
        return Quat::identity();
    }
    if (d <= -1.f + 1e-7f) {
        const Vec3 axis = anyPerpendicular(f);
        return {axis.x, axis.y, axis.z, 0.f}; // 180°
    }
    const Vec3 c = cross(f, t);
    return normalize(Quat{c.x, c.y, c.z, 1.f + d});
}

Quat lookRotation(Vec3 forward, Vec3 up) noexcept {
    const Vec3 f = safeNormalize(forward, {0.f, 0.f, -1.f});
    Vec3 u = safeNormalize(up, {0.f, 1.f, 0.f});
    if (std::abs(dot(f, u)) > 0.9999f) {
        u = anyPerpendicular(f);
    }
    const Vec3 back = -f;                          // 로컬 +Z
    const Vec3 right = normalize(cross(u, back));  // 로컬 +X
    const Vec3 realUp = cross(back, right);        // 로컬 +Y
    return toQuat(Mat3::fromColumns(right, realUp, back));
}

Quat quatLog(Quat q) noexcept {
    const f32 vlen = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (vlen < 1e-7f) {
        return {0.f, 0.f, 0.f, 0.f};
    }
    const f32 angle = std::atan2(vlen, q.w);
    const f32 k = angle / vlen;
    return {q.x * k, q.y * k, q.z * k, 0.f};
}

Quat quatExp(Quat q) noexcept {
    const f32 angle = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (angle < 1e-7f) {
        return normalize(Quat{q.x, q.y, q.z, 1.f});
    }
    const f32 s = std::sin(angle) / angle;
    return {q.x * s, q.y * s, q.z * s, std::cos(angle)};
}

Quat squadControl(Quat prev, Quat cur, Quat next) noexcept {
    prev = alignHemisphere(cur, prev);
    next = alignHemisphere(cur, next);
    const Quat inv = conjugate(cur);
    const Quat l1 = quatLog(inv * next);
    const Quat l2 = quatLog(inv * prev);
    const Quat sum{-(l1.x + l2.x) * 0.25f, -(l1.y + l2.y) * 0.25f, -(l1.z + l2.z) * 0.25f, 0.f};
    return normalize(cur * quatExp(sum));
}

namespace {
// 반구 보정 없는 slerp (Squad 내부 — 제어점 사이 경로를 그대로 따른다)
Quat slerpNoFlip(Quat a, Quat b, f32 t) noexcept {
    const f32 c = std::clamp(dot(a, b), -1.f, 1.f);
    if (std::abs(c) > 0.9995f) {
        return normalize(Quat{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                              a.w + (b.w - a.w) * t});
    }
    const f32 th = std::acos(c);
    const f32 s = std::sin(th);
    const f32 wa = std::sin((1.f - t) * th) / s;
    const f32 wb = std::sin(t * th) / s;
    return {a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb};
}
} // namespace

Quat squad(Quat q0, Quat q1, Quat s0, Quat s1, f32 t) noexcept {
    q1 = alignHemisphere(q0, q1);
    s0 = alignHemisphere(q0, s0);
    s1 = alignHemisphere(q1, s1);
    const Quat a = slerpNoFlip(q0, q1, t);
    const Quat b = slerpNoFlip(s0, s1, t);
    return normalize(slerpNoFlip(a, alignHemisphere(a, b), 2.f * t * (1.f - t)));
}

void swingTwist(Quat q, Vec3 axis, Quat& swing, Quat& twist) noexcept {
    const Vec3 n = safeNormalize(axis, {0.f, 1.f, 0.f});
    const Vec3 v{q.x, q.y, q.z};
    const Vec3 p = n * dot(v, n);
    twist = Quat{p.x, p.y, p.z, q.w};
    const f32 len = length(twist);
    if (len < 1e-7f) {
        twist = Quat::identity();
    } else {
        twist = twist * (1.f / len);
    }
    swing = q * conjugate(twist);
}

namespace {
struct EulerAxes {
    int i, j, k;
    bool even;
};
EulerAxes axesOf(EulerOrder order) noexcept {
    switch (order) {
    case EulerOrder::XYZ: return {0, 1, 2, true};
    case EulerOrder::YZX: return {1, 2, 0, true};
    case EulerOrder::ZXY: return {2, 0, 1, true};
    case EulerOrder::XZY: return {0, 2, 1, false};
    case EulerOrder::YXZ: return {1, 0, 2, false};
    case EulerOrder::ZYX: return {2, 1, 0, false};
    }
    return {0, 1, 2, true};
}
Quat axisQuat(int axis, f32 angle) noexcept {
    const f32 s = std::sin(angle * 0.5f), c = std::cos(angle * 0.5f);
    return axis == 0 ? Quat{s, 0.f, 0.f, c} : (axis == 1 ? Quat{0.f, s, 0.f, c} : Quat{0.f, 0.f, s, c});
}
f32 component(Vec3 v, int i) noexcept {
    return i == 0 ? v.x : (i == 1 ? v.y : v.z);
}
} // namespace

Quat fromEuler(Vec3 angles, EulerOrder order) noexcept {
    const EulerAxes a = axesOf(order);
    const Quat q0 = axisQuat(a.i, component(angles, a.i));
    const Quat q1 = axisQuat(a.j, component(angles, a.j));
    const Quat q2 = axisQuat(a.k, component(angles, a.k));
    return normalize(q2 * (q1 * q0));
}

Vec3 toEuler(Quat q, EulerOrder order) noexcept {
    const EulerAxes ax = axesOf(order);
    const Mat3 m = Mat3::rotation(normalize(q));
    const f32 sign = ax.even ? 1.f : -1.f;
    // M = R_k(c) R_j(b) R_i(a)
    const f32 sb = std::clamp(-sign * m.at(ax.k, ax.i), -1.f, 1.f);
    f32 a = 0.f, b = std::asin(sb), c = 0.f;
    if (std::abs(sb) < 0.99999f) {
        a = std::atan2(sign * m.at(ax.k, ax.j), m.at(ax.k, ax.k));
        c = std::atan2(sign * m.at(ax.j, ax.i), m.at(ax.i, ax.i));
    } else {
        // 짐벌 잠금: c = 0 으로 두고 a 를 구한다
        a = std::atan2(-sign * m.at(ax.j, ax.k), m.at(ax.j, ax.j));
    }
    std::array<f32, 3> out{};
    out[static_cast<usize>(ax.i)] = a;
    out[static_cast<usize>(ax.j)] = b;
    out[static_cast<usize>(ax.k)] = c;
    return {out[0], out[1], out[2]};
}

} // namespace kinetoryta
