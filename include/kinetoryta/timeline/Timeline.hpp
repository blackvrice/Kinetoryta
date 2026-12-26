#pragma once
// 타임라인 (Timeline 모듈). docs/TIMELINE.md
//
// 편집 데이터와 런타임 평가를 분리한다 (Sandbox Studio · 동영상 편집기에서 재사용).
//   TimelineDef        편집 가능한 값 타입 (트랙 · 그룹 · 마커 · 구간 · 중첩 타임라인). 에디터가 직접 고친다.
//   compileTimeline()  검증 + 실효 상태 (솔로 · 뮤트 · 그룹 가중치) 계산 → CompiledTimeline (불변, 공유)
//   TimelineInstance   재생 상태 (Playhead · 키 커서 · 출력 버퍼). 인스턴스마다.
//
// 트랙 종류
//   Float · Position · Scale · Rotation · Transform · Property  값 곡선 (Property = 이름 있는 f32 — 응용이 속성에 적용)
//   Camera            위치 · 회전 · 시야각
//   Event             애니메이션 이벤트 (발소리 · UI · 이펙트)
//   AudioCue          시간에 따른 오디오 신호 (payload.tag = 사운드 ID). 오디오 재생은 하지 않는다 (Sonoryta · 응용의 몫)
//   Skeleton · Morph · Sprite  클립 구간 — 구간의 지역 시간 · 가중치 (페이드 인/아웃) 만 낸다.
//                     실제 클립 샘플링은 응용 · 통합 모듈이 refId 로 한다 (Timeline 은 Skeletal 에 의존하지 않는다)
//   Nested            다른 타임라인 (def.children[n]) 을 구간으로 재생 — 그 출력 · 이벤트가 부모로 합쳐진다
//
// 실효 상태: 하나라도 solo 인 트랙이 있으면 solo 트랙만 평가한다. muted · disabled 는 평가하지 않는다.
// 가중치 = 트랙 가중치 × 소속 그룹들의 가중치. 그룹이 muted/disabled 면 그 아래 모두 꺼진다.
// 재생 범위: 반복하지 않으면 playbackRange, 반복하면 loopRange 를 돈다 (둘 다 비우면 [0, duration]).
//
// 스레드 안전: CompiledTimeline 은 불변 (공유). TimelineInstance 는 한 스레드에서.
//
//   TimelineDef def; def.duration = 10;
//   auto& t = def.addTrack("fade", TrackKind::Float); t.floatCurve.addKey(0, 0); t.floatCurve.addKey(1, 1);
//   auto compiled = compileTimeline(def);
//   TimelineInstance inst(*compiled); inst.play();
//   inst.advance(dt, &events); inst.evaluate(); for (auto& v : inst.output().floats) apply(v);

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <kinetoryta/curve/Curve.hpp>
#include <kinetoryta/curve/QuatCurve.hpp>
#include <kinetoryta/event/Event.hpp>
#include <kinetoryta/math/Transform.hpp>
#include <kinetoryta/time/Playhead.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

enum class TrackKind : u8 {
    Float,
    Property,
    Position,
    Scale,
    Rotation,
    Transform,
    Camera,
    Event,
    AudioCue,
    Skeleton,
    Morph,
    Sprite,
    Nested,
};
[[nodiscard]] const char* trackKindName(TrackKind k) noexcept;

// 클립 · 중첩 구간
struct TimelineSegment {
    f32 start = 0.f;       // 타임라인 시각
    f32 duration = 1.f;
    f32 clipStart = 0.f;   // 소스의 시작 시각
    f32 speed = 1.f;
    f32 sourceDuration = 0.f; // 반복할 때 소스 길이 (0 = 반복 안 함)
    f32 blendIn = 0.f;     // 페이드 인 (초)
    f32 blendOut = 0.f;
    u64 refId = 0;         // 응용이 정한 클립 · 자산 번호 (Nested 면 children 번호)
    std::string label{};
};

struct TimelineTrackDef {
    std::string name;
    TrackKind kind = TrackKind::Float;
    u32 group = kInvalidIndex; // groups 번호
    bool enabled = true;
    bool muted = false;
    bool solo = false;
    f32 weight = 1.f;
    u64 target = 0; // 응용이 정한 대상 (오브젝트 · 위젯 · 뼈)

