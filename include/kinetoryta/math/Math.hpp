#pragma once
// 애니메이션 수학 (Math 모듈) — 벡터 · 쿼터니언. docs/MATH_CONVENTIONS.md
//
// Vec2 · Vec3 · Vec4 · Quat · Mat4 는 Axiontela Math 의 타입을 그대로 쓴다 (중복 구현 없음 — Dynamoryta 와 같은
// 방식). 여기서는 애니메이션에 필요한 연산만 더한다. 나중에 공용 Math SDK 가 생기면 이 파일의 별칭만 바꾼다.
//
// 규약 (요약)
//   좌표계   오른손, +Y 위, -Z 앞, +X 오른쪽 (glTF 와 같다). 단위: 거리 = 미터 (응용 단위여도 일관되면 된다), 시간 = 초,
//            각도 = 라디안.
//   회전     양의 각 = 축의 + 방향에서 원점을 볼 때 반시계 (오른손 법칙).
//   쿼터니언 (x, y, z, w), 해밀턴 곱. a * b 는 b 를 먼저, a 를 나중에 적용한다. 회전 연산은 단위 쿼터니언을 전제한다.
//   행렬     열 우선 저장 (columns[c]), 열 벡터 (v' = M v). 부모 * 자식 = 월드.
//
// 스레드 안전: 값 타입 · 순수 함수.

#include <algorithm>
#include <cmath>
#include <limits>

#include <axiontela/math/Mat4.hpp>
#include <axiontela/math/MathUtil.hpp>
#include <axiontela/math/Quat.hpp>
#include <axiontela/math/Vec2.hpp>
#include <axiontela/math/Vec3.hpp>

#include <kinetoryta/core/Types.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

using axiontela::Mat4;
using axiontela::Quat;
using axiontela::Vec2;
using axiontela::Vec3;
using axiontela::Vec4;

using axiontela::approxEqual;
using axiontela::conjugate;
using axiontela::cross;
using axiontela::degrees;
using axiontela::determinant;
using axiontela::dot;
using axiontela::inverse;
using axiontela::length;
using axiontela::lengthSquared;
using axiontela::lerp;
using axiontela::normalize;
using axiontela::radians;
using axiontela::rotate;
using axiontela::slerp; // 최단 경로 slerp (cos > 0.9995 이면 nlerp)
using axiontela::smoothstep;
using axiontela::transformPoint;
using axiontela::transformVector;
using axiontela::transpose;

inline constexpr f32 kPi = axiontela::kPi;
inline constexpr f32 kTwoPi = axiontela::kTwoPi;
inline constexpr f32 kHalfPi = kPi * 0.5f;
inline constexpr f32 kEpsilon = 1e-6f;

// ---- 스칼라 ----------------------------------------------------------------------------------------------------
[[nodiscard]] constexpr f32 lerpf(f32 a, f32 b, f32 t) noexcept {
    return a + (b - a) * t;
}
[[nodiscard]] constexpr f64 lerpd(f64 a, f64 b, f64 t) noexcept {
    return a + (b - a) * t;
}
[[nodiscard]] constexpr f32 clamp01(f32 v) noexcept {
    return v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
}
[[nodiscard]] inline bool isFinite(f32 v) noexcept {
    return std::isfinite(v);
}
// 각도를 (-π, π] 로
[[nodiscard]] f32 wrapAngle(f32 radians) noexcept;

// ---- Vec2 (Axiontela 는 멤버 함수만 제공) ------------------------------------------------------------------------
[[nodiscard]] constexpr f32 dot(Vec2 a, Vec2 b) noexcept {
    return a.x * b.x + a.y * b.y;
}
[[nodiscard]] constexpr f32 cross(Vec2 a, Vec2 b) noexcept { // 2D 외적 (z 성분)
    return a.x * b.y - a.y * b.x;
}
[[nodiscard]] inline f32 length(Vec2 v) noexcept {
    return std::sqrt(dot(v, v));
}
[[nodiscard]] inline Vec2 normalize(Vec2 v) noexcept {
    const f32 l = length(v);
    return l > 0.f ? v / l : Vec2{};
}
[[nodiscard]] constexpr Vec2 lerp(Vec2 a, Vec2 b, f32 t) noexcept {
    return a + (b - a) * t;
}
[[nodiscard]] inline Vec2 rotate(Vec2 v, f32 angle) noexcept {
    const f32 c = std::cos(angle), s = std::sin(angle);
    return {c * v.x - s * v.y, s * v.x + c * v.y};
}

