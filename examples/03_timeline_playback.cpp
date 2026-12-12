// 3. Timeline Playback — 카메라 · 속성 · 이벤트 · 오디오 큐 트랙을 가진 컷신을 재생한다.
//    편집 데이터 (TimelineDef) 와 런타임 (CompiledTimeline + TimelineInstance) 이 나뉜다.
#include "common/ExampleRig.hpp"

#include <kinetoryta/timeline/Timeline.hpp>

using namespace kinetoryta;

int main() {
    TimelineDef def;
    def.name = "Intro";
    def.duration = 3.f;
    auto& fade = def.addTrack("fade", TrackKind::Float);
    fade.floatCurve.addKey(0.f, 0.f, KeyInterpolation::Linear);
    fade.floatCurve.addKey(1.f, 1.f, KeyInterpolation::Linear);
    auto& cam = def.addTrack("camera", TrackKind::Camera);
    cam.vec3Curve.addKey(0.f, Vec3{0, 2, 8});
    cam.vec3Curve.addKey(3.f, Vec3{0, 1.6f, 3});
    cam.floatCurve.addKey(0.f, 1.0f);
    cam.floatCurve.addKey(3.f, 0.7f);
    auto& cues = def.addTrack("music", TrackKind::AudioCue);
    cues.events = EventTrack({{NameId::of("Music.Start"), 0.f}, {NameId::of("Sting"), 2.f}});
    def.addMarker("TitleIn", 1.5f);

    auto compiled = compileTimeline(def);
    EXAMPLE_CHECK(compiled.has_value());
    TimelineInstance tl(*compiled);
    tl.play();
    EventQueue events;
    int cueCount = 0;
    for (int frame = 0; frame <= 180; ++frame) {
        events.clear();
        tl.advance(1.f / 60.f, &events);
        tl.evaluate();
        for (const EventRecord& e : events.records()) {
            ++cueCount;
            std::printf("t=%.3f audio cue %s\n", tl.time(), e.name == NameId::of("Sting") ? "Sting" : "Music.Start");
        }
        if (frame % 60 == 0) {
            const TimelineOutput& o = tl.output();
            std::printf("t=%.2f fade %.2f camera z %.2f fov %.2f\n", tl.time(), o.floats.empty() ? 0.f : o.floats[0].value,
                        o.cameras.empty() ? 0.f : o.cameras[0].position.z, o.cameras.empty() ? 0.f : o.cameras[0].fovRadians);
        }
    }
    EXAMPLE_CHECK(cueCount == 2);
    EXAMPLE_CHECK(tl.state() == PlaybackState::Finished);

    // 편집기 스크럽: 마커로 이동 (이벤트 없음), 뒤로 끌기 (이벤트 내기)
    tl.seekMarker("TitleIn");
    tl.evaluate();
    std::printf("scrubbed to marker: t=%.2f fade %.2f\n", tl.time(), tl.output().floats[0].value);
    events.clear();
    tl.scrub(0.f, &events, true);
    std::printf("scrub back fired %zu events\n", events.size());
    return 0;
}
