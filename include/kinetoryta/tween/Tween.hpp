#pragma once
// 속성 Tween (Tween 모듈) — 특정 위젯 · 게임 오브젝트에 종속되지 않는다. 값은 onUpdate 콜백 또는 value() 로 읽는다.
//
//   Tween tween;                               // Tween<f32>
//   tween.from(0.f).to(1.f).duration(0.25f).ease(Easing::CubicOut)
//        .onUpdate([&](f32 v) { opacity = v; });
//   tween.play();
//   tween.update(dt);                          // 매 프레임
//
// 기능: duration · delay · loop/repeat · reverse · ping-pong · pause/resume · cancel · restart · seek · speed ·
//       완료 콜백 · 사용자 이징 · 수명 토큰 (bind) — 대상이 파괴되면 콜백 없이 취소 (core/Lifetime.hpp)
// Sequence · Parallel 은 TweenGroup (tween/TweenGroup.hpp), 대량 갱신은 TweenManager · FloatTweenBatch.
//
// 시간 모델: 전체 시간 = delay + duration × 반복 수. seek / applyAt 은 이 전체 시간 기준 (그룹이 쓴다).
// 스레드 안전: 한 Tween 을 한 스레드에서. 콜백은 update 를 부른 스레드에서 불린다.

#include <functional>
#include <utility>

#include <kinetoryta/core/Lifetime.hpp>
#include <kinetoryta/curve/Easing.hpp>
#include <kinetoryta/time/Playhead.hpp>
#include <kinetoryta/tween/Interpolate.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// Sequence · Parallel 그룹에 넣을 수 있는 시간 기반 애니메이션
class Tweenable {
public:
    virtual ~Tweenable() = default;
    // 전체 길이 (초). 무한 반복이면 음수
    [[nodiscard]] virtual f64 totalDuration() const noexcept = 0;
    // 로컬 시간 t (0 ≤ t ≤ totalDuration) 의 상태를 적용한다 (onUpdate 호출). 대상이 사라졌으면 false
    virtual bool applyAt(f64 t) = 0;
    // 완료 콜백 (그룹이 자식의 끝을 지날 때)
    virtual void notifyComplete() {}

protected:
    Tweenable() = default;
    Tweenable(const Tweenable&) = default;
    Tweenable& operator=(const Tweenable&) = default;
    Tweenable(Tweenable&&) = default;
    Tweenable& operator=(Tweenable&&) = default;
};

template <class T = f32>
class Tween final : public Tweenable {
public:
    using UpdateFn = std::function<void(const T&)>;
    using CompleteFn = std::function<void()>;

    // ---- 설정 (체인) ---------------------------------------------------------------------------------------
    Tween& from(const T& v) {
        m_from = v;
        return *this;
    }
    Tween& to(const T& v) {
        m_to = v;
        return *this;
    }
    Tween& duration(f32 seconds) {
        m_playhead.setDuration(seconds > 0.f ? seconds : 0.f);
        return *this;
    }
    Tween& delay(f32 seconds) {
        m_delay = seconds > 0.f ? seconds : 0.f;
        return *this;
    }
    Tween& ease(Ease e) {
        m_ease = e;
        m_customEase = nullptr;
        return *this;
    }
    // 캡처가 있는 사용자 이징 (std::function)
    Tween& ease(std::function<f32(f32)> fn) {
        m_customEase = std::move(fn);
        return *this;
    }
    // count = 0 이면 무한
    Tween& loop(u32 count = 0) {
        m_playhead.setLoopMode(LoopMode::Loop);
        m_playhead.setRepeatCount(count);
        return *this;
    }
    // 왕복. count = 반복 수 (왕복 하나 = 2). 0 = 무한
    Tween& pingPong(u32 count = 0) {
        m_playhead.setLoopMode(LoopMode::PingPong);
        m_playhead.setRepeatCount(count);
        return *this;
    }
    Tween& repeat(u32 count) { return loop(count); }
    Tween& speed(f32 s) {
        const bool rev = m_playhead.speed() < 0.0;
        m_playhead.setSpeed(rev ? -static_cast<f64>(std::abs(s)) : static_cast<f64>(std::abs(s)));
        return *this;
    }
    Tween& reversed(bool r = true) {
        const f64 s = std::abs(m_playhead.speed());
        m_playhead.setSpeed(r ? -s : s);
        return *this;
    }
    Tween& onUpdate(UpdateFn fn) {
        m_onUpdate = std::move(fn);
        return *this;
    }
    Tween& onComplete(CompleteFn fn) {
        m_onComplete = std::move(fn);
        return *this;
    }
    // 수명 토큰과 함께 콜백을 건다 — 대상이 사라지면 콜백을 부르지 않고 취소한다
    Tween& bind(LifetimeToken token, UpdateFn fn) {
        m_token = std::move(token);
        m_onUpdate = std::move(fn);
        return *this;
    }
    Tween& bind(LifetimeToken token) {
        m_token = std::move(token);
        return *this;
    }