    Curve<f32> floatCurve;   // Float · Property · Camera(fov)
    Curve<Vec3> vec3Curve;   // Position · Scale · Transform(위치) · Camera(위치)
    Curve<Vec3> scaleCurve;  // Transform(크기)
    QuatCurve rotationCurve; // Rotation · Transform · Camera
    EventTrack events;       // Event · AudioCue
    std::vector<TimelineSegment> segments; // Skeleton · Morph · Sprite · Nested
};

struct TimelineGroupDef {
    std::string name;
    u32 parent = kInvalidIndex;
    bool enabled = true;
    bool muted = false;
    f32 weight = 1.f;
};

struct TimelineMarker {
    std::string name;
    NameId id{};
    f32 time = 0.f;
};

struct TimeRange {
    f32 start = 0.f;
    f32 end = 0.f;
    [[nodiscard]] bool empty() const noexcept { return !(end > start); }
};

struct TimelineDef {
    std::string name;
    f32 duration = 0.f; // 0 이면 트랙 내용의 끝
    f32 frameRate = 30.f; // 편집기 눈금 · 스냅 (평가와 무관)
    TimeRange playbackRange{};
    TimeRange loopRange{};
    std::vector<TimelineTrackDef> tracks;
    std::vector<TimelineGroupDef> groups;
    std::vector<TimelineMarker> markers;
    std::vector<TimelineDef> children; // Nested 트랙의 refId 가 가리킨다

    TimelineTrackDef& addTrack(std::string trackName, TrackKind kind, u32 groupIndex = kInvalidIndex);
    u32 addGroup(std::string groupName, u32 parent = kInvalidIndex);
    void addMarker(std::string markerName, f32 time);
    [[nodiscard]] f32 contentEnd() const noexcept; // 키 · 구간 · 이벤트 · 마커의 마지막 시각
};

class CompiledTimeline;

// 검증 실패 (유한하지 않은 값 · 잘못된 그룹 · 순환 그룹 · 잘못된 중첩 참조 · 음수 길이) 는 오류
[[nodiscard]] Result<std::shared_ptr<const CompiledTimeline>> compileTimeline(const TimelineDef& def);

class CompiledTimeline {
public:
    struct Track {
        TimelineTrackDef def;
        NameId id{};
        bool active = true;   // 솔로 · 뮤트 · 그룹 반영
        f32 weight = 1.f;     // 그룹 가중치까지 곱한 값
    };
    [[nodiscard]] const std::string& name() const noexcept { return m_name; }
    [[nodiscard]] f32 duration() const noexcept { return m_duration; }
    [[nodiscard]] TimeRange playbackRange() const noexcept { return m_playback; }
    [[nodiscard]] TimeRange loopRange() const noexcept { return m_loop; }
    [[nodiscard]] std::span<const Track> tracks() const noexcept { return m_tracks; }
    [[nodiscard]] std::span<const TimelineMarker> markers() const noexcept { return m_markers; }
    [[nodiscard]] std::span<const std::shared_ptr<const CompiledTimeline>> children() const noexcept { return m_children; }
    [[nodiscard]] u32 findTrack(std::string_view name) const noexcept;
    [[nodiscard]] const TimelineMarker* findMarker(std::string_view name) const noexcept;

private:
    friend Result<std::shared_ptr<const CompiledTimeline>> compileTimeline(const TimelineDef& def);
    static Result<std::shared_ptr<const CompiledTimeline>> compile(const TimelineDef& def, u32 depth);
    std::string m_name;
    f32 m_duration = 0.f;
    TimeRange m_playback{};
    TimeRange m_loop{};
    std::vector<Track> m_tracks;
    std::vector<TimelineMarker> m_markers;
    std::vector<std::shared_ptr<const CompiledTimeline>> m_children;
};

