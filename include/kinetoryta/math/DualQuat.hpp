#pragma once
// 이중 쿼터니언 (Math 모듈) — 강체 변환 (회전 + 이동) 의 혼합. Dual Quaternion Skinning 에서 쓴다.
// 크기 (scale) 는 표현하지 못한다: 비균일 · 음수 크기는 skinning 모듈이 감지해 선형 혼합으로 대체한다 (Skinning.hpp).
// 스레드 안전: 값 타입.

#include <kinetoryta/math/Transform.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct DualQuat {
    Quat real{};                   // 회전
    Quat dual{0.f, 0.f, 0.f, 0.f}; // 0.5 * t * real

    [[nodiscard]] static DualQuat fromRigid(Quat rotation, Vec3 translation) noexcept;
    [[nodiscard]] static DualQuat fromMat4(const Mat4& rigid) noexcept; // 크기 무시 (회전 직교화)
};

[[nodiscard]] Vec3 translationOf(const DualQuat& dq) noexcept;
[[nodiscard]] DualQuat normalize(const DualQuat& dq) noexcept;
[[nodiscard]] DualQuat operator*(const DualQuat& a, const DualQuat& b) noexcept;
[[nodiscard]] Vec3 transformPoint(const DualQuat& dq, Vec3 p) noexcept;  // 정규화된 dq
[[nodiscard]] Vec3 transformVector(const DualQuat& dq, Vec3 v) noexcept; // 회전만

} // namespace kinetoryta
