#include <kinetoryta/sprite/Sprite.hpp>

#include <algorithm>
#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

Result<SpriteSheet> SpriteSheet::grid(u64 textureId, u32 tw, u32 th, u32 cw, u32 ch, u32 count, u32 margin,
                                      u32 spacing) {
    if (tw == 0 || th == 0 || cw == 0 || ch == 0 || cw > tw || ch > th) {
        return makeError(ErrorCode::InvalidArgument, "sprite grid cell or texture size invalid");
    }
    SpriteSheet s(textureId, tw, th);
    const u32 cols = (tw - margin + spacing) / (cw + spacing);
    const u32 rows = (th - margin + spacing) / (ch + spacing);
    const u32 total = count == 0 ? cols * rows : std::min(count, cols * rows);
    for (u32 i = 0; i < total; ++i) {
        const u32 cx = i % cols;
        const u32 cy = i / cols;
        s.addRegion({static_cast<f32>(margin + cx * (cw + spacing)), static_cast<f32>(margin + cy * (ch + spacing)),
                     static_cast<f32>(cw), static_cast<f32>(ch)});
    }
    if (count > total) {
        return makeError(ErrorCode::OutOfRange, "sprite grid has fewer cells than requested");
    }
    return s;
}

u32 SpriteSheet::addRegion(Rect px, Vec2 pivot) {
    SpriteRegion r;
    r.pixels = px;
    r.pivot = pivot;
    if (m_width > 0 && m_height > 0) {
        const f32 w = static_cast<f32>(m_width), h = static_cast<f32>(m_height);
        r.uv = {px.x / w, px.y / h, px.width / w, px.height / h};
    }
    m_regions.push_back(r);
    return static_cast<u32>(m_regions.size() - 1);
}

SpriteClip::SpriteClip(std::string name, std::vector<SpriteFrame> frames, LoopMode loop)
    : m_name(std::move(name)), m_frames(std::move(frames)), m_loop(loop) {
    m_frameCount = static_cast<u32>(m_frames.size());
    finish();
}

SpriteClip SpriteClip::fromRange(std::string name, u32 first, u32 count, f32 fps, LoopMode loop) {
    std::vector<SpriteFrame> f;
    const f32 d = fps > 0.f ? 1.f / fps : 0.1f;
    for (u32 i = 0; i < count; ++i) {
        f.push_back({first + i, d});
    }
    SpriteClip c(std::move(name), std::move(f), loop);
    c.m_fps = fps > 0.f ? fps : 0.f;
    return c;
}

SpriteClip SpriteClip::fromRegions(std::string name, std::vector<u32> regions, f32 fps, LoopMode loop) {
    std::vector<SpriteFrame> f;
    f.reserve(regions.size());
    const f32 d = fps > 0.f ? 1.f / fps : 0.1f;
    for (u32 r : regions) {
        f.push_back({r, d});
    }
    SpriteClip c(std::move(name), std::move(f), loop);
    c.m_fps = fps > 0.f ? fps : 0.f;
    return c;
}

Result<SpriteClip> SpriteClip::directional(std::string name, std::vector<std::vector<SpriteFrame>> dirs, LoopMode loop) {
    if (dirs.empty() || dirs[0].empty()) {
        return makeError(ErrorCode::InvalidArgument, "directional sprite clip needs frames", name);
    }
    SpriteClip c;
    c.m_name = std::move(name);
    c.m_loop = loop;
    c.m_frameCount = static_cast<u32>(dirs[0].size());
    c.m_directions = static_cast<u32>(dirs.size());
    for (const auto& d : dirs) {
        if (d.size() != c.m_frameCount) {
            return makeError(ErrorCode::InvalidArgument, "direction frame counts differ", c.m_name);
        }
        for (usize i = 0; i < d.size(); ++i) {
            if (std::abs(d[i].duration - dirs[0][i].duration) > 1e-6f) {
                return makeError(ErrorCode::InvalidArgument, "direction frame durations differ", c.m_name);
            }
        }
        c.m_frames.insert(c.m_frames.end(), d.begin(), d.end());
    }
    c.finish();
    return c;
}

void SpriteClip::finish() {
    m_id = NameId::of(m_name);
    m_starts.clear();
    f32 t = 0.f;
    for (u32 i = 0; i < m_frameCount; ++i) {
        m_starts.push_back(t);
        t += std::max(m_frames[i].duration, 0.f);
    }
    m_duration = t;
}

Status SpriteClip::validate(const SpriteSheet* sheet) const {
    if (m_frameCount == 0) {
        return makeError(ErrorCode::ValidationFailed, "sprite clip has no frames", m_name);
    }
    for (const SpriteFrame& f : m_frames) {
        if (!(f.duration > 0.f) || !std::isfinite(f.duration)) {
            return makeError(ErrorCode::ValidationFailed, "sprite frame duration must be positive", m_name);
        }
        if (sheet != nullptr && f.region >= sheet->regionCount()) {
            return makeError(ErrorCode::ValidationFailed, "sprite frame region out of range", m_name);
        }
    }
    return ok();
}

