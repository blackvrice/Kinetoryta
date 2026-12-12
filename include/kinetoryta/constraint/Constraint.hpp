#pragma once
// 애니메이션 제약 조건 (Constraint 모듈). docs/KINEMATICS.md 4장
//
// 제약은 모델 공간에서 "제약된 뼈" 의 원하는 변환을 계산하고, 가중치로 현재 값과 섞은 뒤 로컬로 되돌린다.
// 다중 대상 (Multi-Target): 대상마다 가중치 → 정규화한 가중 평균 (위치 선형, 회전 nlerp 누적).
//
// 평가 순서 (ConstraintStack::compile)
//   - 제약 A 의 대상 뼈가 제약 B 로 움직이거나 B 의 자손이면 B 를 먼저 평가한다 (위상 정렬)
//   - 제약된 뼈가 조상 · 자손 관계면 조상 쪽 제약을 먼저 평가한다
//   - 대상 뼈가 제약된 뼈 자신이거나 그 자손이면 순환 (자기 자신을 움직이는 대상) → 오류
//   - 정렬할 수 없는 순환 의존 → 오류 (ValidationFailed). 같은 단계는 추가한 순서
// 평가할 때마다 제약된 뼈의 모델 변환 (과 그 자손) 을 갱신하므로 뒤 제약은 앞 제약의 결과를 본다.
//
// 스레드 안전: 컴파일된 스택은 불변 — evaluate 는 scratch 를 받는다. 서로 다른 Pose 에 병렬로 불러도 된다.

#include <span>
#include <vector>

#include <kinetoryta/kinematics/Ik.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

enum class ConstraintType : u8 {
    LookAt,        // aimAxis 를 대상 쪽으로, upAxis 를 worldUp 쪽으로
    Aim,           // aimAxis 만 대상 쪽으로 (최소 회전)
    Parent,        // 대상 변환 × 오프셋 (위치 · 회전 · 크기)
    Position,      // 대상 위치 (+ 오프셋)
    Rotation,      // 대상 회전 (× 오프셋)
    Scale,         // 대상 크기
    Distance,      // 대상과의 거리를 [minDistance, maxDistance] 로 (부모 기준 이동을 조정)
    JointLimit,    // 로컬 회전 제한 (대상 없음)
    CopyTransform, // 대상 모델 변환 복사 (축 마스크)
    CopyRotation,
    CopyPosition,
};
[[nodiscard]] const char* constraintTypeName(ConstraintType t) noexcept;

struct ConstraintTarget {
    BoneIndex bone = kInvalidIndex; // kInvalidIndex 면 fixed 를 쓴다 (모델 공간 고정 대상 · 외부 오브젝트)
    Transform fixed{};
    f32 weight = 1.f;
};

struct ConstraintDef {
    ConstraintType type = ConstraintType::Aim;
    BoneIndex bone = kInvalidIndex; // 제약된 뼈
    std::vector<ConstraintTarget> targets;
    f32 weight = 1.f;
    Vec3 aimAxis{0, 0, -1};  // 뼈 로컬 (기본 -Z = 앞)
    Vec3 upAxis{0, 1, 0};    // 뼈 로컬
    Vec3 worldUp{0, 1, 0};   // 모델 공간
    Transform offset{};      // Parent · Position · Rotation: 대상 기준 오프셋
    Vec3 axisMask{1, 1, 1};  // Copy*: 성분 마스크 (0 = 복사 안 함)
    f32 minDistance = 0.f;
    f32 maxDistance = 1e30f;
    JointLimit limit{};
};

class ConstraintStack {
public:
    u32 add(ConstraintDef def);
    [[nodiscard]] std::span<const ConstraintDef> constraints() const noexcept { return m_defs; }
    // 검증 + 평가 순서 결정
    [[nodiscard]] Status compile(const Skeleton& skeleton);
    [[nodiscard]] std::span<const u32> order() const noexcept { return m_order; }
    [[nodiscard]] bool compiled() const noexcept { return m_compiled; }

    struct Scratch {
        std::vector<Transform> model;
    };
    // weightScale: 전체 배율 (LOD 의 "제약 생략" = 0)
    void evaluate(const Skeleton& skeleton, Pose& pose, Scratch& scratch, f32 weightScale = 1.f) const;

private:
    std::vector<ConstraintDef> m_defs;
    std::vector<u32> m_order;
    bool m_compiled = false;
};

// 단일 제약 평가 (모델 변환이 이미 계산되어 있어야 한다 — model 은 갱신된다)
void applyConstraint(const Skeleton& s, const ConstraintDef& c, Pose& pose, std::span<Transform> model,
                     f32 weightScale = 1.f) noexcept;

} // namespace kinetoryta
