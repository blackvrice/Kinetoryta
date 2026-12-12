#include <kinetoryta/timeline/Timeline.hpp>

#include <algorithm>
#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

namespace {
constexpr u32 kMaxNesting = 16;
constexpr u32 kMaxChildCycles = 8;

bool isEventKind(TrackKind k) noexcept {
    return k == TrackKind::Event || k == TrackKind::AudioCue;
}
} // namespace

const char* trackKindName(TrackKind k) noexcept {
    switch (k) {
    case TrackKind::Float: return "Float";
    case TrackKind::Property: return "Property";
    case TrackKind::Position: return "Position";
    case TrackKind::Scale: return "Scale";
    case TrackKind::Rotation: return "Rotation";
    case TrackKind::Transform: return "Transform";
    case TrackKind::Camera: return "Camera";
    case TrackKind::Event: return "Event";
    case TrackKind::AudioCue: return "AudioCue";
    case TrackKind::Skeleton: return "Skeleton";
    case TrackKind::Morph: return "Morph";
    case TrackKind::Sprite: return "Sprite";
    case TrackKind::Nested: return "Nested";
    }
    return "?";
}

TimelineTrackDef& TimelineDef::addTrack(std::string trackName, TrackKind kind, u32 groupIndex) {
    TimelineTrackDef t;
    t.name = std::move(trackName);
    t.kind = kind;
    t.group = groupIndex;
    tracks.push_back(std::move(t));
    return tracks.back();
}

u32 TimelineDef::addGroup(std::string groupName, u32 parent) {
    groups.push_back({std::move(groupName), parent, true, false, 1.f});
    return static_cast<u32>(groups.size() - 1);
}

void TimelineDef::addMarker(std::string markerName, f32 time) {
    const NameId id = NameId::of(markerName);
    markers.push_back({std::move(markerName), id, time});
}

f32 TimelineDef::contentEnd() const noexcept {
    f32 e = 0.f;
    for (const auto& t : tracks) {
        e = std::max({e, t.floatCurve.endTime(), t.vec3Curve.endTime(), t.scaleCurve.endTime(), t.rotationCurve.endTime()});
        for (const auto& ev : t.events.events()) {
            e = std::max(e, ev.time + ev.duration);
        }
        for (const auto& s : t.segments) {
            e = std::max(e, s.start + s.duration);
        }
    }
    for (const auto& m : markers) {
        e = std::max(e, m.time);
    }
    return e;
}

Result<std::shared_ptr<const CompiledTimeline>> compileTimeline(const TimelineDef& def) {
    return CompiledTimeline::compile(def, 0);
}

namespace {

Status validateDef(const TimelineDef& def) {
    if (!std::isfinite(def.duration) || def.duration < 0.f) {
        return makeError(ErrorCode::ValidationFailed, "timeline duration invalid", def.name);
    }
    for (usize g = 0; g < def.groups.size(); ++g) {
        // 부모 사슬: 범위 · 순환
        u32 cur = def.groups[g].parent;
        for (usize steps = 0; cur != kInvalidIndex; ++steps) {
            if (cur >= def.groups.size() || steps > def.groups.size()) {
                return makeError(ErrorCode::ValidationFailed, "timeline group parent invalid or cyclic", def.groups[g].name);
            }
            cur = def.groups[cur].parent;
        }
        if (!std::isfinite(def.groups[g].weight)) {
            return makeError(ErrorCode::ValidationFailed, "timeline group weight not finite", def.groups[g].name);
        }
    }
    for (const auto& t : def.tracks) {
        if (t.group != kInvalidIndex && t.group >= def.groups.size()) {
            return makeError(ErrorCode::ValidationFailed, "timeline track group out of range", t.name);
        }
        if (!std::isfinite(t.weight)) {
            return makeError(ErrorCode::ValidationFailed, "timeline track weight not finite", t.name);
        }
        for (const auto& s : t.segments) {
            if (!std::isfinite(s.start) || !std::isfinite(s.duration) || !std::isfinite(s.clipStart) ||
                !std::isfinite(s.speed) || s.duration < 0.f || s.blendIn < 0.f || s.blendOut < 0.f ||
                s.sourceDuration < 0.f) {
                return makeError(ErrorCode::ValidationFailed, "timeline segment has invalid timing", t.name);
            }
            if (t.kind == TrackKind::Nested && s.refId >= def.children.size()) {
                return makeError(ErrorCode::ValidationFailed, "nested timeline reference out of range", t.name);
            }
        }
        for (const auto& k : t.floatCurve.keys()) {
            if (!std::isfinite(k.time) || !std::isfinite(k.value)) {
                return makeError(ErrorCode::ValidationFailed, "timeline key not finite", t.name);
            }
        }
    }
    for (const auto& r : {def.playbackRange, def.loopRange}) {
        if (!std::isfinite(r.start) || !std::isfinite(r.end) || r.start < 0.f) {
            return makeError(ErrorCode::ValidationFailed, "timeline range invalid", def.name);
        }
    }
    return ok();
}

} // namespace

