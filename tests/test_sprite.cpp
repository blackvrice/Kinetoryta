#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>
#include <vector>

#include <kinetoryta/sprite/Sprite.hpp>

using namespace kinetoryta;

TEST_CASE("Sprite: grid sheet regions and UVs") {
    auto sheet = SpriteSheet::grid(7, 128, 64, 32, 32);
    REQUIRE(sheet.has_value());
    CHECK(sheet->regionCount() == 8);
    CHECK(sheet->region(5).pixels.x == doctest::Approx(32.f));
    CHECK(sheet->region(5).pixels.y == doctest::Approx(32.f));
    CHECK(sheet->region(5).uv.width == doctest::Approx(0.25f));
    CHECK_FALSE(SpriteSheet::grid(7, 16, 16, 32, 32).has_value());
}

TEST_CASE("Sprite: frame timing, loop, events and flip") {
    auto clip = std::make_shared<SpriteClip>(SpriteClip::fromRange("run", 4, 4, 10.f));
    clip->addEvent({NameId::of("step"), 0.2f});
    REQUIRE(clip->validate().has_value());
    CHECK(clip->duration() == doctest::Approx(0.4f));
    SpriteAnimator a;
    a.play(clip);
    EventQueue q;
    a.update(0.25f, &q);
    CHECK(a.drawState().frame == 2);
    CHECK(a.drawState().region == 6);
    a.update(0.4f, &q);
    CHECK(q.size() == 2);
    a.flipWithVelocity({-3, 0});
    CHECK(a.drawState().flipX);
    a.flipWithVelocity({0, 1}); // 수평 속도 없음: 유지
    CHECK(a.drawState().flipX);
}

TEST_CASE("Sprite: directional clips choose the nearest direction") {
    std::vector<std::vector<SpriteFrame>> dirs;
    for (u32 d = 0; d < 4; ++d) {
        dirs.push_back({{d * 10, 0.1f}, {d * 10 + 1, 0.1f}});
    }
    auto clip = SpriteClip::directional("walk", dirs);
    REQUIRE(clip.has_value());
    SpriteAnimator a;
    a.play(std::make_shared<SpriteClip>(*clip));
    a.setDirectionFromVector({0, 1});
    CHECK(a.drawState().direction == 1);
    CHECK(a.drawState().region == 10);
    a.setDirectionFromVector({-1, 0.1f});
    CHECK(a.drawState().direction == 2);
    dirs[1].pop_back();
    CHECK_FALSE(SpriteClip::directional("bad", dirs).has_value());
}

TEST_CASE("Sprite: controller transitions like the Sandbox animator") {
    auto idle = std::make_shared<SpriteClip>(SpriteClip::fromRange("idle", 0, 2, 4.f));
    auto walk = std::make_shared<SpriteClip>(SpriteClip::fromRange("walk", 2, 4, 8.f));
    auto attack = std::make_shared<SpriteClip>(SpriteClip::fromRange("attack", 6, 2, 10.f, LoopMode::Once));
    SpriteController c;
    const u32 sIdle = c.addState("idle", idle);
    const u32 sWalk = c.addState("walk", walk);
    const u32 sAttack = c.addState("attack", attack);
    c.addTransition({sIdle, sWalk, SpriteCondition::Moving});
    c.addTransition({sWalk, sIdle, SpriteCondition::Still});
    c.addTransition({kInvalidIndex, sAttack, SpriteCondition::Trigger, NameId::of("attack")});
    c.addTransition({sAttack, sIdle, SpriteCondition::End});
    REQUIRE(c.validate().has_value());
    c.start(sIdle);
    c.update(0.1f, {2, 0});
    CHECK(c.state() == sWalk);
    c.setTrigger(NameId::of("attack"));
    c.update(0.1f, {2, 0});
    CHECK(c.state() == sAttack);
    c.update(0.3f, {0, 0});
    c.update(0.01f, {0, 0});
    CHECK(c.state() == sIdle);

    SpriteController bad;
    bad.addState("a", idle);
    bad.addTransition({kInvalidIndex, 0, SpriteCondition::Always});
    CHECK_FALSE(bad.validate().has_value());
}

