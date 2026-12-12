#include <doctest/doctest.h>

#include <kinetoryta/timeline/Timeline.hpp>

using namespace kinetoryta;

namespace {

TimelineDef makeDef() {
    TimelineDef def;
    def.name = "intro";
    def.duration = 4.f;
    auto& fade = def.addTrack("fade", TrackKind::Float);
    fade.floatCurve.addKey(0.f, 0.f, KeyInterpolation::Linear);
    fade.floatCurve.addKey(2.f, 1.f, KeyInterpolation::Linear);
    auto& pos = def.addTrack("pos", TrackKind::Position);
    pos.vec3Curve.addKey(0.f, {0, 0, 0}, KeyInterpolation::Linear);
    pos.vec3Curve.addKey(4.f, {4, 0, 0}, KeyInterpolation::Linear);
    auto& ev = def.addTrack("events", TrackKind::Event);
    ev.events.add({NameId::of("boom"), 1.f});
    auto& audio = def.addTrack("audio", TrackKind::AudioCue);
    AnimationEvent cue{NameId::of("cue"), 3.f};
    cue.payload.tag = NameId::of("explosion.wav");
    audio.events.add(cue);
    auto& skel = def.addTrack("hero", TrackKind::Skeleton);
    TimelineSegment walk;
    walk.start = 1.f;
    walk.duration = 2.f;
    walk.blendIn = 0.5f;
    walk.blendOut = 0.5f;
    walk.sourceDuration = 1.f; // 1 초 클립 반복
    walk.refId = 42;
    skel.segments.push_back(walk);
    def.addMarker("climax", 3.f);
    return def;
}

} // namespace

TEST_CASE("Timeline: compile, evaluate value tracks and clip segments") {
    auto c = compileTimeline(makeDef());
    REQUIRE(c.has_value());
    TimelineInstance inst(*c);
    inst.play();
    inst.advance(1.5f);
    inst.evaluate();
    const TimelineOutput& o = inst.output();
    REQUIRE(o.floats.size() == 1);
    CHECK(o.floats[0].value == doctest::Approx(0.75f));
    REQUIRE(o.vec3s.size() == 1);
    CHECK(o.vec3s[0].value.x == doctest::Approx(1.5f));
    REQUIRE(o.clips.size() == 1);
    CHECK(o.clips[0].refId == 42);
    CHECK(o.clips[0].localTime == doctest::Approx(0.5f));
    CHECK(o.clips[0].weight == doctest::Approx(1.f));
    inst.seek(2.75f);
    inst.evaluate();
    CHECK(inst.output().clips[0].weight == doctest::Approx(0.5f)); // 페이드 아웃 중간
    CHECK(inst.output().clips[0].localTime == doctest::Approx(0.75f));
}

TEST_CASE("Timeline: events, audio cues, scrubbing and markers") {
    auto c = *compileTimeline(makeDef());
    TimelineInstance inst(c);
    inst.play();
    EventQueue q;
    inst.advance(4.f, &q);
    REQUIRE(q.size() == 2);
    CHECK(q.records()[0].name == NameId::of("boom"));
    CHECK(q.records()[1].payload.tag == NameId::of("explosion.wav"));
    CHECK(inst.state() == PlaybackState::Finished);

    q.clear();
    inst.seek(0.f);
    inst.scrub(2.f, &q, false);
    CHECK(q.empty());
    inst.scrub(0.5f, &q, true); // 뒤로 스크럽해도 지난 이벤트를 낸다
    CHECK(q.size() == 1);
    inst.seekMarker("climax");
    CHECK(inst.time() == doctest::Approx(3.f));
}

TEST_CASE("Timeline: solo, mute, groups and weights") {
    TimelineDef def = makeDef();
    const u32 g = def.addGroup("ui");
    def.groups[g].weight = 0.5f;
    def.tracks[0].group = g;
    auto c = *compileTimeline(def);
    CHECK(c->tracks()[0].weight == doctest::Approx(0.5f));
    def.tracks[1].solo = true;
    auto c2 = *compileTimeline(def);
    CHECK_FALSE(c2->tracks()[0].active);
    CHECK(c2->tracks()[1].active);
    def.tracks[1].solo = false;
    def.groups[g].muted = true;
    auto c3 = *compileTimeline(def);
    CHECK_FALSE(c3->tracks()[0].active);
}

TEST_CASE("Timeline: nested timelines propagate values and events") {
    TimelineDef child;
    child.name = "child";
    child.duration = 1.f;
    auto& f = child.addTrack("inner", TrackKind::Float);
    f.floatCurve.addKey(0.f, 10.f, KeyInterpolation::Linear);
    f.floatCurve.addKey(1.f, 20.f, KeyInterpolation::Linear);
    auto& e = child.addTrack("innerEvents", TrackKind::Event);
    e.events.add({NameId::of("tick"), 0.5f});

    TimelineDef parent;
    parent.duration = 5.f;
    parent.children.push_back(child);
    auto& n = parent.addTrack("nest", TrackKind::Nested);
    TimelineSegment seg;
    seg.start = 1.f;
    seg.duration = 3.f;
    seg.sourceDuration = 1.f; // 반복
    seg.refId = 0;
    n.segments.push_back(seg);
    auto c = compileTimeline(parent);
    REQUIRE(c.has_value());
    TimelineInstance inst(*c);
    inst.play();
    EventQueue q;
    inst.advance(5.f, &q);
    CHECK(q.size() == 3); // 1.5 · 2.5 · 3.5
    inst.seek(2.25f);
    inst.evaluate();
    REQUIRE(inst.output().floats.size() == 1);
    CHECK(inst.output().floats[0].value == doctest::Approx(12.5f));
    CHECK(inst.output().floats[0].depth == 1);
}

TEST_CASE("Timeline: loop range and playback range") {
    TimelineDef def = makeDef();
    def.playbackRange = {1.f, 3.f};
    def.loopRange = {2.f, 3.f};
    auto c = *compileTimeline(def);
    TimelineInstance inst(c);
    inst.play();
    CHECK(inst.time() == doctest::Approx(1.f));
    inst.advance(5.f);
    CHECK(inst.time() == doctest::Approx(3.f));
    inst.setLooping(true);
    inst.play();
    inst.advance(1.25f);
    CHECK(inst.time() == doctest::Approx(2.25f));
}

TEST_CASE("Timeline: invalid definitions are rejected") {
    TimelineDef a = makeDef();
    a.tracks[0].group = 9;
    CHECK_FALSE(compileTimeline(a).has_value());
    TimelineDef b = makeDef();
    b.addGroup("x", 1);
    b.addGroup("y", 0); // 순환
    CHECK_FALSE(compileTimeline(b).has_value());
    TimelineDef c = makeDef();
    c.addTrack("n", TrackKind::Nested).segments.push_back({0.f, 1.f, 0.f, 1.f, 0.f, 0.f, 0.f, 3});
    CHECK_FALSE(compileTimeline(c).has_value());
    TimelineDef d = makeDef();
    d.tracks[4].segments[0].duration = -1.f;
    CHECK_FALSE(compileTimeline(d).has_value());
}

TEST_CASE("Timeline: blending two outputs") {
    auto c = *compileTimeline(makeDef());
    TimelineInstance a(c), b(c);
    a.seek(0.f);
    b.seek(2.f);
    a.evaluate();
    b.evaluate();
    TimelineOutput out;
    blendTimelineOutputs(a.output(), b.output(), 0.5f, out);
    REQUIRE(out.floats.size() == 1);
    CHECK(out.floats[0].value == doctest::Approx(0.5f));
}
