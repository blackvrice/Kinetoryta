// 다중 스레드 평가: JobSystemExecutor 결과가 SerialExecutor 와 비트 단위로 같아야 한다 (같은 입력 · 같은 플랫폼).
#include <doctest/doctest.h>

#include <cstring>
#include <memory>
#include <vector>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/kinematics/Ik.hpp>
#include <kinetoryta/skeletal/Lod.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

namespace {
struct World {
    std::vector<AnimationPlayer> players;
    std::vector<Pose> poses;
    std::vector<std::vector<Mat4>> model, palette;
    std::vector<CharacterInstance> chars;
    std::vector<EventQueue> queues;
};

void build(World& w, const std::shared_ptr<const Skeleton>& s, const std::shared_ptr<const AnimationClip>& clip, u32 n) {
    w.players.reserve(n);
    for (u32 i = 0; i < n; ++i) {
        w.players.emplace_back(s);
        PlayOptions o;
        o.startTime = static_cast<f32>(i) * 0.013f;
        o.speed = 0.8f + static_cast<f32>(i % 5) * 0.1f;
        REQUIRE(w.players.back().play(clip, o).has_value());
        w.poses.emplace_back(*s);
        w.model.emplace_back(s->boneCount());
        w.palette.emplace_back(s->boneCount());
    }
    w.queues.resize(n);
    for (u32 i = 0; i < n; ++i) {
        CharacterInstance c;
        c.player = &w.players[i];
        c.pose = &w.poses[i];
        c.modelMatrices = w.model[i];
        c.skinningPalette = w.palette[i];
        w.chars.push_back(c);
    }
}
} // namespace

TEST_CASE("Multithread: batch evaluation matches the serial result bit for bit") {
    auto s = makeHumanoid();
    auto clip = makeWalk();
    constexpr u32 n = 257;
    World a, b;
    build(a, s, clip, n);
    build(b, s, clip, n);
    SerialExecutor serial;
    JobSystemExecutor jobs(4);
    for (int frame = 0; frame < 90; ++frame) {
        const BatchStats sa = evaluateBatch(serial, a.chars, 1.f / 60.f, a.queues, 8);
        const BatchStats sb = evaluateBatch(jobs, b.chars, 1.f / 60.f, b.queues, 8);
        CHECK(sa.evaluated == n);
        CHECK(sb.evaluated == n);
    }
    for (u32 i = 0; i < n; ++i) {
        CHECK(std::memcmp(a.palette[i].data(), b.palette[i].data(), a.palette[i].size() * sizeof(Mat4)) == 0);
        CHECK(a.queues[i].size() == b.queues[i].size());
    }
}

TEST_CASE("Multithread: parallel IK on independent poses is deterministic") {
    auto s = makeHumanoid();
    auto chain = *makeIkChain(*s, "legL", "footL");
    constexpr usize n = 512;
    std::vector<Pose> a(n, Pose(*s)), b(n, Pose(*s));
    auto solveRange = [&](std::vector<Pose>& poses, usize begin, usize end) {
        for (usize i = begin; i < end; ++i) {
            const Vec3 t{0.1f + 0.0005f * static_cast<f32>(i), 0.15f, 0.2f};
            solveTwoBone(*s, poses[i], chain.bones[0], chain.bones[1], chain.bones[2], t, {0.1f, 0.5f, 1.f}, true);
        }
    };
    solveRange(a, 0, n);
    JobSystemExecutor jobs(JobSystemExecutor::defaultWorkerCount());
    jobs.parallelFor(n, 16, [&](usize begin, usize end, u32) { solveRange(b, begin, end); });
    for (usize i = 0; i < n; ++i) {
        CHECK(std::memcmp(a[i].rotations().data(), b[i].rotations().data(), a[i].boneCount() * sizeof(Quat)) == 0);
    }
}
