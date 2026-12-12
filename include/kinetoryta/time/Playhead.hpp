#pragma once
// 재생 위치 (Time 모듈) — 클립 · Tween · 타임라인 · 스프라이트가 공유하는 재생 상태 기계.
//
// advance(Δt) 는 이번 갱신에서 지나간 시간 구간 (TimeSegment) 을 차례로 돌려준다. 이벤트 수집기는 이 구간만 보고
// 이벤트를 만든다 — 그래서 반복 (Loop) · 왕복 (PingPong) · 역재생 · 큰 Δt 에서도 이벤트가 빠지거나 겹치지 않는다.
//
// 구간 규칙 (docs/TIME_AND_EVENTS.md)
//   정방향 구간 (from < to): (from, to]. includeStart 이면 [from, to] (재생 시작 · 반복의 0 지점)
//   역방향 구간 (from > to): [to, from). includeStart 이면 [to, from]
//   Loop: 끝에 닿으면 [.., duration] 다음 [0, ..] (includeStart) — 0 의 이벤트가 반복마다 한 번
//   PingPong: 끝에서 방향을 바꾼다. 꺾이는 지점의 이벤트는 한 번만 (되돌아오는 구간은 includeStart = false)
//   seek(): 구간을 만들지 않는다 (이벤트 없음). 이후 첫 advance 는 seek 위치를 제외한다 — 정책으로 바꿀 수 있다.
//   Δt 가 반복 주기보다 매우 크면 kMaxSegments 개까지만 구간을 만들고 나머지 주기는 skippedCycles 에 센다.
//
// 스레드 안전: 값 타입.
//
//   Playhead ph; ph.setDuration(2.0); ph.setLoopMode(LoopMode::Loop); ph.play();
//   PlayheadStep step = ph.advance(dt);
//   for (const TimeSegment& s : step.segments()) collect(s);

#include <array>
#include <span>

#include <kinetoryta/core/Types.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

enum class LoopMode : u8 { Once, Loop, PingPong };
enum class PlaybackState : u8 { Stopped, Playing, Paused, Finished };

struct TimeSegment {
    f64 from = 0.0;
    f64 to = 0.0;
    bool includeStart = false;
    u32 cycle = 0; // 이 구간이 속한 반복 번호 (재생 시작 후)
    [[nodiscard]] constexpr bool forward() const noexcept { return to >= from; }
};

struct PlayheadStep {
    static constexpr usize kMaxSegments = 12;
    std::array<TimeSegment, kMaxSegments> buffer{};
    u32 count = 0;
    u32 cyclesCompleted = 0; // 이번 갱신에서 끝난 반복 수 (건너뛴 것 포함)
    u32 skippedCycles = 0;   // 구간을 만들지 못하고 건너뛴 반복 수
    bool finished = false;   // 이번 갱신에서 Finished 가 되었다

    [[nodiscard]] std::span<const TimeSegment> segments() const noexcept { return {buffer.data(), count}; }
    void push(const TimeSegment& s) noexcept {
        if (count < kMaxSegments) {
            buffer[count++] = s;
        }
    }
};

class Playhead {
public:
    void setDuration(f64 d) noexcept;
    [[nodiscard]] f64 duration() const noexcept { return m_duration; }
    void setLoopMode(LoopMode m) noexcept { m_loop = m; }
    [[nodiscard]] LoopMode loopMode() const noexcept { return m_loop; }
    // 반복 횟수 (Loop · PingPong). 0 = 무한. PingPong 은 왕복 하나가 2 반복
    void setRepeatCount(u32 n) noexcept { m_repeat = n; }
    [[nodiscard]] u32 repeatCount() const noexcept { return m_repeat; }
    // 재생 배율. 음수 = 역재생
    void setSpeed(f64 s) noexcept { m_speed = s; }
    [[nodiscard]] f64 speed() const noexcept { return m_speed; }

    // 처음 (역재생이면 끝) 부터 재생
    void play() noexcept;
    void pause() noexcept;
    void resume() noexcept;
    void stop() noexcept; // 처음으로 되돌리고 Stopped
    void restart() noexcept { play(); }
    // 위치 이동 — 이벤트 구간을 만들지 않는다. 반복 · 상태는 그대로 (Finished 면 Paused 로)
    void seek(f64 time) noexcept;
    void seekNormalized(f64 t) noexcept { seek(t * m_duration); }

    PlayheadStep advance(f64 dt) noexcept;

    [[nodiscard]] f64 time() const noexcept { return m_time; }
    [[nodiscard]] f64 normalizedTime() const noexcept { return m_duration > 0.0 ? m_time / m_duration : 0.0; }
    [[nodiscard]] PlaybackState state() const noexcept { return m_state; }
    [[nodiscard]] bool playing() const noexcept { return m_state == PlaybackState::Playing; }
    [[nodiscard]] u32 cycle() const noexcept { return m_cycle; }
    // 지금 진행 방향 (PingPong 의 되돌아오는 구간이면 반대)
    [[nodiscard]] bool movingForward() const noexcept { return (m_speed >= 0.0) != m_bounced; }

private:
    f64 m_duration = 0.0;
    f64 m_time = 0.0;
    f64 m_speed = 1.0;
    LoopMode m_loop = LoopMode::Once;
    PlaybackState m_state = PlaybackState::Stopped;
    u32 m_repeat = 0;
    u32 m_cycle = 0;
    bool m_bounced = false;     // PingPong 되돌아오는 중
    bool m_includeNext = false; // 다음 구간이 시작점을 포함 (play 직후)
};

} // namespace kinetoryta
