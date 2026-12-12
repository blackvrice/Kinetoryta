#pragma once
// 시간 (Time 모듈). docs/TIME_AND_EVENTS.md
//
// 단위: 초. 절대 시간은 f64 (긴 세션에서도 정밀도 유지), 클립 내부 시간은 f32 로 샘플링한다.
//
// 시뮬레이션 틱과 렌더 프레임을 나눈다:
//   - FixedTicker    가변 프레임 Δt 를 고정 틱으로 바꾼다. 틱 시간은 tick × fixedDelta 로 계산한다 (누적 오차 없음).
//                    이벤트 · 루트 모션 · 게임 플레이에 영향을 주는 상태는 틱에서만 진행한다.
//   - render alpha   렌더 프레임은 마지막 두 틱의 포즈를 alpha 로 보간한다 (이벤트를 만들지 않는다).
// 같은 플랫폼 · 같은 입력 · 같은 틱 순서면 같은 결과를 낸다. 서로 다른 CPU · OS · 컴파일러 사이의 비트 단위 결정성은
// 검증하지 않았고 보장하지 않는다 (docs/DETERMINISM.md).
//
// 스레드 안전: 값 타입. 한 객체를 여러 스레드에서 동시에 바꾸지 않는다.
//
//   FixedTicker ticker(1.0 / 60.0);
//   const u32 n = ticker.advance(frameDelta);
//   for (u32 i = 0; i < n; ++i) simulate(ticker.fixedDelta());
//   render(ticker.alpha());

#include <kinetoryta/core/Types.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// 전역 애니메이션 시계: 일시정지 · 시간 배율 · 누적 시간
class AnimationClock {
public:
    // 실제 Δt → 애니메이션 Δt (일시정지면 0)
    f64 advance(f64 realDelta) noexcept;
    void setTimeScale(f64 s) noexcept { m_scale = s < 0.0 ? 0.0 : s; }
    [[nodiscard]] f64 timeScale() const noexcept { return m_scale; }
    void setPaused(bool p) noexcept { m_paused = p; }
    [[nodiscard]] bool paused() const noexcept { return m_paused; }
    [[nodiscard]] f64 time() const noexcept { return m_time; }
    [[nodiscard]] u64 frame() const noexcept { return m_frame; }
    void reset() noexcept {
        m_time = 0.0;
        m_frame = 0;
    }

private:
    f64 m_time = 0.0;
    f64 m_scale = 1.0;
    u64 m_frame = 0;
    bool m_paused = false;
};

// 고정 틱
class FixedTicker {
public:
    explicit FixedTicker(f64 fixedDelta, u32 maxTicksPerAdvance = 8) noexcept;
    // 처리할 틱 수. maxTicksPerAdvance 를 넘는 몫은 버린다 (나선형 지연 방지) — droppedTicks() 에 센다
    u32 advance(f64 frameDelta) noexcept;
    [[nodiscard]] f64 fixedDelta() const noexcept { return m_dt; }
    [[nodiscard]] u64 tick() const noexcept { return m_tick; }
    [[nodiscard]] f64 tickTime() const noexcept { return static_cast<f64>(m_tick) * m_dt; }
    // 렌더 보간 계수 [0, 1): 마지막 틱 이후 지난 비율
    [[nodiscard]] f64 alpha() const noexcept { return m_accumulator / m_dt; }
    [[nodiscard]] u64 droppedTicks() const noexcept { return m_dropped; }
    void reset() noexcept {
        m_tick = 0;
        m_accumulator = 0.0;
        m_dropped = 0;
    }

private:
    f64 m_dt;
    f64 m_accumulator = 0.0;
    u64 m_tick = 0;
    u64 m_dropped = 0;
    u32 m_max;
};

// 틱 번호 → 시간 (누적 덧셈 대신 곱 — 재현성)
[[nodiscard]] constexpr f64 fixedTickTime(u64 tick, f64 fixedDelta) noexcept {
    return static_cast<f64>(tick) * fixedDelta;
}

} // namespace kinetoryta
