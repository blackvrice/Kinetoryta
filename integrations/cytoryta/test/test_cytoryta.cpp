// Cytoryta 어댑터 시험 — 실제 Cytoryta 0.1 World · Scheduler 로 캐릭터를 갱신한다.
#include <doctest/doctest.h>

#include "SkeletalFixtures.hpp"

#include <cstring>

#include <kinetoryta_integration/cytoryta/CytorytaAnimation.hpp>

#include <axiontela/task/JobSystem.hpp>

using namespace kinetoryta;
namespace kc = kinetoryta::integration::cytoryta;

namespace {
struct Scene {
    cytoryta::World world;
    cytoryta::Scheduler scheduler;
    std::vector<cytoryta::EntityId> entities;
    Scene(u32 n, bool lodOnOdd) {
        auto s = testing::makeHumanoid();
        auto walk = testing::makeWalk();
        for (u32 i = 0; i < n; ++i) {
            const cytoryta::EntityId e = world.create();
            kc::AnimationPlayerComponent& p = kc::addAnimatedCharacter(world, e, s);
            PlayOptions o;
            o.startTime = 0.01f * static_cast<f32>(i);
            REQUIRE(p.player.play(walk, o).has_value());
            if (lodOnOdd && (i % 2) == 1) {
                world.emplace<kc::AnimationLODComponent>(e, kc::AnimationLODComponent{4, i % 4});
            }
            entities.push_back(e);
        }
        REQUIRE(kc::registerAnimationSystems(scheduler).has_value());
        REQUIRE(scheduler.initialize(world).has_value());
    }
    u64 run(u32 ticks, axiontela::JobSystem* jobs) {
        u64 events = 0;
        for (u32 t = 0; t < ticks; ++t) {
            cytoryta::RunInfo info;
            info.tick = t;
            info.deltaSeconds = 1.0 / 60.0;
            info.jobs = jobs;
            REQUIRE(scheduler.update(world, info).has_value());
            for (cytoryta::EntityId e : entities) {
                events += world.get<kc::AnimationEventsComponent>(e).events.size();
            }
        }
        return events;
    }
};
} // namespace

TEST_CASE("Cytoryta: animation systems update players, root motion and skinning palettes") {
    Scene serial(64, false), parallel(64, false);
    const u64 e1 = serial.run(120, nullptr);
    axiontela::JobSystem jobs(3);
    const u64 e2 = parallel.run(120, &jobs);
    CHECK(e1 == e2);
    CHECK(e1 >= 64 * 3); // 2 초 동안 걸음 이벤트 (1 초 클립에 2 개)
    for (usize i = 0; i < serial.entities.size(); ++i) {
        const auto& a = serial.world.get<kc::SkinningPaletteComponent>(serial.entities[i]).palette;
        const auto& b = parallel.world.get<kc::SkinningPaletteComponent>(parallel.entities[i]).palette;
        REQUIRE(a.size() == b.size());
        CHECK(std::memcmp(a.data(), b.data(), sizeof(Mat4) * a.size()) == 0); // Worker 수와 무관
    }
    const auto& rm = serial.world.get<kc::RootMotionComponent>(serial.entities[0]);
    CHECK(rm.accumulated.position.z == doctest::Approx(-3.0f).epsilon(0.02)); // 1.5 m/s × 2 s
}

TEST_CASE("Cytoryta: LOD skips evaluation but keeps every event") {
    Scene full(16, false), lod(16, true);
    u64 a = full.run(240, nullptr);
    u64 b = lod.run(240, nullptr);
    CHECK(b <= a); // 아직 밀린 dt 가 있을 수 있다 (최대 interval-1 틱)
    // 밀린 시간을 흘려보낸다: 간격을 1 로 바꾸고 dt 0 으로 한 틱 → 남은 이벤트가 모두 나온다
    for (cytoryta::EntityId e : lod.entities) {
        if (auto* l = lod.world.tryWrite<kc::AnimationLODComponent>(e)) {
            l->updateInterval = 1;
        }
    }
    auto flush = [](Scene& sc, u64 tick) {
        cytoryta::RunInfo info;
        info.tick = tick;
        info.deltaSeconds = 0.0;
        REQUIRE(sc.scheduler.update(sc.world, info).has_value());
        u64 n = 0;
        for (cytoryta::EntityId e : sc.entities) {
            n += sc.world.get<kc::AnimationEventsComponent>(e).events.size();
        }
        return n;
    };
    a += flush(full, 240);
    b += flush(lod, 240);
    CHECK(a == b);
    for (usize i = 1; i < 16; i += 2) {
        const auto& ra = full.world.get<kc::RootMotionComponent>(full.entities[i]).accumulated.position.z;
        const auto& rb = lod.world.get<kc::RootMotionComponent>(lod.entities[i]).accumulated.position.z;
        CHECK(rb == doctest::Approx(ra).epsilon(0.02)); // 마지막 묶음이 아직 밀려 있을 수 있다
    }
}

TEST_CASE("Cytoryta: IK system reaches its goal after the animation update") {
    Scene scene(1, false);
    const auto& s = *scene.world.get<kc::SkeletonComponent>(scene.entities[0]).skeleton;
    kc::IKComponent ik;
    kc::TwoBoneIkGoal g;
    g.upper = *s.findBone("legL");
    g.mid = *s.findBone("shinL");
    g.end = *s.findBone("footL");
    g.target = {0.1f, 0.2f, -0.1f};
    g.pole = {0.1f, 0.5f, -1.f};
    ik.goals.push_back(g);
    scene.world.emplace<kc::IKComponent>(scene.entities[0], std::move(ik));
    scene.run(3, nullptr);
    const auto& pose = scene.world.get<kc::PoseComponent>(scene.entities[0]);
    const Vec4 c = pose.model[*s.findBone("footL")].columns[3];
    const Vec3 foot{c.x, c.y, c.z};
    CHECK(length(foot - g.target) < 1e-3f);
    CHECK(scene.world.get<kc::IKComponent>(scene.entities[0]).goals[0].lastResult.reachable);
}