    // ---- 재생 ---------------------------------------------------------------------------------------------
    void play() {
        m_cancelled = false;
        m_delayElapsed = 0.0;
        m_playhead.play();
        m_started = false;
    }
    void restart() { play(); }
    void pause() { m_playhead.pause(); }
    void resume() { m_playhead.resume(); }
    // 콜백 없이 멈춘다 (완료 콜백도 없다)
    void cancel() {
        m_cancelled = true;
        m_playhead.stop();
    }
    // 반복 안의 위치 (delay 제외, 초)
    void seek(f32 time) {
        m_delayElapsed = m_delay;
        m_playhead.seek(time);
        apply();
    }
    // 매 프레임. 완료되면 true 를 한 번 돌려준다
    bool update(f32 dt) {
        if (m_cancelled || !(m_playhead.playing())) {
            return false;
        }
        if (m_token.expired()) {
            cancel();
            return false;
        }
        f64 d = dt;
        if (m_delayElapsed < m_delay) {
            const f64 left = m_delay - m_delayElapsed;
            if (d < left) {
                m_delayElapsed += d;
                return false;
            }
            m_delayElapsed = m_delay;
            d -= left;
        }
        if (!m_started) {
            m_started = true;
            apply(); // 시작 값
        }
        const PlayheadStep step = m_playhead.advance(d);
        apply();
        if (step.finished) {
            if (m_onComplete && !m_token.expired()) {
                m_onComplete();
            }
            return true;
        }
        return false;
    }

    // ---- 상태 ---------------------------------------------------------------------------------------------
    [[nodiscard]] const T& value() const noexcept { return m_value; }
    [[nodiscard]] PlaybackState state() const noexcept {
        return m_cancelled ? PlaybackState::Stopped : m_playhead.state();
    }
    [[nodiscard]] bool finished() const noexcept { return m_playhead.state() == PlaybackState::Finished; }
    [[nodiscard]] bool cancelled() const noexcept { return m_cancelled; }
    [[nodiscard]] f32 progress() const noexcept { return static_cast<f32>(m_playhead.normalizedTime()); }
    [[nodiscard]] f32 durationSeconds() const noexcept { return static_cast<f32>(m_playhead.duration()); }
    [[nodiscard]] f32 delaySeconds() const noexcept { return static_cast<f32>(m_delay); }
    [[nodiscard]] const Playhead& playhead() const noexcept { return m_playhead; }

    // 진행률 t ∈ [0,1] 의 값 (이징 포함)
    [[nodiscard]] T sample(f32 t) const {
        const f32 e = m_customEase ? m_customEase(t) : m_ease(t);
        return TweenLerp<T>::lerp(m_from, m_to, e);
    }

    // ---- Tweenable (그룹용) -------------------------------------------------------------------------------
    [[nodiscard]] f64 totalDuration() const noexcept override {
        const f64 d = m_playhead.duration();
        if (m_playhead.loopMode() == LoopMode::Once) {
            return m_delay + d;
        }
        if (m_playhead.repeatCount() == 0) {
            return -1.0;
        }
        return m_delay + d * static_cast<f64>(m_playhead.repeatCount());
    }
    bool applyAt(f64 t) override {
        if (m_token.expired()) {
            return false;
        }
        const f64 d = m_playhead.duration();
        f64 local = t - m_delay;
        if (local < 0.0) {
            local = 0.0;
        }
        f32 progress = 1.f;
        if (d > 0.0) {
            f64 cycleF = std::floor(local / d);
            f64 within = local - cycleF * d;
            const f64 total = totalDuration();
            if (total >= 0.0 && t >= total) { // 끝: 마지막 반복의 끝 상태
                cycleF = std::max(0.0, cycleF - 1.0);
                within = d;
            }
            progress = static_cast<f32>(within / d);
            const auto cycle = static_cast<i64>(cycleF);
            if (m_playhead.loopMode() == LoopMode::PingPong && (cycle & 1) != 0) {
                progress = 1.f - progress;
            }
        }
        if (m_playhead.speed() < 0.0) {
            progress = 1.f - progress;
        }
        m_value = sample(progress);
        if (m_onUpdate) {
            m_onUpdate(m_value);
        }
        return true;
    }
    void notifyComplete() override {
        if (m_onComplete && !m_token.expired()) {
            m_onComplete();
        }
    }

private:
    void apply() {
        if (m_token.expired()) {
            return;
        }
        const f32 p = m_playhead.duration() > 0.0 ? static_cast<f32>(m_playhead.normalizedTime())
                                                  : (m_playhead.state() == PlaybackState::Finished ? 1.f : 0.f);
        m_value = sample(p);
        if (m_onUpdate) {
            m_onUpdate(m_value);
        }
    }

    T m_from{};
    T m_to{};
    T m_value{};
    Ease m_ease{};
    std::function<f32(f32)> m_customEase;
    UpdateFn m_onUpdate;
    CompleteFn m_onComplete;
    LifetimeToken m_token;
    Playhead m_playhead;
    f64 m_delay = 0.0;
    f64 m_delayElapsed = 0.0;
    bool m_cancelled = false;
    bool m_started = false;
};

// Tween tween; 이 Tween<f32> 가 되도록 (C++17 기본 템플릿 인자 추론)
Tween() -> Tween<f32>;

} // namespace kinetoryta
