// 10. Blend Space — 1D (Idle ↔ Walk ↔ Run, 속도) · 2D (이동 방향, 들로네 삼각분할 무게중심 좌표).
#include "common/ExampleRig.hpp"

#include <array>

#include <kinetoryta/blend/Blend.hpp>

using namespace kinetoryta;

int main() {
    BlendSpace1D speed;
    speed.addSample(0.f);   // Idle
    speed.addSample(1.5f);  // Walk
    speed.addSample(4.f);   // Run
    EXAMPLE_CHECK(speed.build().has_value());
    const char* names1[] = {"Idle", "Walk", "Run"};
    std::array<BlendSample, 2> w1{};
    for (f32 v : {0.f, 0.75f, 1.5f, 2.75f, 4.f, 6.f}) {
        const u32 n = speed.evaluate(v, w1);
        std::printf("speed %.2f:", v);
        for (u32 i = 0; i < n; ++i) {
            std::printf(" %s %.2f", names1[w1[i].index], w1[i].weight);
        }
        std::printf("\n");
    }

    BlendSpace2D dir;
    const char* names2[] = {"Idle", "Fwd", "Back", "Left", "Right"};
    dir.addSample({0, 0});
    dir.addSample({0, 1});
    dir.addSample({0, -1});
    dir.addSample({-1, 0});
    dir.addSample({1, 0});
    EXAMPLE_CHECK(dir.build().has_value());
    std::printf("2D blend space: %zu triangles\n", dir.triangles().size());
    std::array<BlendSample, 3> w2{};
    for (Vec2 p : {Vec2{0.5f, 0.5f}, Vec2{-0.3f, 0.8f}, Vec2{2.f, 0.f}}) {
        const u32 n = dir.evaluate(p, w2);
        f32 sum = 0.f;
        std::printf("dir (%.1f, %.1f):", p.x, p.y);
        for (u32 i = 0; i < n; ++i) {
            std::printf(" %s %.2f", names2[w2[i].index], w2[i].weight);
            sum += w2[i].weight;
        }
        std::printf("\n");
        EXAMPLE_CHECK(std::abs(sum - 1.f) < 1e-4f);
    }

    // 포즈까지: 걷기 · 달리기 주기 동기화 (정규화 시간 공유)
    auto s = example::makeHumanoid();
    auto walk = example::makeWalk("Walk", 1.f, 1.5f, 0.4f);
    auto run = example::makeWalk("Run", 0.7f, 4.f, 0.8f);
    auto bw = *ClipBinding::create(*s, *walk);
    auto br = *ClipBinding::create(*s, *run);
    const BlendSpaceClip clips[] = {{walk.get(), bw.get()}, {run.get(), br.get()}};
    const BlendSample weights[] = {{0, 0.5f}, {1, 0.5f}};
    const f32 durations[] = {walk->duration(), run->duration()};
    std::printf("synced cycle duration %.3f s\n", syncedDuration(weights, durations));
    Pose scratch(*s), out(*s);
    PoseAccumulator acc;
    sampleBlendSpace(clips, weights, 0.25f, *s, scratch, acc, out);
    const f32 leg = toAxisAngle(out.rotations()[*s->findBone("legL")]).angle;
    std::printf("legL at 25%% of the blended cycle: %.3f rad (walk 0.4, run 0.8)\n", leg);
    EXAMPLE_CHECK(leg > 0.55f && leg < 0.65f);
    return 0;
}
