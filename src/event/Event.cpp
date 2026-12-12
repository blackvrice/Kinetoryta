#include <kinetoryta/event/Event.hpp>

#include <algorithm>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

EventTrack::EventTrack(std::vector<AnimationEvent> events) : m_events(std::move(events)) {
    std::stable_sort(m_events.begin(), m_events.end(),
                     [](const AnimationEvent& a, const AnimationEvent& b) { return a.time < b.time; });
}

void EventTrack::add(const AnimationEvent& e) {
    const auto it = std::upper_bound(m_events.begin(), m_events.end(), e.time,
                                     [](f32 t, const AnimationEvent& x) { return t < x.time; });
    m_events.insert(it, e);
}

namespace {

// t 가 구간에 들어가는가 (구간 규칙: Playhead.hpp)
bool inSegment(f64 t, const TimeSegment& s) noexcept {
    if (s.from == s.to) {
        return s.includeStart && t == s.from;
    }
    if (s.forward()) {
        return (s.includeStart ? t >= s.from : t > s.from) && t <= s.to;
    }
    return t >= s.to && (s.includeStart ? t <= s.from : t < s.from);
}

struct Pending {
    f64 at;
    u32 index;
    EventPhase phase;
};

} // namespace

void collectEvents(const EventTrack& track, const TimeSegment& seg, u32 source, f32 weight, const EventPolicy& policy,
                   EventQueue& out) {
    if (weight < policy.minWeight || track.empty()) {
        return;
    }
    const auto events = track.events();
    // 시각순 정렬 배열을 앞에서부터 보고 start > hi 에서 멈춘다 (범위 이벤트의 End 는 start 가 구간 앞이어도 들어올 수 있다).
    const f64 lo = std::min(seg.from, seg.to);
    const f64 hi = std::max(seg.from, seg.to);
    // 후보를 모은 뒤 진행 방향 시각순으로 낸다. 스레드마다 재사용하는 버퍼 — 용량이 찬 뒤에는 할당하지 않는다
    thread_local std::vector<Pending> buf;
    buf.clear();
    auto flush = [&](bool sortForward) {
        std::stable_sort(buf.begin(), buf.end(), [&](const Pending& a, const Pending& b) {
            return sortForward ? a.at < b.at : a.at > b.at;
        });
        for (usize i = 0; i < buf.size(); ++i) {
            const AnimationEvent& e = events[buf[i].index];
            EventRecord r;
            r.name = e.name;
            r.phase = buf[i].phase;
            r.source = source;
            r.eventIndex = buf[i].index;
            r.category = e.category;
            r.cycle = seg.cycle;
            r.time = static_cast<f32>(buf[i].at);
            r.weight = weight;
            r.payload = e.payload;
            out.push(r);
        }
        buf.clear();
    };
    const bool fwd = seg.forward();
    for (u32 i = 0; i < events.size(); ++i) {
        const AnimationEvent& e = events[i];
        if ((e.category & policy.categoryMask) == 0) {
            continue;
        }
        const f64 start = e.time;
        if (e.duration <= 0.f) {
            if (start > hi) {
                break; // 정렬되어 있다 — 이후 점 이벤트는 모두 밖 (범위 이벤트 End 도 start > hi 면 밖)
            }
            if (start >= lo && inSegment(start, seg)) {
                buf.push_back({start, i, EventPhase::Fire});
            }
        } else {
            if (start > hi) {
                break;
            }
            const f64 end = start + static_cast<f64>(e.duration);
            // 정방향: start 를 지나면 Begin, end 를 지나면 End. 역방향: end 를 지나면 Begin, start 를 지나면 End
            const f64 beginAt = fwd ? start : end;
            const f64 endAt = fwd ? end : start;
            if (inSegment(beginAt, seg)) {
                buf.push_back({beginAt, i, EventPhase::Begin});
            }
            if (policy.fireRangeEnds && inSegment(endAt, seg)) {
                buf.push_back({endAt, i, EventPhase::End});
            }
        }
    }
    flush(fwd);
}

void collectEvents(const EventTrack& track, const PlayheadStep& step, u32 source, f32 weight,
                   const EventPolicy& policy, EventQueue& out) {
    for (const TimeSegment& s : step.segments()) {
        collectEvents(track, s, source, weight, policy, out);
    }
}

} // namespace kinetoryta
