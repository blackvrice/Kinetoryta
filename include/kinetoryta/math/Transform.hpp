#pragma once
// 변환 (Math 모듈): Translation · Rotation · Scale. 애니메이션 포즈의 기본 단위.
//
// 결합 규칙: world = parent * local   →   p_world = parent.apply(local.apply(p))
//   t = parent.t + parent.r ⋅ (parent.s ⊙ local.t),  r = parent.r * local.r,  s = parent.s ⊙ local.s
// 부모의 비균일 크기 + 자식 회전 조합은 전단을 만든다 — TRS 로 정확히 표현되지 않는다 (위 식은 "TRS 상속" 근사,
// glTF · 대부분의 런타임과 같은 방식). 정확한 전단이 필요하면 Mat4 계층 (toMat4 · combine(Mat4)) 을 쓴다.
// 스레드 안전: 값 타입.
//
//   Transform world = combine(parentWorld, local);
//   Vec3 p = transformPoint(world, {0, 1, 0});
//   Transform local2 = relative(parentWorld, world);   // == local (전단이 없을 때)

#include <kinetoryta/math/Matrix.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct Transform {
    Vec3 translation{};
    Quat rotation{};
    Vec3 scale{1.f, 1.f, 1.f};

    friend constexpr bool operator==(const Transform&, const Transform&) noexcept = default;
    [[nodiscard]] static constexpr Transform identity() noexcept { return {}; }
    [[nodiscard]] static constexpr Transform fromTranslation(Vec3 t) noexcept { return {t, {}, {1.f, 1.f, 1.f}}; }
    [[nodiscard]] static constexpr Transform fromRotation(Quat r) noexcept { return {{}, r, {1.f, 1.f, 1.f}}; }
};

[[nodiscard]] Transform combine(const Transform& parent, const Transform& local) noexcept;
// 역변환. 균일 크기에서 정확하다 (비균일 크기 + 회전이면 근사)
[[nodiscard]] Transform inverse(const Transform& t) noexcept;
// parent 공간에서 본 world (= inverse(parent) * world)
[[nodiscard]] Transform relative(const Transform& parent, const Transform& world) noexcept;
[[nodiscard]] Vec3 transformPoint(const Transform& t, Vec3 p) noexcept;
[[nodiscard]] Vec3 transformVector(const Transform& t, Vec3 v) noexcept; // 크기 · 회전만
[[nodiscard]] Mat4 toMat4(const Transform& t) noexcept;
// 아핀 행렬 → Transform. 전단이 있으면 근사 (decomposeTrs)
[[nodiscard]] Transform fromMat4(const Mat4& m) noexcept;
// 보간: 이동 · 크기는 선형, 회전은 nlerp (최단 경로)
[[nodiscard]] Transform lerp(const Transform& a, const Transform& b, f32 t) noexcept;
[[nodiscard]] bool approxEqual(const Transform& a, const Transform& b, f32 tol = 1e-4f) noexcept;
[[nodiscard]] bool isFinite(const Transform& t) noexcept;

// 계층 전파 (부모-자식): parents[i] < i 를 전제한다 (부모가 먼저). kInvalidIndex = 뿌리.
// world[i] = world[parent] * local[i]
void propagateTransforms(const Transform* local, const u32* parents, usize count, Transform* world) noexcept;
void propagateMatrices(const Mat4* local, const u32* parents, usize count, Mat4* world) noexcept;

} // namespace kinetoryta