TEST_CASE("Sprite: stateless sampleAtTick matches floor(ticks * fps / rate) exactly") {
    const f32 rates[] = {1.f, 2.f, 7.f, 8.f, 10.f, 12.5f, 24.f, 30.f, 60.f};
    for (f32 fps : rates) {
        for (u32 n = 1; n <= 6; ++n) {
            std::vector<u32> regions(n);
            for (u32 i = 0; i < n; ++i) {
                regions[i] = 10 + i;
            }
            const SpriteClip loop = SpriteClip::fromRegions("l", regions, fps, LoopMode::Loop);
            const SpriteClip once = SpriteClip::fromRegions("o", regions, fps, LoopMode::Once);
            CHECK(loop.uniformFps() == fps);
            for (int tick = -3; tick < 900; ++tick) {
                const f64 e = std::max(0.0, static_cast<f64>(tick));
                const f64 x = e * static_cast<f64>(fps) / 30.0;
                const auto i = static_cast<u64>(std::floor(x));
                const SpriteSample a = loop.sampleAtTick(tick, 30.0);
                REQUIRE(a.frame == static_cast<u32>(i % n));
                REQUIRE(a.cycle == i / n);
                REQUIRE_FALSE(a.ended);
                const SpriteSample b = once.sampleAtTick(tick, 30.0);
                REQUIRE(b.frame == static_cast<u32>(std::min<u64>(i, n - 1)));
                REQUIRE(b.ended == (x >= static_cast<f64>(n)));
            }
        }
    }
    // 아주 긴 시간에도 정밀도 유지 (f64 틱)
    const SpriteClip c = SpriteClip::fromRegions("c", {0, 1, 2}, 10.f, LoopMode::Loop);
    CHECK(c.sampleAtTick(3.0e9 + 6.0, 30.0).frame == (static_cast<u64>(1.0e9) + 2u) % 3u);
}

TEST_CASE("Sprite: sampleAtTick ping-pong and non-uniform frames") {
    const SpriteClip pp = SpriteClip::fromRange("pp", 0, 4, 1.f, LoopMode::PingPong);
    const u32 expect[] = {0, 1, 2, 3, 2, 1, 0, 1, 2, 3, 2};
    for (u32 i = 0; i < 11; ++i) {
        CHECK(pp.sampleAt(i + 0.5).frame == expect[i]);
    }
    CHECK(pp.sampleAt(6.5).cycle == 1);

    const SpriteClip mixed("m", {{0, 0.1f}, {1, 0.3f}, {2, 0.1f}}, LoopMode::Once);
    CHECK(mixed.uniformFps() == 0.f);
    CHECK(mixed.sampleAt(0.05).frame == 0);
    CHECK(mixed.sampleAt(0.2).frame == 1);
    CHECK(mixed.sampleAt(0.45).frame == 2);
    CHECK_FALSE(mixed.sampleAt(0.45).ended);
    CHECK(mixed.sampleAt(0.6).ended);
    CHECK(mixed.sampleAt(0.6).frame == 2);
    const SpriteClip mixedLoop("m", {{0, 0.1f}, {1, 0.3f}, {2, 0.1f}}, LoopMode::Loop);
    CHECK(mixedLoop.sampleAt(0.5 * 3 + 0.2).frame == 1);
    CHECK(mixedLoop.sampleAt(0.5 * 3 + 0.2).cycle == 3);
}

TEST_CASE("Sprite: selectSpriteTransition is first-match in definition order") {
    const NameId jump = NameId::of("jump");
    const std::vector<SpriteTransition> ts = {
        {0, 1, SpriteCondition::Moving, {}},
        {1, 0, SpriteCondition::Still, {}},
        {kInvalidIndex, 2, SpriteCondition::Trigger, jump},
        {2, 0, SpriteCondition::End, {}},
        {kInvalidIndex, 0, SpriteCondition::Always, {}},
    };
    CHECK(selectSpriteTransition(ts, 0, 0.05f, 0.05f, false) == 1); // 경계 = Moving
    CHECK(selectSpriteTransition(ts, 0, 0.049f, 0.05f, false) == kInvalidIndex); // Any → 0 은 자기 자신이라 건너뜀
    CHECK(selectSpriteTransition(ts, 1, 0.f, 0.05f, false) == 0);
    const NameId trig[] = {jump};
    CHECK(selectSpriteTransition(ts, 1, 1.f, 0.05f, false, trig) == 2);
    CHECK(selectSpriteTransition(ts, 2, 1.f, 0.05f, false) == 0); // End 아님 → Any Always
    CHECK(selectSpriteTransition(std::span<const SpriteTransition>{}, 0, 0.f, 0.05f, true) == kInvalidIndex);
}