// ---- Vec3 ------------------------------------------------------------------------------------------------------
[[nodiscard]] constexpr Vec3 mul(Vec3 a, Vec3 b) noexcept { // 성분별 곱
    return {a.x * b.x, a.y * b.y, a.z * b.z};
}
[[nodiscard]] constexpr Vec3 div(Vec3 a, Vec3 b) noexcept {
    return {a.x / b.x, a.y / b.y, a.z / b.z};
}
[[nodiscard]] constexpr Vec3 minv(Vec3 a, Vec3 b) noexcept {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}
[[nodiscard]] constexpr Vec3 maxv(Vec3 a, Vec3 b) noexcept {
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}
[[nodiscard]] inline Vec3 absv(Vec3 a) noexcept {
    return {std::abs(a.x), std::abs(a.y), std::abs(a.z)};
}
[[nodiscard]] inline f32 distance(Vec3 a, Vec3 b) noexcept {
    return length(a - b);
}
[[nodiscard]] inline bool isFinite(Vec3 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
[[nodiscard]] inline bool approxEqual(Vec3 a, Vec3 b, f32 tol = 1e-5f) noexcept {
    return std::abs(a.x - b.x) <= tol && std::abs(a.y - b.y) <= tol && std::abs(a.z - b.z) <= tol;
}
// 길이가 eps 이하이면 fallback
[[nodiscard]] inline Vec3 safeNormalize(Vec3 v, Vec3 fallback, f32 eps = 1e-8f) noexcept {
    const f32 l = length(v);
    return l > eps ? v / l : fallback;
}
// v 에 수직인 단위 벡터 하나
[[nodiscard]] Vec3 anyPerpendicular(Vec3 v) noexcept;

[[nodiscard]] inline bool approxEqual(Vec4 a, Vec4 b, f32 tol = 1e-5f) noexcept {
    return std::abs(a.x - b.x) <= tol && std::abs(a.y - b.y) <= tol && std::abs(a.z - b.z) <= tol &&
           std::abs(a.w - b.w) <= tol;
}

// ---- Quat ------------------------------------------------------------------------------------------------------
[[nodiscard]] constexpr Quat operator*(Quat q, f32 s) noexcept {
    return {q.x * s, q.y * s, q.z * s, q.w * s};
}
[[nodiscard]] constexpr Quat add(Quat a, Quat b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
}
[[nodiscard]] constexpr Quat negate(Quat q) noexcept {
    return {-q.x, -q.y, -q.z, -q.w};
}
[[nodiscard]] inline f32 length(Quat q) noexcept {
    return std::sqrt(dot(q, q));
}
// 역원 (단위가 아니어도). 길이 0 이면 단위 쿼터니언
[[nodiscard]] Quat inverse(Quat q) noexcept;
[[nodiscard]] inline bool isNormalized(Quat q, f32 tol = 1e-3f) noexcept {
    return std::abs(dot(q, q) - 1.f) <= tol;
}
[[nodiscard]] inline bool isFinite(Quat q) noexcept {
    return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w);
}
// q 와 −q 는 같은 회전이다. 보간 · 혼합 전에 ref 와 같은 반구 (dot ≥ 0) 로 맞춘다.
[[nodiscard]] constexpr Quat alignHemisphere(Quat ref, Quat q) noexcept {
    return dot(ref, q) < 0.f ? negate(q) : q;
}
// 같은 회전인지 (부호 무시)
[[nodiscard]] bool sameRotation(Quat a, Quat b, f32 tolRadians = 1e-3f) noexcept;
// 두 회전 사이의 각 (라디안, [0, π])
[[nodiscard]] f32 angleBetween(Quat a, Quat b) noexcept;
// 정규화 선형 보간 (최단 경로)
[[nodiscard]] Quat nlerp(Quat a, Quat b, f32 t) noexcept;
[[nodiscard]] Quat fromAxisAngle(Vec3 axis, f32 angle) noexcept; // axis 는 정규화되지 않아도 된다
struct AxisAngle {
    Vec3 axis{0.f, 1.f, 0.f};
    f32 angle = 0.f; // [0, π]
};
[[nodiscard]] AxisAngle toAxisAngle(Quat q) noexcept;
// from 방향을 to 방향으로 돌리는 최소 회전 (정규화되지 않아도 된다). 반대 방향이면 수직축 180°
[[nodiscard]] Quat fromToRotation(Vec3 from, Vec3 to) noexcept;
// -Z 가 forward, +Y 가 up 에 가깝게 되는 회전 (오른손). forward 와 up 이 평행이면 다른 up 을 고른다
[[nodiscard]] Quat lookRotation(Vec3 forward, Vec3 up = {0.f, 1.f, 0.f}) noexcept;
// 쿼터니언 로그 · 지수 (단위 쿼터니언 ↔ 순허수)
[[nodiscard]] Quat quatLog(Quat q) noexcept;
[[nodiscard]] Quat quatExp(Quat q) noexcept;
// Squad (구면 3차 보간). s0 · s1 은 squadControl 로 만든 제어점
[[nodiscard]] Quat squad(Quat q0, Quat q1, Quat s0, Quat s1, f32 t) noexcept;
[[nodiscard]] Quat squadControl(Quat prev, Quat cur, Quat next) noexcept;
// 비틀림 분해: q = swing * twist, twist 는 axis 둘레 회전
void swingTwist(Quat q, Vec3 axis, Quat& swing, Quat& twist) noexcept;

// ---- 오일러 각 ---------------------------------------------------------------------------------------------------
// 순서 XYZ = X 를 먼저, 그다음 Y, 마지막 Z 를 고정 축 기준으로 적용 (q = qz * qy * qx). 각도는 라디안.
enum class EulerOrder : u8 { XYZ, XZY, YXZ, YZX, ZXY, ZYX };
[[nodiscard]] Quat fromEuler(Vec3 anglesXYZ, EulerOrder order = EulerOrder::XYZ) noexcept;
// 가운데 축이 ±90° 이면 (짐벌 잠금) 마지막 축 각을 0 으로 두고 첫 축에 몰아 준다
[[nodiscard]] Vec3 toEuler(Quat q, EulerOrder order = EulerOrder::XYZ) noexcept;

} // namespace kinetoryta
