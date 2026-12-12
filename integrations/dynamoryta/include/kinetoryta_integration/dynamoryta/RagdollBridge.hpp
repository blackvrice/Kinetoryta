#pragma once
// Kinetoryta ↔ Dynamoryta 어댑터 — Ragdoll · Physical Animation 을 위한 자세 ↔ 강체 사상.
//
// 책임 분리: 물리 시뮬레이션 (적분 · 충돌 · 관절) 은 Dynamoryta (또는 응용의 물리 엔진) 가 한다. Kinetoryta 는
//   - 골격에서 강체 정의 (Dynamoryta CapsuleShape · 질량) 를 만들고 (buildRagdoll)
//   - 애니메이션 자세 → 강체 목표 변환 (poseToBodies: 운동학 강체 동기화 · Ragdoll 시작 자세)
//   - 강체 변환 → 자세 (bodiesToPose: Ragdoll 결과를 포즈로)
//   - 애니메이션 ↔ 물리 전이 가중치 (PhysicsBlendController: Animation→Physics, Physics→Animation 회복)
// 만 제공한다. Dynamoryta 0.1 은 3D 시뮬레이션 월드 (PhysicsWorld3D) 를 아직 공개하지 않는다 (docs/API.md 참고 —
// "v0.2 이후") — 강체 생성 · 관절 · 단계 진행은 그 API 가 나오면 이 어댑터에 붙인다 (docs/INTEGRATION.md 요구사항).
//
// 좌표: 두 SDK 모두 Axiontela Vec3 · Quat (오른손, +Y 위, 미터). Dynamoryta Transform3 에는 스케일이 없다 —
// 균일하지 않은 · 음수 스케일 뼈는 강체로 옮길 수 없다 (toTransform3 가 알린다).
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <kinetoryta/pose/Pose.hpp>
#include <kinetoryta/skeleton/Skeleton.hpp>

#include <dynamoryta/physics.hpp>

namespace kinetoryta::integration::dynamoryta {

// ---- 변환 ------------------------------------------------------------------------------------------------------
[[nodiscard]] ::dynamoryta::Transform3 toTransform3(const Transform& t, bool* scaleDropped = nullptr) noexcept;
[[nodiscard]] Transform fromTransform3(const ::dynamoryta::Transform3& t) noexcept;

// ---- Ragdoll 정의 ------------------------------------------------------------------------------------------------
struct RagdollBody {
    BoneIndex bone = kInvalidIndex;
    ::dynamoryta::ShapeRef3D shape;         // 캡슐 (로컬 Y 축)
    Transform bodyFromBone;                 // 강체 프레임 = 뼈 모델 변환 * boneToBody (뼈 로컬 공간의 캡슐 중심 · 방향)
    ::dynamoryta::MassProperties3D mass;
    BoneIndex parentBody = kInvalidIndex;   // 가장 가까운 조상 강체 (관절 생성용)
};

struct RagdollSettings {
    std::vector<std::string> bones;  // 강체를 만들 뼈 (비우면 자식이 있는 모든 뼈, 뿌리 제외)
    f32 radiusRatio = 0.2f;          // 캡슐 반지름 = 뼈 길이 × 비율
    f32 minRadius = 0.02f;           // 미터
    f32 density = 985.f;             // kg/m³ (사람 몸 평균)
};

struct RagdollDefinition {
    std::vector<RagdollBody> bodies;
    std::vector<i32> bodyOfBone;     // 뼈 → 강체 번호 (-1 = 없음)
    [[nodiscard]] f32 totalMass() const noexcept;
};

[[nodiscard]] Result<RagdollDefinition> buildRagdoll(const Skeleton& skeleton, const RagdollSettings& settings = {});

// ---- 자세 ↔ 강체 ----------------------------------------------------------------------------------------------------
// 애니메이션 자세 → 강체 월드 변환 (bodies.size() 개). worldFromModel = 캐릭터의 월드 변환
void poseToBodies(const RagdollDefinition& ragdoll, const Skeleton& skeleton, const Pose& pose,
                  const Transform& worldFromModel, std::span<::dynamoryta::Transform3> outBodies,
                  std::vector<Transform>& scratchModel);
// 강체 월드 변환 → 자세. 강체가 있는 뼈는 강체를 따르고, 없는 뼈는 부모를 따라 로컬 자세를 유지한다.
// 강체 뼈의 스케일 · 이동 길이는 inOut 의 것을 지킨다 (회전 · 위치만 물리에서)
void bodiesToPose(const RagdollDefinition& ragdoll, const Skeleton& skeleton,
                  std::span<const ::dynamoryta::Transform3> bodies, const Transform& worldFromModel, Pose& inOut,
                  std::vector<Transform>& scratchModel);

// ---- 애니메이션 ↔ 물리 전이 ---------------------------------------------------------------------------------------
// weight 0 = 순수 애니메이션, 1 = 순수 물리. 뼈 마스크로 부분 물리 (예: 맞은 팔만)
class PhysicsBlendController {
public:
    void toPhysics(f32 duration) noexcept { m_target = 1.f; m_rate = duration > 0.f ? 1.f / duration : 1e9f; }
    void toAnimation(f32 duration) noexcept { m_target = 0.f; m_rate = duration > 0.f ? 1.f / duration : 1e9f; }
    void update(f32 dt) noexcept;
    [[nodiscard]] f32 weight() const noexcept { return m_weight; }
    [[nodiscard]] bool transitioning() const noexcept { return m_weight != m_target; }
    // animated 와 physics 를 섞어 out 에 (mask 가 있으면 마스크 무게 × weight)
    void blend(const Pose& animated, const Pose& physics, Pose& out, const BoneMask* mask = nullptr) const;

private:
    f32 m_weight = 0.f;
    f32 m_target = 0.f;
    f32 m_rate = 0.f;
};

} // namespace kinetoryta::integration::dynamoryta
