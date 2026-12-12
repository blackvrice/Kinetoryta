#pragma once
// 2D 골격 애니메이션 · 2D 메시 변형 (Skeletal 모듈). docs/2D.md
//
// 2D 골격은 별도 자료구조를 두지 않는다: Skeleton · Pose · AnimationClip 을 그대로 쓰고 XY 평면 (z = 0) 의
// Z 축 회전만 쓴다 (Spine · DragonBones 식 2D 뼈 애니메이션과 같은 모델). Transform2D 는 편의 변환이다.
// 2D IK 는 kinematics 모듈의 solveTwoBone · FABRIK · CCD 를 그대로 쓴다: 목표 · 극 벡터를 z = 0 평면에 두면 사슬이 평면에 남는다
// (극 벡터가 굽힘 방향을 정한다 — examples/05_skeleton_2d.cpp).
// 2D 메시 변형: 정점 (Vec2) 을 스키닝 팔레트로 선형 혼합한다 (가변 영향 · 4 영향).
//
// 스레드 안전: 순수 함수.

#include <span>

#include <kinetoryta/pose/Pose.hpp>
#include <kinetoryta/skinning/Skinning.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct Transform2D {
    Vec2 position{};
    f32 rotation = 0.f; // 라디안, 반시계
    Vec2 scale{1.f, 1.f};
    friend constexpr bool operator==(const Transform2D&, const Transform2D&) noexcept = default;
};

[[nodiscard]] Transform toTransform3D(const Transform2D& t) noexcept;
// Z 축 이외의 회전 · Z 이동은 버린다
[[nodiscard]] Transform2D toTransform2D(const Transform& t) noexcept;
[[nodiscard]] Transform2D combine2D(const Transform2D& parent, const Transform2D& local) noexcept;
[[nodiscard]] Vec2 transformPoint2D(const Transform2D& t, Vec2 p) noexcept;

// 2D 정점 변형 (4 영향 LBS). palette = computeSkinningPalette 결과
void deformMesh2D(std::span<const Vec2> vertices, const SkinInfluences4& influences, std::span<const Mat4> palette,
                  std::span<Vec2> out) noexcept;
void deformMesh2D(std::span<const Vec2> vertices, const SkinInfluencesVar& influences, std::span<const Mat4> palette,
                  std::span<Vec2> out) noexcept;

} // namespace kinetoryta
