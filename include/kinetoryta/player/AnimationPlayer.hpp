#pragma once
// 애니메이션 플레이어 (Player 모듈). docs/SKELETAL.md 5장 · docs/TIME_AND_EVENTS.md
//
// 클립 (불변, 공유) 을 재생하는 인스턴스 상태: 재생 위치 (Playhead) · 키 캐시 · 크로스 페이드 슬롯.
// 같은 클립을 쓰는 1000 개의 플레이어는 클립 데이터를 복사하지 않는다 (shared_ptr<const AnimationClip>).
//
// 크로스 페이드: 새 클립이 슬롯으로 들어가 가중치 0 → 1 (fadeDuration 동안 선형 · 또는 Ease). 이전 슬롯들은
// (1 − w) 로 줄어든다. 새 슬롯이 1 에 닿으면 이전 슬롯을 버린다. 슬롯이 kMaxSlots 를 넘으면 가장 오래된 것을 버린다.
// 이벤트: 슬롯마다 실효 가중치 = wᵢ ⋅ Π_{j>i}(1 − wⱼ). EventPolicy::minWeight 로 걸러진다.
// 완료 이벤트: Once (또는 반복 횟수 소진) 로 끝나면 name = kAnimationCompleteEvent 를 EventQueue 에 넣고 onComplete 를 부른다.
// 반복마다 kAnimationLoopEvent (Loop · PingPong 에서 주기가 끝날 때).
//
// update(dt) 는 시간 · 이벤트 · 루트 모션만 진행한다. evaluate(pose) 는 포즈를 계산한다 — LOD 가 포즈 평가를 건너뛰어도
// 이벤트는 빠지지 않는다. 정상 재생 중 힙 할당 없음 (슬롯 · 캐시 · 스크래치 포즈는 미리 잡는다).
//
// 스레드 안전: 인스턴스마다 한 스레드. 서로 다른 플레이어는 병렬로 update · evaluate 해도 된다.
//
//   AnimationPlayer player(skeleton);
//   player.play(walkClip);
//   player.crossFade(runClip, 0.25f);
//   player.update(dt, &events);
//   player.evaluate(pose);

#include <array>
#include <functional>
#include <memory>

#include <kinetoryta/blend/Blend.hpp>
#include <kinetoryta/clip/AnimationClip.hpp>
#include <kinetoryta/curve/Easing.hpp>
#include <kinetoryta/skeletal/RootMotion.hpp>
#include <kinetoryta/time/Playhead.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

inline constexpr NameId kAnimationCompleteEvent = NameId::of("AnimationComplete");
inline constexpr NameId kAnimationLoopEvent = NameId::of("AnimationLoop");

struct PlayOptions {
    LoopMode loop = LoopMode::Loop; // 클립의 looping 이 false 면 Once 가 기본이 되도록 play() 가 바꾼다 — useClipLoop
    bool useClipLoop = true;        // true 면 clip.looping() 으로 Loop / Once 를 정한다
    u32 repeatCount = 0;            // 0 = 무한
    f32 speed = 1.f;                // 음수 = 역재생
    f32 startTime = 0.f;            // 초 (역재생이면 끝에서 시작하려면 duration)
    bool startNormalized = false;   // true 면 startTime 이 [0, 1]
};

enum class CrossFadeSync : u8 {
    None,           // 새 클립은 startTime 부터
    NormalizedTime, // 현재 클립의 정규화 시간에 맞춘다 (보행 주기 동기화)
};

struct CrossFadeOptions {
    f32 duration = 0.2f;
    CrossFadeSync sync = CrossFadeSync::None;
    Ease ease{};
};

class AnimationPlayer {
public:
    static constexpr u32 kMaxSlots = 4;

    AnimationPlayer() = default;
    explicit AnimationPlayer(std::shared_ptr<const Skeleton> skeleton);

    void setSkeleton(std::shared_ptr<const Skeleton> skeleton);
    [[nodiscard]] const std::shared_ptr<const Skeleton>& skeleton() const noexcept { return m_skeleton; }

