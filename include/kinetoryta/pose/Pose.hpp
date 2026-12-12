#pragma once
// 자세 (Pose 모듈). docs/SKELETAL.md
//
// Pose = 뼈마다 로컬 변환. 저장은 채널별 연속 배열 (Structure of Arrays): translations[] · rotations[] · scales[] —
// 혼합 · 압축 해제가 SIMD 로 한 번에 지나간다. 한 Pose 는 한 골격의 뼈 수와 같아야 한다.
//
// 평가 단계는 서로 분리된다 (docs/SKELETAL.md 3장):
//   1) 샘플링 · 혼합 · IK        → 로컬 Pose
//   2) 계층 변환                 → 모델 공간 행렬 (computeModelMatrices)
//   3) 스키닝 행렬               → skinning/Skinning.hpp (모델 행렬 × inverse bind)
//
// 스레드 안전: 값 타입. 서로 다른 Pose 는 동시에 써도 된다.
//
//   Pose pose(*skeleton);                       // rest pose 로 채운다
//   std::vector<Mat4> model(skeleton->boneCount());
//   computeModelMatrices(*skeleton, pose, model);

#include <span>
#include <string_view>
#include <vector>

#include <kinetoryta/skeleton/Skeleton.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

class Pose {
public:
    Pose() = default;
    explicit Pose(const Skeleton& skeleton) { setRest(skeleton); }
    explicit Pose(u32 boneCount) { resize(boneCount); }

    void resize(u32 boneCount); // 새 칸은 단위 변환
    void setRest(const Skeleton& skeleton);
    void setIdentity() noexcept;
    [[nodiscard]] u32 boneCount() const noexcept { return static_cast<u32>(m_rotations.size()); }

    [[nodiscard]] Transform local(BoneIndex i) const noexcept { return {m_translations[i], m_rotations[i], m_scales[i]}; }
    void setLocal(BoneIndex i, const Transform& t) noexcept {
        m_translations[i] = t.translation;
        m_rotations[i] = t.rotation;
        m_scales[i] = t.scale;
    }

    [[nodiscard]] std::span<Vec3> translations() noexcept { return m_translations; }
    [[nodiscard]] std::span<Quat> rotations() noexcept { return m_rotations; }
    [[nodiscard]] std::span<Vec3> scales() noexcept { return m_scales; }
    [[nodiscard]] std::span<const Vec3> translations() const noexcept { return m_translations; }
    [[nodiscard]] std::span<const Quat> rotations() const noexcept { return m_rotations; }
    [[nodiscard]] std::span<const Vec3> scales() const noexcept { return m_scales; }

    // f32 배열 보기 (SIMD 커널용)
    [[nodiscard]] f32* translationFloats() noexcept { return &m_translations.data()->x; }
    [[nodiscard]] f32* rotationFloats() noexcept { return &m_rotations.data()->x; }
    [[nodiscard]] f32* scaleFloats() noexcept { return &m_scales.data()->x; }
    [[nodiscard]] const f32* translationFloats() const noexcept { return &m_translations.data()->x; }
    [[nodiscard]] const f32* rotationFloats() const noexcept { return &m_rotations.data()->x; }
    [[nodiscard]] const f32* scaleFloats() const noexcept { return &m_scales.data()->x; }

    void copyFrom(const Pose& o);
    [[nodiscard]] usize memoryBytes() const noexcept {
        return m_translations.capacity() * sizeof(Vec3) + m_rotations.capacity() * sizeof(Quat) +
               m_scales.capacity() * sizeof(Vec3);
    }

private:
    std::vector<Vec3> m_translations;
    std::vector<Quat> m_rotations;
    std::vector<Vec3> m_scales;
};

static_assert(sizeof(Vec3) == 3 * sizeof(f32) && sizeof(Quat) == 4 * sizeof(f32), "pose channels must be packed");

// 뼈마다 가중치 [0, 1] — 부분 몸체 혼합 (상체 · 하체), 뼈 LOD
class BoneMask {
public:
    BoneMask() = default;
    BoneMask(u32 boneCount, f32 weight) : m_weights(boneCount, weight) {}

    // bone 과 그 모든 자손에 weight (나머지 0)
    [[nodiscard]] static BoneMask fromBranch(const Skeleton& s, BoneIndex bone, f32 weight = 1.f);
    [[nodiscard]] static BoneMask fromBranch(const Skeleton& s, std::string_view bone, f32 weight = 1.f);
    // 깊이 ≤ maxDepth 인 뼈만 1 (뼈 LOD)
    [[nodiscard]] static BoneMask fromDepth(const Skeleton& s, u32 maxDepth);

    void setBranch(const Skeleton& s, BoneIndex bone, f32 weight); // 기존 값을 덮는다
    void set(BoneIndex i, f32 w) noexcept { m_weights[i] = w; }
    [[nodiscard]] f32 operator[](BoneIndex i) const noexcept { return m_weights[i]; }
    [[nodiscard]] u32 boneCount() const noexcept { return static_cast<u32>(m_weights.size()); }
    [[nodiscard]] std::span<const f32> weights() const noexcept { return m_weights; }
    [[nodiscard]] bool empty() const noexcept { return m_weights.empty(); }
    // 반전 (1 - w)
    [[nodiscard]] BoneMask inverted() const;

private:
    std::vector<f32> m_weights;
};

// 로컬 Pose → 모델 공간 행렬 (부모 * 자식, 위상 순서 한 번 순회)
void computeModelMatrices(const Skeleton& s, const Pose& pose, std::span<Mat4> out) noexcept;
// 로컬 Pose → 모델 공간 Transform (TRS 상속 — 전단 없음 근사, IK · 제약 계산용)
void computeModelTransforms(const Skeleton& s, const Pose& pose, std::span<Transform> out) noexcept;
// 모델 공간 Transform 하나 (뿌리까지 올라가며)
[[nodiscard]] Transform modelTransformOf(const Skeleton& s, const Pose& pose, BoneIndex bone) noexcept;
// 모델 공간 Transform → 로컬 (부모의 모델 변환 기준)
void modelToLocal(const Skeleton& s, std::span<const Transform> model, Pose& out) noexcept;
// 소켓의 모델 공간 변환
[[nodiscard]] Transform socketTransform(const Skeleton& s, std::span<const Transform> model, const Socket& socket) noexcept;

} // namespace kinetoryta
