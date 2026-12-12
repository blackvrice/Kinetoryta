#include <doctest/doctest.h>

#include <vector>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/core/Executor.hpp>
#include <kinetoryta/player/AnimationPlayer.hpp>
#include <kinetoryta/skeletal/Lod.hpp>
#include <kinetoryta/skeletal/RootMotion.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

TEST_CASE("Player: play, loop events and completion") {
    auto s = makeHumanoid();
    auto walk = makeWalk();
    AnimationPlayer p(s);
    REQUIRE(p.play(walk).has_value());
    EventQueue q;
    for (int i = 0; i < 20; ++i) {
        p.update(0.1f, &q); // 2 초 = 2 주기
    }
    u32 left = 0, right = 0, loops = 0;
    for (const auto& r : q.records()) {
        left += r.name == NameId::of("FootstepL");
        right += r.name == NameId::of("FootstepR");
        loops += r.name == kAnimationLoopEvent;
    }
    CHECK(left == 3); // 0, 1, 2 초 (재생 시작 포함)
    CHECK(right == 2);
    CHECK(loops == 2);

    PlayOptions once;
    once.useClipLoop = false;
    once.loop = LoopMode::Once;
    int completed = 0;
    p.onComplete([&](const AnimationClip& c) {
        CHECK(c.name() == "Walk");
        ++completed;
    });
    REQUIRE(p.play(walk, once).has_value());
    q.clear();
    p.update(0.6f, &q);
    p.update(0.6f, &q);
    CHECK(p.state() == PlaybackState::Finished);
    CHECK(completed == 1);
    bool sawComplete = false;
    for (const auto& r : q.records()) {
        sawComplete = sawComplete || r.name == kAnimationCompleteEvent;
    }
    CHECK(sawComplete);
}

TEST_CASE("Player: crossfade weights sum to one and old slot is dropped") {
    auto s = makeHumanoid();
    auto walk = makeWalk(1.f, 1.5f, "Walk");
    auto run = makeWalk(0.6f, 4.f, "Run");
    AnimationPlayer p(s);
    REQUIRE(p.play(walk).has_value());
    p.update(0.3f);
    CrossFadeOptions f;
    f.duration = 0.5f;
    f.sync = CrossFadeSync::NormalizedTime;
    REQUIRE(p.crossFade(run, f).has_value());
    CHECK(p.normalizedTime() == doctest::Approx(0.3f).epsilon(1e-3));
    p.update(0.25f);
    CHECK(p.fading());
    CHECK(p.slotWeight(0) + p.slotWeight(1) == doctest::Approx(1.f));
    CHECK(p.slotWeight(1) == doctest::Approx(0.5f));
    Pose pose(*s);
    p.evaluate(pose);
    p.update(0.3f);
    CHECK_FALSE(p.fading());
    CHECK(p.currentClip() == run.get());
}

TEST_CASE("Player: crossfade event policy filters the fading-out clip") {
    auto s = makeHumanoid();
    auto a = makeWalk(1.f, 1.f, "A");
    auto b = makeWalk(1.f, 1.f, "B");
    AnimationPlayer p(s);
    EventPolicy pol;
    pol.minWeight = 0.5f;
    p.setEventPolicy(pol);
    REQUIRE(p.play(a).has_value());
    p.update(0.4f);
    REQUIRE(p.crossFade(b, 0.2f).has_value());
    EventQueue q;
    p.update(0.15f, &q); // A 가 0.55 → FootstepR (0.5) 지만 A 의 가중치 0.25 → 걸러진다
    for (const auto& r : q.records()) {
        CHECK(r.weight >= 0.5f);
    }
}

TEST_CASE("Player: root motion delta and in-place pose") {
    auto s = makeHumanoid();
    auto walk = makeWalk(1.f, 1.5f);
    AnimationPlayer p(s);
    REQUIRE(p.play(walk).has_value());
    RootMotionAccumulator acc;
    Pose pose(*s);
    for (int i = 0; i < 30; ++i) {
        p.update(1.f / 30.f);
        acc.apply(p.rootMotionDelta());
        p.evaluate(pose);
        const Vec3 hips = pose.translations()[*s->findBone("hips")];
        CHECK(hips.z == doctest::Approx(0.f).epsilon(1e-4)); // 제자리
    }
    // 1 초에 -Z 로 1.5 m (반복 경계를 지나도 튀지 않는다)
    CHECK(acc.position.z == doctest::Approx(-1.5f).epsilon(1e-3));
    for (int i = 0; i < 30; ++i) {
        p.update(1.f / 30.f);
        acc.apply(p.rootMotionDelta());
    }
    CHECK(acc.position.z == doctest::Approx(-3.f).epsilon(1e-3));
}