Result<std::shared_ptr<const CompiledTimeline>> CompiledTimeline::compile(const TimelineDef& def, u32 depth) {
    if (depth > kMaxNesting) {
        return makeError(ErrorCode::ValidationFailed, "timeline nesting too deep", def.name);
    }
    if (auto s = validateDef(def); !s) {
        return std::unexpected(s.error());
    }
    // make_shared 는 private 생성자를 못 쓴다 — new 로
    auto tl = std::shared_ptr<CompiledTimeline>(new CompiledTimeline());
    return [&]() -> Result<std::shared_ptr<const CompiledTimeline>> {
        for (const TimelineDef& c : def.children) {
            auto child = compile(c, depth + 1);
            if (!child) {
                return std::unexpected(child.error());
            }
            tl->m_children.push_back(std::move(*child));
        }
        tl->m_name = def.name;
        tl->m_duration = def.duration > 0.f ? def.duration : def.contentEnd();
        tl->m_playback = def.playbackRange;
        tl->m_loop = def.loopRange;
        tl->m_markers = def.markers;
        std::sort(tl->m_markers.begin(), tl->m_markers.end(),
                  [](const TimelineMarker& a, const TimelineMarker& b) { return a.time < b.time; });
        const bool anySolo = std::any_of(def.tracks.begin(), def.tracks.end(), [](const auto& t) { return t.solo; });
        for (const TimelineTrackDef& t : def.tracks) {
            CompiledTimeline::Track ct;
            ct.def = t;
            ct.id = NameId::of(t.name);
            std::sort(ct.def.segments.begin(), ct.def.segments.end(),
                      [](const TimelineSegment& a, const TimelineSegment& b) { return a.start < b.start; });
            bool active = t.enabled && !t.muted && (!anySolo || t.solo);
            f32 w = t.weight;
            for (u32 g = t.group; g != kInvalidIndex; g = def.groups[g].parent) {
                const TimelineGroupDef& gd = def.groups[g];
                active = active && gd.enabled && !gd.muted;
                w *= gd.weight;
            }
            ct.active = active;
            ct.weight = w;
            tl->m_tracks.push_back(std::move(ct));
        }
        return std::shared_ptr<const CompiledTimeline>(std::move(tl));
    }();
}

namespace {

f32 segmentLocal(const TimelineSegment& s, f32 elapsed) noexcept {
    f32 src = s.clipStart + elapsed * s.speed;
    if (s.sourceDuration > 0.f) {
        src = std::fmod(src, s.sourceDuration);
        if (src < 0.f) {
            src += s.sourceDuration;
        }
    }
    return src;
}

f32 segmentFade(const TimelineSegment& s, f32 elapsed) noexcept {
    f32 w = 1.f;
    if (s.blendIn > 0.f) {
        w = std::min(w, clamp01(elapsed / s.blendIn));
    }
    if (s.blendOut > 0.f) {
        w = std::min(w, clamp01((s.duration - elapsed) / s.blendOut));
    }
    return w;
}

} // namespace

u32 CompiledTimeline::findTrack(std::string_view n) const noexcept {
    const NameId id = NameId::of(n);
    for (u32 i = 0; i < m_tracks.size(); ++i) {
        if (m_tracks[i].id == id && m_tracks[i].def.name == n) {
            return i;
        }
    }
    return kInvalidIndex;
}

