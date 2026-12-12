// 7. Animation Blending — 선형 혼합 · 교차 페이드 · 상체 마스크 레이어 (걸으며 공격) · 가산 (additive) 레이어.
#include "common/ExampleRig.hpp"

#include <kinetoryta/blend/Blend.hpp>
#include <kinetoryta/player/AnimationPlayer.hpp>

using namespace kinetoryta;

f32 angleX(Quat q) {
    const AxisAngle aa = toAxisAngle(q);
    return aa.angle * (aa.axis.x < 0.f ? -1.f : 1.f);
}

int main() {
    auto s = example::makeHumanoid();
    auto walk = example::makeWalk();
    auto attack = example::makePoseClip("Attack", "armR", {1, 0, 0}, -1.2f);
    auto lean = example::makePoseClip("Lean", "spine", {1, 0, 0}, 0.2f);
    const BoneIndex armR = *s->findBone("armR"), legL = *s->findBone("legL"), spine = *s->findBone("spine");

    Pose walkPose(*s), attackPose(*s), leanPose(*s), out(*s);
    sampleClip(*walk, **ClipBinding::create(*s, *walk), 0.25f, walkPose);
    sampleClip(*attack, **ClipBinding::create(*s, *attack), 0.f, attackPose);
    sampleClip(*lean, **ClipBinding::create(*s, *lean), 0.f, leanPose);

    // 1) 선형 혼합 (최단 호 slerp/nlerp)
    blendPoses(walkPose, attackPose, 0.5f, out);
    std::printf("linear 50%%: armR %.3f rad\n", angleX(out.rotations()[armR]));

    // 2) 상체 마스크 레이어: 다리는 걷기, 팔은 공격
    const BoneMask upper = BoneMask::fromBranch(*s, "chest");
    out = walkPose;
    Pose additive(*s), rest(*s);
    makeAdditivePose(leanPose, rest, additive); // 기준 자세 = rest
    const PoseLayer layers[] = {{&attackPose, 1.f, LayerBlendMode::Override, &upper},
                                {&additive, 1.f, LayerBlendMode::Additive, nullptr}};
    applyLayers(out, layers);
    std::printf("layered: legL %.3f (walk), armR %.3f (attack), spine %.3f (additive lean)\n",
                angleX(out.rotations()[legL]), angleX(out.rotations()[armR]), angleX(out.rotations()[spine]));
    EXAMPLE_CHECK(std::abs(angleX(out.rotations()[legL]) - angleX(walkPose.rotations()[legL])) < 1e-5f);
    EXAMPLE_CHECK(std::abs(angleX(out.rotations()[armR]) + 1.2f) < 1e-4f);
    EXAMPLE_CHECK(std::abs(angleX(out.rotations()[spine]) - 0.2f) < 1e-4f);

    // 3) 가중 누적 (가중치 합으로 정규화)
    PoseAccumulator acc;
    acc.begin(s->boneCount());
    acc.add(walkPose, 3.f);
    acc.add(attackPose, 1.f);
    acc.finish(out);
    std::printf("weighted 3:1 armR %.3f rad\n", angleX(out.rotations()[armR]));

    // 4) 교차 페이드 (플레이어): 0.3 초 동안 걷기 → 공격
    AnimationPlayer player(s);
    EXAMPLE_CHECK(player.play(walk).has_value());
    player.update(0.5f);
    EXAMPLE_CHECK(player.crossFade(attack, 0.3f).has_value());
    for (int i = 0; i < 4; ++i) {
        player.update(0.1f);
        player.evaluate(out);
        std::printf("crossfade t+%.1f: armR %.3f, fading %d\n", 0.1f * static_cast<f32>(i + 1), angleX(out.rotations()[armR]),
                    player.fading());
    }
    EXAMPLE_CHECK(!player.fading());
    return 0;
}