u32 SpriteClip::frameAt(f32 time) const noexcept {
    if (m_frameCount == 0) {
        return 0;
    }
    if (time >= m_duration) {
        return m_frameCount - 1;
    }
    auto it = std::upper_bound(m_starts.begin(), m_starts.end(), time);
    return it == m_starts.begin() ? 0u : static_cast<u32>(it - m_starts.begin() - 1);
}

namespace {
// 단계 번호 i (0, 1, 2, …) → 반복 방식에 맞춘 프레임
SpriteSample foldStep(u64 i, u32 n, LoopMode loop, bool pastEnd) noexcept {
    SpriteSample s;
    if (loop == LoopMode::Loop) {
        s.frame = static_cast<u32>(i % n);
        s.cycle = i / n;
    } else if (loop == LoopMode::PingPong) {
        if (n == 1) {
            s.cycle = i;
            return s;
        }
        const u64 period = 2ull * n - 2ull; // 0 1 … n-1 n-2 … 1
        const u64 j = i % period;
        s.frame = static_cast<u32>(j < n ? j : period - j);
        s.cycle = i / period;
    } else {
        s.frame = static_cast<u32>(std::min<u64>(i, n - 1u));
        s.ended = pastEnd;
    }
    return s;
}
} // namespace

SpriteSample SpriteClip::sampleAtTick(f64 ticks, f64 tickRate) const noexcept {
    const u32 n = m_frameCount;
    if (n == 0) {
        return {};
    }
    const f64 rate = tickRate > 0.0 ? tickRate : 1.0;
    const f64 t = std::isfinite(ticks) ? std::max(0.0, ticks) : 0.0;
    if (m_fps > 0.f) {
        const f64 x = t * static_cast<f64>(m_fps) / rate; // 지난 프레임 수 (실수)
        const f64 fl = std::floor(x);
        const u64 i = fl >= 1.8e19 ? ~u64{0} : static_cast<u64>(fl);
        return foldStep(i, n, m_loop, x >= static_cast<f64>(n));
    }
    // 길이가 서로 다른 프레임: f64 누적 시각
    f64 total = 0.0;
    for (u32 k = 0; k < n; ++k) {
        total += std::max<f64>(m_frames[k].duration, 0.0);
    }
    f64 sec = t / rate;
    SpriteSample s;
    if (!(total > 0.0)) {
        s.ended = m_loop == LoopMode::Once;
        return s;
    }
    bool backward = false;
    if (m_loop == LoopMode::Loop) {
        s.cycle = static_cast<u64>(std::floor(sec / total));
        sec = std::fmod(sec, total);
    } else if (m_loop == LoopMode::PingPong) {
        const f64 cyc = std::floor(sec / total);
        s.cycle = static_cast<u64>(cyc);
        sec = std::fmod(sec, total);
        backward = (s.cycle % 2u) == 1u;
        if (backward) {
            sec = total - sec;
        }
    } else if (sec >= total) {
        s.frame = n - 1;
        s.ended = true;
        return s;
    }
    f64 start = 0.0;
    s.frame = n - 1;
    for (u32 k = 0; k < n; ++k) {
        const f64 end = start + std::max<f64>(m_frames[k].duration, 0.0);
        if (backward ? sec <= end : sec < end) {
            s.frame = k;
            break;
        }
        start = end;
    }
    return s;
}

u32 selectSpriteTransition(std::span<const SpriteTransition> transitions, u32 current, f32 speed, f32 movingThreshold,
                           bool currentEnded, std::span<const NameId> triggers) noexcept {
    const bool moving = speed >= movingThreshold;
    for (const SpriteTransition& t : transitions) {
        if ((t.from != kInvalidIndex && t.from != current) || t.to == current) {
            continue;
        }
        bool hit = false;
        switch (t.condition) {
        case SpriteCondition::Always: hit = true; break;
        case SpriteCondition::Moving: hit = moving; break;
        case SpriteCondition::Still: hit = !moving; break;
        case SpriteCondition::End: hit = currentEnded; break;
        case SpriteCondition::Trigger:
            hit = std::find(triggers.begin(), triggers.end(), t.trigger) != triggers.end();
            break;
        }
        if (hit) {
            return t.to;
        }
    }
    return kInvalidIndex;
}

const SpriteFrame& SpriteClip::frame(u32 index, u32 direction) const noexcept {
    const u32 d = std::min(direction, m_directions - 1);
    return m_frames[usize{d} * m_frameCount + std::min(index, m_frameCount - 1)];
}