const TimelineMarker* CompiledTimeline::findMarker(std::string_view n) const noexcept {
    for (const auto& m : m_markers) {
        if (m.name == n) {
            return &m;
        }
    }
    return nullptr;
}

void evaluateTimeline(const CompiledTimeline& tl, f32 t, f32 weight, u32 depth, TimelineOutput& out,
                      std::span<CurveCursor> cursors) {
    const auto tracks = tl.tracks();
    for (u32 i = 0; i < tracks.size(); ++i) {
        const auto& tr = tracks[i];
        if (!tr.active || tr.weight == 0.f) {
            continue;
        }
        const TimelineTrackDef& d = tr.def;
        const f32 w = tr.weight * weight;
        CurveCursor tmp[3];
        CurveCursor* c = cursors.size() >= (usize{i} + 1) * 3 ? &cursors[usize{i} * 3] : tmp;
        switch (d.kind) {
        case TrackKind::Float:
        case TrackKind::Property:
            if (!d.floatCurve.empty()) {
                out.floats.push_back({i, d.target, tr.id, d.floatCurve.evaluate(t, c[0]), w, depth});
            }
            break;
        case TrackKind::Position:
        case TrackKind::Scale:
            if (!d.vec3Curve.empty()) {
                out.vec3s.push_back({i, d.target, tr.id, d.kind, d.vec3Curve.evaluate(t, c[0]), w, depth});
            }
            break;
        case TrackKind::Rotation:
            if (d.rotationCurve.keyCount() > 0) {
                out.rotations.push_back({i, d.target, tr.id, d.rotationCurve.evaluate(t, c[1]), w, depth});
            }
            break;
        case TrackKind::Transform: {
            Transform x{};
            if (!d.vec3Curve.empty()) {
                x.translation = d.vec3Curve.evaluate(t, c[0]);
            }
            if (d.rotationCurve.keyCount() > 0) {
                x.rotation = d.rotationCurve.evaluate(t, c[1]);
            }
            if (!d.scaleCurve.empty()) {
                x.scale = d.scaleCurve.evaluate(t, c[2]);
            }
            out.transforms.push_back({i, d.target, tr.id, x, w, depth});
            break;
        }
        case TrackKind::Camera: {
            TimelineCamera cam;
            cam.track = i;
            cam.target = d.target;
            cam.weight = w;
            if (!d.vec3Curve.empty()) {
                cam.position = d.vec3Curve.evaluate(t, c[0]);
            }
            if (d.rotationCurve.keyCount() > 0) {
                cam.rotation = d.rotationCurve.evaluate(t, c[1]);
            }
            if (!d.floatCurve.empty()) {
                cam.fovRadians = d.floatCurve.evaluate(t, c[2]);
            }
            out.cameras.push_back(cam);
            break;
        }
        case TrackKind::Skeleton:
        case TrackKind::Morph:
        case TrackKind::Sprite:
        case TrackKind::Nested:
            for (u32 si = 0; si < d.segments.size(); ++si) {
                const TimelineSegment& s = d.segments[si];
                if (t < s.start || t > s.start + s.duration) {
                    continue;
                }
                const f32 elapsed = t - s.start;
                const f32 sw = w * segmentFade(s, elapsed);
                const f32 local = segmentLocal(s, elapsed);
                if (d.kind == TrackKind::Nested) {
                    const auto children = tl.children();
                    if (s.refId < children.size() && depth < kMaxNesting) {
                        evaluateTimeline(*children[s.refId], local, sw, depth + 1, out);
                    }
                } else {
                    out.clips.push_back({i, d.target, d.kind, si, s.refId, local, sw, depth});
                }
            }
            break;
        case TrackKind::Event:
        case TrackKind::AudioCue:
            break;
        }
    }
}

