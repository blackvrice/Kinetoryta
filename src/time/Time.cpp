#include <kinetoryta/time/Playhead.hpp>
#include <kinetoryta/time/Time.hpp>

#include <algorithm>
#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

f64 AnimationClock::advance(f64 realDelta) noexcept {
    ++m_frame;
    if (m_paused || !(realDelta > 0.0)) {
        return 0.0;
    }
    const f64 d = realDelta * m_scale;
    m_time += d;
    return d;
}

FixedTicker::FixedTicker(f64 fixedDelta, u32 maxTicks) noexcept
    : m_dt(fixedDelta > 0.0 ? fixedDelta : 1.0 / 60.0), m_max(std::max<u32>(maxTicks, 1)) {}

u32 FixedTicker::advance(f64 frameDelta) noexcept {
    if (frameDelta > 0.0 && std::isfinite(frameDelta)) {
        m_accumulator += frameDelta;
    }
    u32 n = 0;
    while (m_accumulator >= m_dt) {
        m_accumulator -= m_dt;
        if (n < m_max) {
            ++n;
            ++m_tick;
        } else {
            ++m_dropped;
        }
    }
    return n;
}

// ---- Playhead ------------------------------------------------------------------------------------------------
void Playhead::setDuration(f64 d) noexcept {
    m_duration = (d > 0.0 && std::isfinite(d)) ? d : 0.0;
    m_time = std::clamp(m_time, 0.0, m_duration);
}

void Playhead::play() noexcept {
    m_state = PlaybackState::Playing;
    m_cycle = 0;
    m_bounced = false;
    m_time = m_speed >= 0.0 ? 0.0 : m_duration;
    m_includeNext = true;
}

void Playhead::pause() noexcept {
    if (m_state == PlaybackState::Playing) {
        m_state = PlaybackState::Paused;
    }
}

void Playhead::resume() noexcept {
    if (m_state == PlaybackState::Paused) {
        m_state = PlaybackState::Playing;
    }
}

void Playhead::stop() noexcept {
    m_state = PlaybackState::Stopped;
    m_time = m_speed >= 0.0 ? 0.0 : m_duration;
    m_cycle = 0;
    m_bounced = false;
    m_includeNext = false;
}

void Playhead::seek(f64 t) noexcept {
    m_time = std::isfinite(t) ? std::clamp(t, 0.0, m_duration) : 0.0;
    m_includeNext = false;
    if (m_state == PlaybackState::Finished) {
        m_state = PlaybackState::Paused;
    }
}

PlayheadStep Playhead::advance(f64 dt) noexcept {
    PlayheadStep step;
    if (m_state != PlaybackState::Playing || !(dt > 0.0) || !std::isfinite(dt)) {
        return step;
    }
    f64 remaining = dt * std::abs(m_speed);
    if (remaining <= 0.0) {
        return step;
    }
    if (m_duration <= 0.0) {
        // 길이 0: 한 번 지나간 것으로 (0 의 이벤트 한 번)
        step.push({0.0, 0.0, true, m_cycle});
        if (m_loop == LoopMode::Once) {
            m_state = PlaybackState::Finished;
            step.finished = true;
        }
        m_includeNext = false;
        return step;
    }

    // 무한 루프에서 Δt 가 수많은 주기를 덮으면 중간 주기는 건너뛴다
    constexpr u32 kMaxCycles = 6; // 건너뛴 뒤에도 구간 버퍼 (12) 에 여유가 남는다
    for (int guard = 0; remaining > 0.0 && guard < 1'000'000; ++guard) {
        const bool fwd = movingForward();
        const f64 boundary = fwd ? m_duration : 0.0;
        const f64 toBoundary = std::abs(boundary - m_time);
        if (remaining < toBoundary) {
            const f64 next = fwd ? m_time + remaining : m_time - remaining;
            step.push({m_time, next, m_includeNext, m_cycle});
            m_time = next;
            m_includeNext = false;
            break;
        }
        // 경계까지
        step.push({m_time, boundary, m_includeNext, m_cycle});
        remaining -= toBoundary;
        m_time = boundary;
        m_includeNext = false;

        const bool lastRepeat = m_repeat != 0 && m_cycle + 1 >= m_repeat;
        if (m_loop == LoopMode::Once || lastRepeat) {
            ++step.cyclesCompleted;
            m_state = PlaybackState::Finished;
            step.finished = true;
            break;
        }
        ++m_cycle;
        ++step.cyclesCompleted;
        if (m_loop == LoopMode::Loop) {
            m_time = fwd ? 0.0 : m_duration;
            m_includeNext = true; // 새 주기의 시작점 포함
        } else {
            m_bounced = !m_bounced; // PingPong: 꺾이는 지점은 이미 포함됐다
        }
        if (step.count >= kMaxCycles && remaining > m_duration) {
            // 남은 전체 주기를 건너뛴다 (이벤트를 만들지 않음 — skippedCycles 로 알린다)
            const f64 cycles = std::floor(remaining / m_duration);
            u32 skip = static_cast<u32>(std::min(cycles, 1.0e9));
            if (m_repeat != 0) {
                skip = std::min(skip, m_repeat - m_cycle - 1);
            }
            if (m_loop == LoopMode::PingPong && (skip % 2u) == 1u) {
                --skip; // 방향을 유지하도록 짝수만
            }
            m_cycle += skip;
            step.cyclesCompleted += skip;
            step.skippedCycles += skip;
            remaining -= static_cast<f64>(skip) * m_duration;
        }
    }
    return step;
}

} // namespace kinetoryta
