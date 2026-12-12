#include <kinetoryta/tween/Spring.hpp>
#include <kinetoryta/tween/TweenGroup.hpp>
#include <kinetoryta/tween/TweenManager.hpp>

#include <algorithm>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// ---- TweenGroup ------------------------------------------------------------------------------------------------
bool TweenGroup::addTweenable(std::unique_ptr<Tweenable> child) {
    if (!child) {
        return false;
    }
    const f64 len = child->totalDuration();
    if (len < 0.0) {
        return false;
    }
    Child c;
    c.length = len;
    if (m_mode == Mode::Sequence) {
        c.start = m_length + m_pendingInterval;
        m_length = c.start + len;
        m_pendingInterval = 0.0;
    } else {
        c.start = 0.0;
        m_length = std::max(m_length, len);
    }
    c.item = std::move(child);
    m_children.push_back(std::move(c));
    m_playhead.setDuration(m_length);
    return true;
}

void TweenGroup::addInterval(f32 seconds) {
    if (m_mode == Mode::Sequence && seconds > 0.f) {
        m_pendingInterval += seconds;
        m_length += 0.0; // 다음 자식이 들어올 때 반영
    }
}

TweenGroup& TweenGroup::loop(u32 count) {
    m_playhead.setLoopMode(LoopMode::Loop);
    m_playhead.setRepeatCount(count);
    return *this;
}

TweenGroup& TweenGroup::pingPong(u32 count) {
    m_playhead.setLoopMode(LoopMode::PingPong);
    m_playhead.setRepeatCount(count);
    return *this;
}

TweenGroup& TweenGroup::speed(f32 s) {
    m_playhead.setSpeed(s);
    return *this;
}

f64 TweenGroup::totalDuration() const noexcept {
    if (m_playhead.loopMode() == LoopMode::Once) {
        return m_length;
    }
    if (m_playhead.repeatCount() == 0) {
        return -1.0;
    }
    return m_length * static_cast<f64>(m_playhead.repeatCount());
}

void TweenGroup::play() {
    m_playhead.setDuration(m_length);
    m_playhead.play();
    applyAt(m_playhead.time());
}

void TweenGroup::seek(f64 t) {
    m_playhead.seek(t);
    (void)applyAt(m_playhead.time());
}

bool TweenGroup::applyAt(f64 t) {
    // 로컬 시간 (반복 안). 그룹 자체가 반복될 때는 부모가 이미 접어서 넘긴다
    for (Child& c : m_children) {
        const f64 local = std::clamp(t - c.start, 0.0, c.length);
        if (t >= c.start || m_mode == Mode::Parallel || &c == &m_children.front()) {
            (void)c.item->applyAt(local);
        }
    }
    return true;
}

void TweenGroup::applyRange(f64 from, f64 to) {
    // 정방향으로 자식의 끝을 지났으면 완료 알림 (차례대로)
    if (to > from) {
        for (Child& c : m_children) {
            const f64 end = c.start + c.length;
            if (from < end && end <= to) {
                c.item->notifyComplete();
            }
        }
    }
}

bool TweenGroup::update(f32 dt) {
    if (!m_playhead.playing()) {
        return false;
    }
    const PlayheadStep step = m_playhead.advance(dt);
    for (const TimeSegment& s : step.segments()) {
        applyRange(s.from, s.to);
    }
    (void)applyAt(m_playhead.time());
    if (step.finished) {
        notifyComplete();
        return true;
    }
    return false;
}

// ---- TweenManager ----------------------------------------------------------------------------------------------
TweenHandle TweenManager::insert(std::unique_ptr<EntryBase> e) {
    u32 index;
    if (!m_free.empty()) {
        index = m_free.back();
        m_free.pop_back();
    } else {
        index = static_cast<u32>(m_slots.size());
        m_slots.emplace_back();
    }
    m_slots[index].entry = std::move(e);
    ++m_active;
    return {index, m_slots[index].generation};
}

TweenManager::EntryBase* TweenManager::find(TweenHandle h) const noexcept {
    if (h.index >= m_slots.size() || m_slots[h.index].generation != h.generation) {
        return nullptr;
    }
    return m_slots[h.index].entry.get();
}

void TweenManager::release(u32 index) {
    m_slots[index].entry.reset();
    ++m_slots[index].generation;
    m_free.push_back(index);
    --m_active;
}

void TweenManager::update(f32 dt) {
    // 콜백이 add 를 불러 m_slots 가 커질 수 있다 — 번호로 돈다
    const usize n = m_slots.size();
    for (usize i = 0; i < n; ++i) {
        if (m_slots[i].entry && m_slots[i].entry->update(dt)) {
            release(static_cast<u32>(i));
        }
    }
}

bool TweenManager::pause(TweenHandle h) {
    if (auto* e = find(h)) {
        e->pause();
        return true;
    }
    return false;
}

bool TweenManager::resume(TweenHandle h) {
    if (auto* e = find(h)) {
        e->resume();
        return true;
    }
    return false;
}

bool TweenManager::cancel(TweenHandle h) {
    if (find(h)) {
        release(h.index);
        return true;
    }
    return false;
}

void TweenManager::cancelAll() {
    for (usize i = 0; i < m_slots.size(); ++i) {
        if (m_slots[i].entry) {
            release(static_cast<u32>(i));
        }
    }
}