    // 바인딩을 주지 않으면 만든다 (할당). 자주 바꾸면 바인딩을 미리 만들어 넘긴다
    Status play(std::shared_ptr<const AnimationClip> clip, const PlayOptions& options = {},
                std::shared_ptr<const ClipBinding> binding = nullptr);
    Status crossFade(std::shared_ptr<const AnimationClip> clip, const CrossFadeOptions& fade,
                     const PlayOptions& options = {}, std::shared_ptr<const ClipBinding> binding = nullptr);
    Status crossFade(std::shared_ptr<const AnimationClip> clip, f32 fadeDuration) {
        CrossFadeOptions f;
        f.duration = fadeDuration;
        return crossFade(std::move(clip), f);
    }

    void stop() noexcept;    // 모든 슬롯을 버린다
    void pause() noexcept;
    void resume() noexcept;
    void restart() noexcept; // 현재 클립을 처음부터 (페이드 슬롯은 버린다)
    void seek(f32 time) noexcept;           // 현재 클립. 이벤트 없음
    void seekNormalized(f32 t) noexcept;
    void setSpeed(f32 speed) noexcept;      // 현재 클립
    void setLoopMode(LoopMode mode) noexcept;
    void setTimeScale(f32 s) noexcept { m_timeScale = s; } // 플레이어 전체 (일시 감속 등)

    // 이벤트 출처 번호 (EventRecord::source)
    void setEventSource(u32 source) noexcept { m_source = source; }
    void setEventPolicy(const EventPolicy& p) noexcept { m_policy = p; }
    void setRootMotionEnabled(bool on) noexcept { m_rootMotionEnabled = on; }
    void onComplete(std::function<void(const AnimationClip&)> fn) { m_onComplete = std::move(fn); }

    // 시간 · 이벤트 · 루트 모션
    void update(f32 dt, EventQueue* events = nullptr);
    // 현재 포즈 (rest pose 위에 클립을 샘플링 · 혼합). pose 의 뼈 수 = 골격 뼈 수
    void evaluate(Pose& pose, const BoneMask* lodMask = nullptr);

    [[nodiscard]] bool hasClip() const noexcept { return m_count > 0; }
    [[nodiscard]] const AnimationClip* currentClip() const noexcept;
    [[nodiscard]] f32 time() const noexcept;
    [[nodiscard]] f32 normalizedTime() const noexcept;
    [[nodiscard]] PlaybackState state() const noexcept;
    [[nodiscard]] bool fading() const noexcept { return m_count > 1; }
    [[nodiscard]] u32 slotCount() const noexcept { return m_count; }
    [[nodiscard]] f32 slotWeight(u32 slot) const noexcept; // 실효 가중치
    // 마지막 update 의 루트 모션 (혼합됨)
    [[nodiscard]] const RootMotionDelta& rootMotionDelta() const noexcept { return m_rootDelta; }
    [[nodiscard]] usize memoryBytes() const noexcept;

private:
    struct Slot {
        std::shared_ptr<const AnimationClip> clip;
        std::shared_ptr<const ClipBinding> binding;
        RootMotionExtractor root;
        Playhead playhead;
        SamplingCache cache;
        f32 fadeElapsed = 0.f;
        f32 fadeDuration = 0.f;
        Ease ease{};
        [[nodiscard]] f32 fadeWeight() const noexcept;
    };
    Status startSlot(Slot& slot, std::shared_ptr<const AnimationClip> clip, const PlayOptions& options,
                     std::shared_ptr<const ClipBinding> binding);
    void dropOldest(u32 n) noexcept;

    std::shared_ptr<const Skeleton> m_skeleton;
    std::array<Slot, kMaxSlots> m_slots{};
    u32 m_count = 0; // 슬롯 0 = 가장 오래된 것, m_count-1 = 현재
    Pose m_scratch;
    EventPolicy m_policy{};
    u32 m_source = 0;
    f32 m_timeScale = 1.f;
    bool m_rootMotionEnabled = true;
    RootMotionDelta m_rootDelta{};
    std::function<void(const AnimationClip&)> m_onComplete;
};

} // namespace kinetoryta
