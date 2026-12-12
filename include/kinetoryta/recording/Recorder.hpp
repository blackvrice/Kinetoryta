#pragma once
// 애니메이션 기록 (Recording 모듈) — 런타임 포즈 · f32 채널 · 이벤트를 기록해 AnimationClip 으로 만든다.
// 리플레이 · 리타깃 결과 굽기 · 절차적 애니메이션 굽기 · 디버깅에 쓴다.
//
// 기록은 정해진 간격이 아니어도 된다 (시각을 같이 넘긴다). build() 는
//   - 모든 프레임에서 값이 같은 (허용 오차 안) 채널을 키 하나로 줄인다 (Constant Track)
//   - rest pose 와 같은 상수 채널은 아예 뺀다 (dropRestChannels)
// 그 이상의 키 줄이기 · 압축은 compression 모듈이 한다.
//
// 스레드 안전: 인스턴스마다 한 스레드.

#include <memory>
#include <string>
#include <vector>

#include <kinetoryta/clip/AnimationClip.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct RecorderOptions {
    f32 positionTolerance = 1e-5f;
    f32 rotationTolerance = 1e-5f; // 라디안
    f32 scaleTolerance = 1e-5f;
    bool dropRestChannels = true;
};

class PoseRecorder {
public:
    PoseRecorder() = default;
    explicit PoseRecorder(std::shared_ptr<const Skeleton> skeleton, usize reserveFrames = 0);

    void reset();
    // 시각은 늘어나야 한다 (같거나 작으면 InvalidArgument)
    Status record(f32 time, const Pose& pose);
    Status recordFloat(std::string_view channel, f32 time, f32 value);
    void recordEvent(const AnimationEvent& e) { m_events.push_back(e); }
    [[nodiscard]] u32 frameCount() const noexcept { return static_cast<u32>(m_times.size()); }
    [[nodiscard]] f32 duration() const noexcept { return m_times.empty() ? 0.f : m_times.back() - m_times.front(); }

    // 첫 프레임 시각을 0 으로 옮긴다
    [[nodiscard]] Result<std::shared_ptr<const AnimationClip>> build(std::string name, f32 sampleRate = 30.f,
                                                                    bool looping = false,
                                                                    const RecorderOptions& options = {}) const;

private:
    std::shared_ptr<const Skeleton> m_skeleton;
    std::vector<f32> m_times;
    std::vector<Vec3> m_t; // frame-major [frame][bone]
    std::vector<Quat> m_r;
    std::vector<Vec3> m_s;
    std::vector<FloatTrack> m_floats;
    std::vector<AnimationEvent> m_events;
};

} // namespace kinetoryta