bool TweenManager::alive(TweenHandle h) const noexcept {
    return find(h) != nullptr;
}

// ---- FloatTweenBatch -------------------------------------------------------------------------------------------
FloatTweenBatch::FloatTweenBatch(usize reserve) {
    for (auto* v : {&m_from, &m_to, &m_invDuration, &m_time, &m_delay, &m_value}) {
        v->reserve(reserve);
    }
    m_loopsLeft.reserve(reserve);
    m_ease.reserve(reserve);
    m_flags.reserve(reserve);
}

u32 FloatTweenBatch::add(f32 from, f32 to, f32 duration, Easing ease, f32 delay, u32 loops, bool pingPong) {
    u32 i;
    if (!m_free.empty()) {
        i = m_free.back();
        m_free.pop_back();
    } else {
        i = static_cast<u32>(m_value.size());
        m_from.push_back(0.f);
        m_to.push_back(0.f);
        m_invDuration.push_back(0.f);
        m_time.push_back(0.f);
        m_delay.push_back(0.f);
        m_value.push_back(0.f);
        m_loopsLeft.push_back(0);
        m_ease.push_back(Easing::Linear);
        m_flags.push_back(0);
    }
    m_from[i] = from;
    m_to[i] = to;
    m_invDuration[i] = duration > 0.f ? 1.f / duration : 0.f;
    m_time[i] = 0.f;
    m_delay[i] = delay > 0.f ? delay : 0.f;
    m_value[i] = from;
    m_loopsLeft[i] = loops;
    m_ease[i] = ease;
    m_flags[i] = static_cast<u8>(kLive | (pingPong ? kPingPong : 0));
    ++m_active;
    return i;
}

void FloatTweenBatch::remove(u32 i) {
    if (i < m_flags.size() && (m_flags[i] & kLive)) {
        m_flags[i] = 0;
        m_free.push_back(i);
        --m_active;
    }
}

void FloatTweenBatch::update(f32 dt) noexcept {
    const usize n = m_value.size();
    for (usize i = 0; i < n; ++i) {
        const u8 f = m_flags[i];
        if ((f & kLive) == 0 || (f & kDone)) {
            continue;
        }
        f32 d = dt;
        if (m_delay[i] > 0.f) {
            const f32 used = std::min(m_delay[i], d);
            m_delay[i] -= used;
            d -= used;
            if (d <= 0.f) {
                continue;
            }
        }
        f32 p = m_time[i] + d * m_invDuration[i]; // 진행률 (반복 포함)
        if (m_invDuration[i] == 0.f) {
            p = 1.f;
        }
        bool done = false;
        if (p >= 1.f) {
            if (m_loopsLeft[i] == kInfinite || m_loopsLeft[i] > 0) {
                const f32 whole = std::floor(p);
                if (m_loopsLeft[i] != kInfinite) {
                    const u32 w = static_cast<u32>(std::min(whole, 4.0e9f));
                    if (w >= m_loopsLeft[i]) {
                        // 마지막 반복의 끝
                        const bool odd = (f & kPingPong) && ((m_loopsLeft[i]) % 2u == 1u);
                        m_loopsLeft[i] = 0;
                        p = 1.f;
                        done = true;
                        m_value[i] = odd ? m_from[i] : m_to[i];
                        m_time[i] = 1.f;
                        m_flags[i] = static_cast<u8>(f | kDone);
                        continue;
                    }
                    m_loopsLeft[i] -= w;
                }
                if (f & kPingPong) {
                    // 방향 전환: 홀수 번 넘었으면 from/to 를 바꾼다
                    if (static_cast<u32>(whole) % 2u == 1u) {
                        std::swap(m_from[i], m_to[i]);
                    }
                }
                p -= whole;
            } else {
                p = 1.f;
                done = true;
            }
        }
        m_time[i] = p;
        m_value[i] = m_from[i] + (m_to[i] - m_from[i]) * ease(m_ease[i], p);
        if (done) {
            m_flags[i] = static_cast<u8>(f | kDone);
        }
    }
}

// ---- Spring ------------------------------------------------------------------------------------------------------
f32 smoothDamp(f32 current, f32 target, f32& velocity, f32 smoothTime, f32 dt) noexcept {
    smoothTime = std::max(1e-4f, smoothTime);
    const f32 omega = 2.f / smoothTime;
    const f32 x = omega * dt;
    const f32 e = 1.f / (1.f + x + 0.48f * x * x + 0.235f * x * x * x);
    const f32 change = current - target;
    const f32 temp = (velocity + omega * change) * dt;
    velocity = (velocity - omega * temp) * e;
    f32 out = target + (change + temp) * e;
    // 넘침 방지
    if ((target - current > 0.f) == (out > target)) {
        out = target;
        velocity = dt > 0.f ? (out - target) / dt : 0.f;
    }
    return out;
}

Vec3 smoothDamp(Vec3 current, Vec3 target, Vec3& velocity, f32 smoothTime, f32 dt) noexcept {
    return {smoothDamp(current.x, target.x, velocity.x, smoothTime, dt),
            smoothDamp(current.y, target.y, velocity.y, smoothTime, dt),
            smoothDamp(current.z, target.z, velocity.z, smoothTime, dt)};
}

} // namespace kinetoryta
