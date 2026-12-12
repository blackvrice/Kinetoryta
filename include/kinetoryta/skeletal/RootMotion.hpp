#pragma once
// 루트 모션 (Skeletal 모듈). docs/SKELETAL.md 6장
//
// 클립의 루트 뼈 움직임 중 "캐릭터 이동" 성분 (수평 이동 · 선택적으로 수직 이동 · Y 축 회전) 을 떼어 응용에 넘긴다.
// 실제 게임 오브젝트 이동 · 충돌 · 네트워크 권위 상태 변경은 상위 시스템이 한다 — 여기서는 변위만 계산한다.
//
// 정의 (루트 뼈의 부모 = 모델 공간 전제)
//   motion(t)  = (추출한 이동 성분, yaw(t))      yaw = 루트 회전이 -Z 를 돌린 방향의 수평 각
//   Δ(a → b)   = 이동: yaw(a)⁻¹ ⋅ (p(b) − p(a))  — 구간 시작의 캐릭터 기준 (로컬) 공간
//                회전: yaw(a)⁻¹ * yaw(b)
//   반복 처리: Playhead 의 구간은 반복 경계에서 나뉘므로 [끝 → 0] 의 거꾸로 점프가 생기지 않는다.
//   역재생은 음의 Δ 가 된다. 혼합은 가중 평균 (이동 선형, 회전 nlerp).
//   제자리 (inPlace): 포즈의 루트에서 추출한 성분을 0 초 프레임의 값으로 되돌린다.
//
// 스레드 안전: 함수는 재진입 가능. RootMotionAccumulator 는 인스턴스마다.

#include <kinetoryta/clip/AnimationClip.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct RootMotionDelta {
    Vec3 translation{}; // 구간 시작 시점의 캐릭터 로컬 공간
    Quat rotation{};    // Y 축 회전
};

// a 다음 b (b 는 a 이후의 로컬 공간에서 표현)
[[nodiscard]] RootMotionDelta compose(const RootMotionDelta& a, const RootMotionDelta& b) noexcept;
[[nodiscard]] RootMotionDelta blend(const RootMotionDelta& a, const RootMotionDelta& b, f32 w) noexcept;
// 크기 보정 (리타깃: 다리 길이 비율 등). 회전은 그대로
[[nodiscard]] RootMotionDelta scaled(const RootMotionDelta& d, f32 translationScale) noexcept;

// 루트 회전의 yaw (라디안, +Y 축 기준 반시계)
[[nodiscard]] f32 yawOf(Quat rotation) noexcept;

// 클립 하나의 루트 모션 추출기 (클립 · 골격마다 하나, 불변 — 공유 가능)
class RootMotionExtractor {
public:
    RootMotionExtractor() = default;
    RootMotionExtractor(const AnimationClip& clip, const ClipBinding& binding, const Skeleton& skeleton);
    [[nodiscard]] bool valid() const noexcept { return m_track != nullptr; }
    [[nodiscard]] BoneIndex rootBone() const noexcept { return m_bone; }

    // 루트 뼈 로컬 변환 (클립 시간)
    [[nodiscard]] Transform sampleRoot(f32 time) const noexcept;
    [[nodiscard]] RootMotionDelta delta(f32 from, f32 to) const noexcept;
    // Playhead 한 걸음 (모든 구간의 합)
    [[nodiscard]] RootMotionDelta delta(const PlayheadStep& step) const noexcept;
    // 클립 한 주기 전체 (0 → duration)
    [[nodiscard]] RootMotionDelta cycleDelta() const noexcept;
    // 포즈의 루트에서 추출 성분을 지운다 (inPlace)
    void makeInPlace(f32 time, Pose& pose) const noexcept;

private:
    const AnimationClip* m_clip = nullptr;
    const BoneTrack* m_track = nullptr;
    BoneIndex m_bone = kInvalidIndex;
    Transform m_rest{};
    Transform m_start{};
    f32 m_startYaw = 0.f;
};

// 누적 (응용이 원하면 쓴다): world ← world ∘ Δ
struct RootMotionAccumulator {
    Vec3 position{};
    Quat rotation{};
    void apply(const RootMotionDelta& d) noexcept {
        position += kinetoryta::rotate(rotation, d.translation);
        rotation = normalize(rotation * d.rotation);
    }
    void reset() noexcept { *this = {}; }
};

} // namespace kinetoryta