TEST_CASE("RootMotion: reverse playback yields negative motion; yaw extraction") {
    auto s = makeHumanoid();
    auto walk = makeWalk(1.f, 2.f);
    auto bind = *ClipBinding::create(*s, *walk);
    RootMotionExtractor ex(*walk, *bind, *s);
    REQUIRE(ex.valid());
    CHECK(ex.delta(0.f, 0.5f).translation.z == doctest::Approx(-1.f));
    CHECK(ex.delta(0.5f, 0.f).translation.z == doctest::Approx(1.f));
    CHECK(yawOf(fromAxisAngle({0, 1, 0}, 0.6f)) == doctest::Approx(0.6f));
    RootMotionDelta turn{{0, 0, -1}, fromAxisAngle({0, 1, 0}, kHalfPi)};
    RootMotionAccumulator acc;
    acc.apply(turn);
    acc.apply(turn); // 두 번째 전진은 왼쪽 (-X) 으로
    CHECK(acc.position.x == doctest::Approx(-1.f).epsilon(1e-4));
    CHECK(acc.position.z == doctest::Approx(-1.f).epsilon(1e-4));
}

TEST_CASE("Player: invalid inputs return errors instead of crashing") {
    auto s = makeHumanoid();
    AnimationPlayer p(s);
    CHECK_FALSE(p.play(nullptr).has_value());
    AnimationPlayer noSkel;
    CHECK_FALSE(noSkel.play(makeWalk()).has_value());
    auto other = makeChain(4);
    // 루트 모션 뼈가 골격에 없으면 바인딩이 실패한다
    CHECK_FALSE(ClipBinding::create(*other, *makeWalk()).has_value());
    ClipBuilder cb("plain");
    cb.addTranslationKey("bone1", 0.f, {0, 1, 0});
    auto plain = *cb.build();
    auto wrongBinding = *ClipBinding::create(*other, *plain);
    CHECK_FALSE(p.play(plain, {}, wrongBinding).has_value()); // 다른 골격의 바인딩
}

TEST_CASE("LOD: decisions, budget and batch evaluation keep events") {
    LodSettings set;
    set.levels = {{10.f, 1, 0xFFFF}, {30.f, 2, 3}, {1e9f, 4, 2}};
    CHECK(decideLod(set, {5.f, true, 1.f}, 0, 0).evaluatePose);
    const LodDecision far = decideLod(set, {50.f, true, 1.f}, 1, 0);
    CHECK(far.level == 2);
    CHECK_FALSE(far.evaluatePose);
    set.invisible = InvisibleUpdate::Skip;
    CHECK_FALSE(decideLod(set, {1.f, false, 1.f}, 0, 0).evaluatePose);

    std::vector<LodInput> in{{1.f, true, 1.f}, {100.f, true, 1.f}, {5.f, true, 10.f}};
    std::vector<u8> wants{1, 1, 1};
    std::vector<u32> since{0, 50, 0};
    std::vector<u32> sel;
    CHECK(selectByBudget(in, wants, since, 2, sel) == 2);
    CHECK(sel[0] == 2);

    auto s = makeHumanoid();
    auto walk = makeWalk();
    constexpr usize n = 64;
    std::vector<AnimationPlayer> players(n, AnimationPlayer(s));
    std::vector<Pose> poses(n, Pose(*s));
    std::vector<std::vector<Mat4>> model(n, std::vector<Mat4>(s->boneCount()));
    std::vector<std::vector<Mat4>> palette(n, std::vector<Mat4>(s->boneCount()));
    std::vector<CharacterInstance> chars(n);
    std::vector<EventQueue> queues(n);
    for (usize i = 0; i < n; ++i) {
        REQUIRE(players[i].play(walk).has_value());
        chars[i] = {&players[i], &poses[i], model[i], palette[i], nullptr, i % 2 == 0};
    }
    JobSystemExecutor exec(3);
    const BatchStats st = evaluateBatch(exec, chars, 0.6f, queues);
    CHECK(st.updated == n);
    CHECK(st.evaluated == n / 2);
    for (usize i = 0; i < n; ++i) {
        CHECK(queues[i].size() == 2); // FootstepL(0) · FootstepR(0.5) — 포즈 평가 여부와 무관
    }
    // 병렬 결과 = 직렬 결과
    AnimationPlayer ref(s);
    REQUIRE(ref.play(walk).has_value());
    ref.update(0.6f);
    Pose rp(*s);
    ref.evaluate(rp);
    for (u32 b = 0; b < s->boneCount(); ++b) {
        CHECK(approxEqual(rp.local(b), poses[0].local(b), 1e-6f));
    }
}
