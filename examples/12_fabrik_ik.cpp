// 12. FABRIK IK — 여러 마디 사슬 (꼬리 · 로봇 팔). CCD · 자코비안 (DLS) 과 비교, 관절 제한 · 반복 한계 · 수렴 기준.
//     로봇 하드웨어 제어 · 안전 제어는 범위 밖 — 운동학 계산만 한다.
#include "common/ExampleRig.hpp"

#include <vector>

#include <kinetoryta/kinematics/Ik.hpp>

using namespace kinetoryta;

int main() {
    SkeletonBuilder b;
    for (u32 i = 0; i < 8; ++i) {
        b.addBone("j" + std::to_string(i), i == 0 ? kNoParent : i - 1,
                  Transform::fromTranslation({0, i == 0 ? 0.f : 0.25f, 0}));
    }
    auto s = *b.build();
    const IkChain chain = *makeIkChain(*s, "j0", "j7");
    const Vec3 target{0.8f, 1.f, 0.4f};
    IkSettings st;
    st.maxIterations = 32;
    st.tolerance = 1e-3f;
    Pose pose(*s);
    for (auto [name, algo] : {std::pair{"FABRIK", IkAlgorithm::Fabrik}, std::pair{"CCD", IkAlgorithm::Ccd},
                              std::pair{"Jacobian DLS", IkAlgorithm::JacobianDls}}) {
        pose.setRest(*s);
        const IkResult r = solveIk(algo, *s, pose, chain, target, st);
        const Vec3 tip = endEffector(*s, pose, chain).translation;
        std::printf("%-13s converged %d in %2u iterations, error %.5f m, tip (%.3f, %.3f, %.3f)\n", name, r.converged,
                    r.iterations, r.error, tip.x, tip.y, tip.z);
        EXAMPLE_CHECK(r.converged && length(tip - target) <= st.tolerance * 1.01f);
    }
    // 관절 제한: 모든 관절을 X 축 경첩 ±0.4 rad 로 — 목표가 평면 밖이면 수렴하지 않고 최선을 돌려준다
    const std::vector<JointLimit> limits(chain.size(), JointLimit{JointLimitType::Hinge, {1, 0, 0}, -0.4f, 0.4f});
    st.limits = limits;
    pose.setRest(*s);
    const IkResult r = solveFabrik(*s, pose, chain, {0.f, 1.2f, 0.9f}, st);
    std::printf("hinge-limited FABRIK: converged %d, error %.4f m\n", r.converged, r.error);
    for (u32 i = 1; i < chain.size(); ++i) {
        EXAMPLE_CHECK(toAxisAngle(pose.rotations()[chain.bones[i]]).angle <= 0.4f + 1e-3f);
    }
    return 0;
}
