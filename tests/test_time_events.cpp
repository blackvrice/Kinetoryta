#include <doctest/doctest.h>

#include <vector>

#include <kinetoryta/event/Event.hpp>
#include <kinetoryta/time/Playhead.hpp>
#include <kinetoryta/time/Time.hpp>

using namespace kinetoryta;

namespace {

EventTrack makeTrack() {
    EventTrack t;
    t.add({NameId::of("start"), 0.f});
    t.add({NameId::of("mid"), 0.5f});
    t.add({NameId::of("end"), 1.f});
    return t;
}

std::vector<NameId> run(Playhead& ph, const EventTrack& track, std::initializer_list<f64> dts) {
    EventQueue q;
    for (f64 dt : dts) {
        collectEvents(track, ph.advance(dt), 0, 1.f, {}, q);
    }
    std::vector<NameId> names;
    for (const EventRecord& r : q.records()) {
        names.push_back(r.name);
    }
    return names;
}

const NameId S = NameId::of("start");
const NameId M = NameId::of("mid");
const NameId E = NameId::of("end");

} // namespace

TEST_CASE("Playhead: once fires each event exactly once including the start") {
    Playhead ph;
    ph.setDuration(1.0);
    ph.play();
    const auto names = run(ph, makeTrack(), {0.3, 0.3, 0.3, 0.3});
    CHECK(names == std::vector<NameId>{S, M, E});
    CHECK(ph.state() == PlaybackState::Finished);
}

TEST_CASE("Playhead: loop with large dt splits segments and never duplicates") {
    Playhead ph;
    ph.setDuration(1.0);
    ph.setLoopMode(LoopMode::Loop);
    ph.play();
    // 2.25 초 = 2 주기 + 1/4
    const auto names = run(ph, makeTrack(), {2.25});
    // 첫 주기 start mid end, 두 번째 start mid end, 세 번째 start
    CHECK(names == std::vector<NameId>{S, M, E, S, M, E, S});
    CHECK(ph.time() == doctest::Approx(0.25));
}

TEST_CASE("Playhead: same events regardless of dt granularity (fixed tick)") {
    Playhead a, b;
    for (Playhead* p : {&a, &b}) {
        p->setDuration(1.0);
        p->setLoopMode(LoopMode::Loop);
        p->play();
    }
    const auto coarse = run(a, makeTrack(), {0.7, 0.7, 0.7});
    std::vector<f64> fine(21, 0.1);
    EventQueue q;
    for (f64 dt : fine) {
        collectEvents(makeTrack(), b.advance(dt), 0, 1.f, {}, q);
    }
    std::vector<NameId> fineNames;
    for (const auto& r : q.records()) {
        fineNames.push_back(r.name);
    }
    CHECK(coarse == fineNames);
}

TEST_CASE("Playhead: ping-pong fires the turning point once") {
    Playhead ph;
    ph.setDuration(1.0);
    ph.setLoopMode(LoopMode::PingPong);
    ph.setRepeatCount(2); // 한 번 왕복
    ph.play();
    const auto names = run(ph, makeTrack(), {0.6, 0.6, 0.6, 0.6});
    CHECK(names == std::vector<NameId>{S, M, E, M, S});
    CHECK(ph.state() == PlaybackState::Finished);
}

TEST_CASE("Playhead: reverse playback orders events backwards") {
    Playhead ph;
    ph.setDuration(1.0);
    ph.setSpeed(-1.0);
    ph.play();
    CHECK(ph.time() == doctest::Approx(1.0));
    const auto names = run(ph, makeTrack(), {0.4, 0.4, 0.4});
    CHECK(names == std::vector<NameId>{E, M, S});
}

TEST_CASE("Playhead: seek does not fire events") {
    Playhead ph;
    ph.setDuration(1.0);
    ph.play();
    ph.seek(0.75);
    const auto names = run(ph, makeTrack(), {0.1});
    CHECK(names.empty());
    CHECK(ph.time() == doctest::Approx(0.85));
}

TEST_CASE("Events: range events emit begin and end, filtered by weight and category") {
    EventTrack t;
    AnimationEvent r{NameId::of("trail"), 0.2f, 0.3f};
    r.category = 2;
    t.add(r);
    TimeSegment all{0.0, 1.0, true, 0};
    EventQueue q;
    collectEvents(t, all, 7, 1.f, {}, q);
    REQUIRE(q.size() == 2);
    CHECK(q.records()[0].phase == EventPhase::Begin);
    CHECK(q.records()[1].phase == EventPhase::End);
    CHECK(q.records()[0].source == 7);
    q.clear();
    EventPolicy p;
    p.minWeight = 0.5f;
    collectEvents(t, all, 0, 0.4f, p, q);
    CHECK(q.empty());
    p = {};
    p.categoryMask = 1;
    collectEvents(t, all, 0, 1.f, p, q);
    CHECK(q.empty());
}

TEST_CASE("Time: fixed ticker accumulates, interpolates and drops excess ticks") {
    FixedTicker ticker(1.0 / 60.0, 4);
    CHECK(ticker.advance(1.0 / 120.0) == 0);
    CHECK(ticker.alpha() == doctest::Approx(0.5));
    CHECK(ticker.advance(1.0 / 120.0) == 1);
    CHECK(ticker.advance(1.0) == 4);
    CHECK(ticker.droppedTicks() > 0);
    CHECK(fixedTickTime(120, 1.0 / 60.0) == doctest::Approx(2.0));
}

TEST_CASE("Time: animation clock pause and scale") {
    AnimationClock c;
    c.setTimeScale(0.5);
    CHECK(c.advance(1.0) == doctest::Approx(0.5));
    c.setPaused(true);
    CHECK(c.advance(1.0) == doctest::Approx(0.0));
    CHECK(c.time() == doctest::Approx(0.5));
}