// ---- Animator -------------------------------------------------------------------------------------------------
void SpriteAnimator::play(std::shared_ptr<const SpriteClip> clip, bool restartIfSame) {
    if (clip == m_clip && !restartIfSame && m_playhead.playing()) {
        return;
    }
    m_clip = std::move(clip);
    if (!m_clip) {
        m_playhead.stop();
        return;
    }
    const f64 speed = m_playhead.speed();
    m_playhead = Playhead{};
    m_playhead.setSpeed(speed);
    m_playhead.setDuration(m_clip->duration());
    m_playhead.setLoopMode(m_clip->loopMode());
    m_playhead.play();
}

void SpriteAnimator::flipWithVelocity(Vec2 v, f32 deadZone, bool facesLeft) noexcept {
    if (std::abs(v.x) < deadZone) {
        return;
    }
    m_state.flipX = (v.x < 0.f) != facesLeft;
}

void SpriteAnimator::setDirectionFromVector(Vec2 v, f32 deadZone) noexcept {
    if (!m_clip || m_clip->directionCount() <= 1 || length(v) < deadZone) {
        return;
    }
    const u32 n = m_clip->directionCount();
    f32 a = std::atan2(v.y, v.x);
    if (a < 0.f) {
        a += kTwoPi;
    }
    const f32 sector = kTwoPi / static_cast<f32>(n);
    m_state.direction = static_cast<u32>(std::lround(a / sector)) % n;
}

bool SpriteAnimator::update(f32 dt, EventQueue* events, u32 source) {
    if (!m_clip) {
        return false;
    }
    const PlayheadStep step = m_playhead.advance(dt);
    if (events != nullptr) {
        collectEvents(m_clip->events(), step, source, 1.f, {}, *events);
    }
    return step.finished;
}

SpriteDrawState SpriteAnimator::drawState() const noexcept {
    SpriteDrawState s = m_state;
    if (m_clip && m_clip->frameCount() > 0) {
        s.frame = m_clip->frameAt(static_cast<f32>(m_playhead.time()));
        s.region = m_clip->frame(s.frame, s.direction).region;
    }
    return s;
}

// ---- Controller -----------------------------------------------------------------------------------------------
u32 SpriteController::addState(std::string name, std::shared_ptr<const SpriteClip> clip) {
    m_states.push_back({std::move(name), std::move(clip)});
    return static_cast<u32>(m_states.size() - 1);
}

Status SpriteController::validate() const {
    if (m_states.empty()) {
        return makeError(ErrorCode::ValidationFailed, "sprite controller has no states");
    }
    for (const State& s : m_states) {
        if (!s.clip) {
            return makeError(ErrorCode::ValidationFailed, "sprite state without clip", s.name);
        }
    }
    for (const SpriteTransition& t : m_transitions) {
        if ((t.from != kInvalidIndex && t.from >= m_states.size()) || t.to >= m_states.size()) {
            return makeError(ErrorCode::ValidationFailed, "sprite transition references a missing state");
        }
        if (t.from == kInvalidIndex && t.condition == SpriteCondition::Always) {
            return makeError(ErrorCode::ValidationFailed, "Any-state transition with Always condition loops forever");
        }
    }
    return ok();
}

void SpriteController::start(u32 state) {
    if (state < m_states.size()) {
        m_current = state;
        m_animator.play(m_states[state].clip, true);
    }
}

bool SpriteController::conditionMet(const SpriteTransition& t, f32 speed) noexcept {
    switch (t.condition) {
    case SpriteCondition::Always:
        return true;
    case SpriteCondition::Moving:
        return speed > m_threshold;
    case SpriteCondition::Still:
        return speed <= m_threshold;
    case SpriteCondition::End:
        return m_animator.finished();
    case SpriteCondition::Trigger: {
        auto it = std::find(m_triggers.begin(), m_triggers.end(), t.trigger);
        if (it == m_triggers.end()) {
            return false;
        }
        m_triggers.erase(it);
        return true;
    }
    }
    return false;
}

bool SpriteController::update(f32 dt, Vec2 velocity, EventQueue* events, u32 maxTransitions) {
    if (m_current == kInvalidIndex) {
        start(0);
    }
    const f32 speed = length(velocity);
    bool changed = false;
    for (u32 n = 0; n < maxTransitions; ++n) {
        bool moved = false;
        for (const SpriteTransition& t : m_transitions) {
            if ((t.from == m_current || (t.from == kInvalidIndex && t.to != m_current)) && conditionMet(t, speed)) {
                m_current = t.to;
                m_animator.play(m_states[t.to].clip, true);
                moved = changed = true;
                break;
            }
        }
        if (!moved) {
            break;
        }
    }
    m_triggers.clear(); // 소비되지 않은 트리거는 이번 갱신까지만
    m_animator.flipWithVelocity(velocity);
    m_animator.setDirectionFromVector(velocity);
    m_animator.update(dt, events, m_current);
    return changed;
}

} // namespace kinetoryta