// ---- 평가 출력 --------------------------------------------------------------------------------------------------
struct TimelineFloat {
    u32 track = 0;
    u64 target = 0;
    NameId id{};
    f32 value = 0.f;
    f32 weight = 1.f;
    u32 depth = 0; // 중첩 깊이 (0 = 최상위)
};
struct TimelineVec3 {
    u32 track = 0;
    u64 target = 0;
    NameId id{};
    TrackKind kind = TrackKind::Position;
    Vec3 value{};
    f32 weight = 1.f;
    u32 depth = 0;
};
struct TimelineRotation {
    u32 track = 0;
    u64 target = 0;
    NameId id{};
    Quat value{};
    f32 weight = 1.f;
    u32 depth = 0;
};
struct TimelineTransform {
    u32 track = 0;
    u64 target = 0;
    NameId id{};
    Transform value{};
    f32 weight = 1.f;
    u32 depth = 0;
};
struct TimelineCamera {
    u32 track = 0;
    u64 target = 0;
    Vec3 position{};
    Quat rotation{};
    f32 fovRadians = 1.f;
    f32 weight = 1.f;
    u32 depth = 0;
};
struct TimelineClipSample {
    u32 track = 0;
    u64 target = 0;
    TrackKind kind = TrackKind::Skeleton;
    u32 segment = 0;
    u64 refId = 0;
    f32 localTime = 0.f; // 소스 시간 (clipStart + 경과 × speed, 반복 반영)
    f32 weight = 1.f;    // 트랙 가중치 × 페이드
    u32 depth = 0;
};

struct TimelineOutput {
    std::vector<TimelineFloat> floats;
    std::vector<TimelineVec3> vec3s;
    std::vector<TimelineRotation> rotations;
    std::vector<TimelineTransform> transforms;
    std::vector<TimelineCamera> cameras;
    std::vector<TimelineClipSample> clips;
    void clear() noexcept {
        floats.clear();
        vec3s.clear();
        rotations.clear();
        transforms.clear();
        cameras.clear();
        clips.clear();
    }
};

// 두 출력을 트랙 (id · 종류 · 깊이) 별로 혼합한다 (타임라인 블렌딩 · 전환). 한쪽에만 있는 값은 가중치를 줄여 넣는다
void blendTimelineOutputs(const TimelineOutput& a, const TimelineOutput& b, f32 w, TimelineOutput& out);

// ---- 런타임 ---------------------------------------------------------------------------------------------------
class TimelineInstance {
public:
    TimelineInstance() = default;
    explicit TimelineInstance(std::shared_ptr<const CompiledTimeline> timeline);
    void setTimeline(std::shared_ptr<const CompiledTimeline> timeline);
    [[nodiscard]] const CompiledTimeline* timeline() const noexcept { return m_tl.get(); }

    void setLooping(bool loop) noexcept;
    void setSpeed(f32 s) noexcept { m_playhead.setSpeed(s); }
    void play() noexcept;
    void pause() noexcept { m_playhead.pause(); }
    void resume() noexcept { m_playhead.resume(); }
    void stop() noexcept { m_playhead.stop(); }
    // 위치 이동 (이벤트 없음)
    void seek(f32 time) noexcept;
    // 편집기 스크럽: fireEvents 면 지난 구간의 이벤트를 낸다 (앞뒤 모두)
    void scrub(f32 time, EventQueue* events, bool fireEvents);
    void seekMarker(std::string_view marker) noexcept;

    // 시간 진행 + 이벤트 (Event · AudioCue · 중첩 타임라인)
    void advance(f32 dt, EventQueue* events = nullptr, const EventPolicy& policy = {});
    // 지금 시각의 값 → output()
    void evaluate();
    [[nodiscard]] const TimelineOutput& output() const noexcept { return m_out; }

    [[nodiscard]] f32 time() const noexcept; // 타임라인 시각
    [[nodiscard]] PlaybackState state() const noexcept { return m_playhead.state(); }
    [[nodiscard]] bool looping() const noexcept { return m_loop; }

private:
    [[nodiscard]] TimeRange activeRange() const noexcept;
    void configure();
    std::shared_ptr<const CompiledTimeline> m_tl;
    Playhead m_playhead;
    bool m_loop = false;
    std::vector<CurveCursor> m_cursors; // 트랙마다 (최상위만)
    TimelineOutput m_out;
};

// 한 타임라인을 시각 t 에서 평가 (중첩 포함). 커서 없이 (중첩 · 도구용)
void evaluateTimeline(const CompiledTimeline& tl, f32 t, f32 weight, u32 depth, TimelineOutput& out,
                      std::span<CurveCursor> cursors = {});
// 구간 [seg] 의 이벤트를 모은다 (중첩 포함). source = 트랙 번호 | (depth << 24)
void collectTimelineEvents(const CompiledTimeline& tl, const TimeSegment& seg, f32 weight, u32 depth,
                           const EventPolicy& policy, EventQueue& out);

} // namespace kinetoryta