namespace {

// 부모 구간 [a, b] (정방향 a<b 또는 역방향) 을 중첩 소스 시간으로 옮겨 수집한다
void collectNested(const CompiledTimeline& child, const TimelineSegment& s, const TimeSegment& seg, f32 weight,
                   u32 depth, const EventPolicy& policy, EventQueue& out) {
    const f64 segStart = s.start;
    const f64 segEnd = static_cast<f64>(s.start) + static_cast<f64>(s.duration);
    const bool fwd = seg.forward();
    const f64 lo = std::max(std::min(seg.from, seg.to), segStart);
    const f64 hi = std::min(std::max(seg.from, seg.to), segEnd);
    if (lo > hi) {
        return;
    }
    // 시작점 포함: 원래 구간이 포함했거나, 구간이 세그먼트 경계를 가로질러 들어왔을 때
    const f64 entry = fwd ? lo : hi;
    const bool include = seg.includeStart || (fwd ? (seg.from < segStart && entry == segStart)
                                                  : (seg.from > segEnd && entry == segEnd));
    const f64 e0 = (fwd ? lo : hi) - segStart;
    const f64 e1 = (fwd ? hi : lo) - segStart;
    const f64 src0 = s.clipStart + e0 * s.speed;
    const f64 src1 = s.clipStart + e1 * s.speed;
    if (s.sourceDuration <= 0.f) {
        collectTimelineEvents(child, {src0, src1, include, seg.cycle}, weight, depth, policy, out);
        return;
    }
    // 반복 소스: 주기 경계에서 나눈다
    const f64 d = s.sourceDuration;
    const bool srcFwd = src1 >= src0;
    f64 cur = src0;
    bool inc = include;
    for (u32 k = 0; k < kMaxChildCycles; ++k) {
        const f64 cycle = std::floor(cur / d);
        const f64 boundary = srcFwd ? (cycle + 1.0) * d : cycle * d;
        const bool last = srcFwd ? src1 <= boundary : src1 >= boundary;
        const f64 end = last ? src1 : boundary;
        const f64 base = cycle * d;
        collectTimelineEvents(child, {cur - base, (srcFwd && !last ? d : end - base), inc, seg.cycle}, weight, depth,
                              policy, out);
        if (last) {
            break;
        }
        cur = srcFwd ? boundary : boundary - 1e-9;
        inc = true;
        if (!srcFwd) {
            // 역방향: 다음 주기의 끝에서 시작
            cur = boundary - 1e-9;
        }
    }
}

} // namespace

void collectTimelineEvents(const CompiledTimeline& tl, const TimeSegment& seg, f32 weight, u32 depth,
                           const EventPolicy& policy, EventQueue& out) {
    const auto tracks = tl.tracks();
    for (u32 i = 0; i < tracks.size(); ++i) {
        const auto& tr = tracks[i];
        if (!tr.active) {
            continue;
        }
        const f32 w = tr.weight * weight;
        if (isEventKind(tr.def.kind)) {
            collectEvents(tr.def.events, seg, i | (depth << 24), w, policy, out);
        } else if (tr.def.kind == TrackKind::Nested && depth < kMaxNesting) {
            for (const TimelineSegment& s : tr.def.segments) {
                if (s.refId < tl.children().size()) {
                    collectNested(*tl.children()[s.refId], s, seg, w, depth + 1, policy, out);
                }
            }
        }
    }
}

// ---- 혼합 -----------------------------------------------------------------------------------------------------
namespace {

template <class V, class Mix>
void blendList(const std::vector<V>& a, const std::vector<V>& b, f32 w, std::vector<V>& out, Mix mix) {
    out.clear();
    auto same = [](const V& x, const V& y) { return x.track == y.track && x.depth == y.depth && x.target == y.target; };
    for (const V& x : a) {
        auto it = std::find_if(b.begin(), b.end(), [&](const V& y) { return same(x, y); });
        V r = x;
        if (it != b.end()) {
            mix(x, *it, w, r);
            r.weight = lerpf(x.weight, it->weight, w);
        } else {
            r.weight = x.weight * (1.f - w);
        }
        out.push_back(r);
    }
    for (const V& y : b) {
        if (std::none_of(a.begin(), a.end(), [&](const V& x) { return same(x, y); })) {
            V r = y;
            r.weight = y.weight * w;
            out.push_back(r);
        }
    }
}

} // namespace

