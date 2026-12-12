// 11. Two-Bone IK — 팔 (어깨 → 팔꿈치 → 손) 을 목표로. 극 벡터 · 도달 불가 · 가중치.
#include "common/ExampleRig.hpp"

#include <vector>

#include <kinetoryta/kinematics/Ik.hpp>

using namespace kinetoryta;

int main() {
    auto s = example::makeHumanoid();
    const BoneIndex arm = *s->findBone("armL"), fore = *s->findBone("foreArmL"), hand = *s->findBone("handL");
    const IkChain chain = *makeIkChain(*s, arm, hand);
    Pose pose(*s);
    const Vec3 pole{0.4f, 1.2f, 0.5f}; // 팔꿈치가 뒤 (+Z) 로

    struct Case {
        const char* label;
        Vec3 target;
        f32 weight;
    };
    for (const Case& c : {Case{"reachable", {0.5f, 1.3f, -0.2f}, 1.f}, Case{"half weight", {0.5f, 1.3f, -0.2f}, 0.5f},
                          Case{"unreachable", {3.f, 1.4f, 0.f}, 1.f}}) {
        pose.setRest(*s);
        const IkResult r = solveTwoBone(*s, pose, arm, fore, hand, c.target, pole, true, c.weight);
        const Vec3 tip = endEffector(*s, pose, chain).translation;
        std::printf("%-12s reachable %d converged %d error %.4f m, hand (%.3f, %.3f, %.3f)\n", c.label, r.reachable,
                    r.converged, r.error, tip.x, tip.y, tip.z);
        if (c.weight == 1.f && r.reachable) {
            EXAMPLE_CHECK(length(tip - c.target) < 1e-3f);
        }
        if (!r.reachable) {
            // 도달 불가: 팔을 목표 쪽으로 곧게 편다 (NaN · 튐 없음). 어깨 (0.2, 1.6, 0) 에서 팔 길이 0.55 m
            std::vector<Transform> model(s->boneCount());
            computeModelTransforms(*s, pose, model);
            const Vec3 shoulder = model[arm].translation;
            std::printf("             straightened arm length %.3f m\n", length(tip - shoulder));
            EXAMPLE_CHECK(std::isfinite(tip.x) && std::abs(length(tip - shoulder) - 0.55f) < 1e-3f);
        }
    }
    // 발 IK (지면 높이 보정) — 무릎은 앞 (-Z)
    const BoneIndex leg = *s->findBone("legL"), shin = *s->findBone("shinL"), foot = *s->findBone("footL");
    pose.setRest(*s);
    const IkResult r = solveTwoBone(*s, pose, leg, shin, foot, {0.1f, 0.15f, 0.f}, {0.1f, 0.5f, -1.f}, true);
    const Vec3 f = endEffector(*s, pose, *makeIkChain(*s, leg, foot)).translation;
    std::printf("foot on a 0.15 m step: (%.3f, %.3f, %.3f), converged %d\n", f.x, f.y, f.z, r.converged);
    EXAMPLE_CHECK(std::abs(f.y - 0.15f) < 1e-3f);
    return 0;
}
