#pragma once
// 리타깃팅 (Retargeting 모듈) — 서로 다른 골격 사이에서 애니메이션 재사용. docs/SKELETAL.md 10장
//
// 자동으로 완벽히 바꿀 수 있다고 가정하지 않는다. 사상 (RetargetMap) 은
//   (1) 이름 일치 (정규화: 대소문자 · 구분자 · 흔한 접두사 제거) + 사람형 별칭 표 (byName)
//   (2) 수동 사상 · 수동 회전 보정 (map · setRotationOffset)
// 으로 만들고, 결과는 RetargetReport 로 확인한다 (사상되지 않은 뼈 · 길이 비율).
//
// 회전 (모델 공간 차이 전달)
//   Δ = Rsrc_model(t) ⋅ Rsrc_ref⁻¹            소스 뼈가 기준 자세에서 얼마나 돌았나 (모델 공간)
//   Rdst_model(t) = Δ ⋅ Rdst_ref ⋅ offset    같은 차이를 대상 기준 자세에 적용 (+ 수동 보정)
//   로컬 = 부모 모델 회전⁻¹ ⋅ Rdst_model
// 기준 자세 (reference): 기본 = 각 골격의 rest pose. 두 rest pose 가 같은 모양 (둘 다 T 자세 등) 이 아니면
// setSourceReference / setTargetReference 로 맞춘 자세를 넣는다 (Rest Pose Correction).
// 이동: 기본은 대상의 rest 이동 유지 (뼈 길이 보정). 루트 · 골반 (translationBone) 은 높이 비율로 크기 보정한 소스 이동.
// TranslationMode::Animation 으로 뼈마다 소스 이동을 그대로 복사할 수 있다.
//
// 스레드 안전: Retargeter 는 만든 뒤 불변 — retarget() 은 const 이며 scratch 를 인자로 받는다.

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <kinetoryta/clip/AnimationClip.hpp>
#include <kinetoryta/skeletal/RootMotion.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// "mixamorig:LeftArm" → "leftarm", "Left_Arm" → "leftarm"
[[nodiscard]] std::string normalizeBoneName(std::string_view name);

// 사람형 표준 뼈 이름과 흔한 별칭 (가져오기 도구 · Mixamo · 일반 DCC 관례). { 표준, 별칭... }
struct HumanoidBone {
    std::string_view canonical;
    std::span<const std::string_view> aliases;
};
[[nodiscard]] std::span<const HumanoidBone> humanoidBones() noexcept;

enum class TranslationMode : u8 { Skeleton, Animation, AnimationScaled };

class RetargetMap {
public:
    // 이름 (정규화 + 사람형 별칭) 으로 자동 사상
    [[nodiscard]] static RetargetMap byName(const Skeleton& source, const Skeleton& target, bool useHumanoidAliases = true);

    void map(BoneIndex source, BoneIndex target); // 수동 (기존 사상을 덮는다)
    void unmap(BoneIndex target);
    void setRotationOffset(BoneIndex target, Quat offset);
    void setTranslationMode(BoneIndex target, TranslationMode mode);
    // 이동을 크기 보정해 옮길 뼈 (보통 골반). 기본: 사상된 뼈 중 가장 얕은 것
    void setTranslationBone(BoneIndex target) { m_translationBone = target; }

    [[nodiscard]] BoneIndex sourceOf(BoneIndex target) const noexcept {
        return target < m_sourceOf.size() ? m_sourceOf[target] : kInvalidIndex;
    }
    [[nodiscard]] u32 mappedCount() const noexcept;
    [[nodiscard]] Quat rotationOffset(BoneIndex target) const noexcept {
        return target < m_offsets.size() ? m_offsets[target] : Quat{};
    }
    [[nodiscard]] TranslationMode translationMode(BoneIndex target) const noexcept {
        return target < m_modes.size() ? m_modes[target] : TranslationMode::Skeleton;
    }
    [[nodiscard]] BoneIndex translationBone() const noexcept { return m_translationBone; }
    [[nodiscard]] std::span<const BoneIndex> sourceOfTarget() const noexcept { return m_sourceOf; }

private:
    friend class Retargeter;
    std::vector<BoneIndex> m_sourceOf;  // 대상 뼈 → 소스 뼈
    std::vector<Quat> m_offsets;
    std::vector<TranslationMode> m_modes;
    BoneIndex m_translationBone = kInvalidIndex;
};

struct RetargetReport {
    u32 mappedBones = 0;
    std::vector<BoneIndex> unmappedTargetBones;
    f32 translationScale = 1.f; // 대상 / 소스 골반 높이
};

class Retargeter {
public:
    [[nodiscard]] static Result<Retargeter> create(std::shared_ptr<const Skeleton> source,
                                                   std::shared_ptr<const Skeleton> target, RetargetMap map);
    // 기준 자세 보정 (로컬 포즈). 다시 계산한다
    Status setSourceReference(const Pose& pose);
    Status setTargetReference(const Pose& pose);
    // 이동 크기 보정 비율을 직접 정한다 (기본: 골반 높이 비율)
    void setTranslationScale(f32 s) noexcept { m_scale = s; }
    [[nodiscard]] f32 translationScale() const noexcept { return m_scale; }

    // src (소스 골격 로컬 포즈) → dst (대상 골격 로컬 포즈). scratch 는 호출자 소유 (재사용)
    struct Scratch {
        std::vector<Quat> srcModel;
        std::vector<Quat> dstModel;
    };
    void retarget(const Pose& src, Pose& dst, Scratch& scratch) const;
    [[nodiscard]] RootMotionDelta retargetRootMotion(const RootMotionDelta& d) const noexcept {
        return scaled(d, m_scale);
    }
    [[nodiscard]] const RetargetReport& report() const noexcept { return m_report; }
    [[nodiscard]] const Skeleton& source() const noexcept { return *m_source; }
    [[nodiscard]] const Skeleton& target() const noexcept { return *m_target; }
    [[nodiscard]] const RetargetMap& map() const noexcept { return m_map; }

private:
    void recompute();
    std::shared_ptr<const Skeleton> m_source;
    std::shared_ptr<const Skeleton> m_target;
    RetargetMap m_map;
    Pose m_srcRef;
    Pose m_dstRef;
    std::vector<Quat> m_srcRefModelInv; // 소스 기준 모델 회전의 역
    std::vector<Quat> m_dstRefModel;    // 대상 기준 모델 회전
    f32 m_scale = 1.f;
    RetargetReport m_report;
};

// 오프라인: 소스 클립을 sampleRate 로 다시 샘플링해 대상 골격 클립을 만든다 (이벤트 · 마커 · 메타데이터 보존)
[[nodiscard]] Result<std::shared_ptr<const AnimationClip>> retargetClip(const AnimationClip& clip,
                                                                       const Retargeter& retargeter,
                                                                       f32 sampleRate = 0.f);

} // namespace kinetoryta