void blendTimelineOutputs(const TimelineOutput& a, const TimelineOutput& b, f32 w, TimelineOutput& out) {
    TimelineOutput tmp;
    blendList(a.floats, b.floats, w, tmp.floats,
              [](const auto& x, const auto& y, f32 t, auto& r) { r.value = lerpf(x.value, y.value, t); });
    blendList(a.vec3s, b.vec3s, w, tmp.vec3s,
              [](const auto& x, const auto& y, f32 t, auto& r) { r.value = lerp(x.value, y.value, t); });
    blendList(a.rotations, b.rotations, w, tmp.rotations,
              [](const auto& x, const auto& y, f32 t, auto& r) { r.value = nlerp(x.value, y.value, t); });
    blendList(a.transforms, b.transforms, w, tmp.transforms,
              [](const auto& x, const auto& y, f32 t, auto& r) { r.value = lerp(x.value, y.value, t); });
    blendList(a.cameras, b.cameras, w, tmp.cameras, [](const auto& x, const auto& y, f32 t, auto& r) {
        r.position = lerp(x.position, y.position, t);
        r.rotation = nlerp(x.rotation, y.rotation, t);
        r.fovRadians = lerpf(x.fovRadians, y.fovRadians, t);
    });
    // 클립 구간은 섞지 않고 가중치만 나눈다 (샘플링한 포즈를 응용이 섞는다)
    tmp.clips.clear();
    for (auto c : a.clips) {
        c.weight *= 1.f - w;
        tmp.clips.push_back(c);
    }
    for (auto c : b.clips) {
        c.weight *= w;
        tmp.clips.push_back(c);
    }
    out = std::move(tmp);
}

// ---- 인스턴스 -------------------------------------------------------------------------------------------------
TimelineInstance::TimelineInstance(std::shared_ptr<const CompiledTimeline> timeline) {
    setTimeline(std::move(timeline));
}

void TimelineInstance::setTimeline(std::shared_ptr<const CompiledTimeline> timeline) {
    m_tl = std::move(timeline);
    m_cursors.assign(m_tl ? m_tl->tracks().size() * 3 : 0, CurveCursor{});
    configure();
}

TimeRange TimelineInstance::activeRange() const noexcept {
    if (!m_tl) {
        return {};
    }
    const TimeRange r = m_loop ? m_tl->loopRange() : m_tl->playbackRange();
    if (!r.empty()) {
        return r;
    }
    return {0.f, m_tl->duration()};
}

void TimelineInstance::configure() {
    const f32 keep = time();
    const TimeRange r = activeRange();
    m_playhead.setDuration(std::max(0.f, r.end - r.start));
    m_playhead.setLoopMode(m_loop ? LoopMode::Loop : LoopMode::Once);
    m_playhead.seek(std::clamp(keep - r.start, 0.f, std::max(0.f, r.end - r.start)));
}

void TimelineInstance::setLooping(bool loop) noexcept {
    m_loop = loop;
    configure();
}

void TimelineInstance::play() noexcept {
    configure();
    m_playhead.play();
}

f32 TimelineInstance::time() const noexcept {
    return activeRange().start + static_cast<f32>(m_playhead.time());
}

void TimelineInstance::seek(f32 t) noexcept {
    const TimeRange r = activeRange();
    m_playhead.seek(static_cast<f64>(t - r.start));
}

void TimelineInstance::scrub(f32 t, EventQueue* events, bool fireEvents) {
    const f32 from = time();
    if (fireEvents && events != nullptr && m_tl && from != t) {
        collectTimelineEvents(*m_tl, {from, t, false, 0}, 1.f, 0, {}, *events);
    }
    seek(t);
}

void TimelineInstance::seekMarker(std::string_view marker) noexcept {
    if (m_tl) {
        if (const TimelineMarker* m = m_tl->findMarker(marker)) {
            seek(m->time);
        }
    }
}

void TimelineInstance::advance(f32 dt, EventQueue* events, const EventPolicy& policy) {
    if (!m_tl) {
        return;
    }
    const PlayheadStep step = m_playhead.advance(dt);
    if (events == nullptr) {
        return;
    }
    const f64 off = activeRange().start;
    for (TimeSegment s : step.segments()) {
        s.from += off;
        s.to += off;
        collectTimelineEvents(*m_tl, s, 1.f, 0, policy, *events);
    }
}

void TimelineInstance::evaluate() {
    m_out.clear();
    if (m_tl) {
        evaluateTimeline(*m_tl, time(), 1.f, 0, m_out, m_cursors);
    }
}

} // namespace kinetoryta
