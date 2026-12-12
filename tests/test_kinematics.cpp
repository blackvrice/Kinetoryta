#include <doctest/doctest.h>

#include <array>
#include <vector>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/kinematics/Ik.hpp>
#include <kinetoryta/skeletal/Skeletal2D.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

namespace {
// 팔: shoulder(0,0,0) → elbow(1,0,0) → wrist(2,0,0), 살짝 굽힘
std::shared_ptr<const Skeleton> makeArm() {
    SkeletonBuilder b;
    b.addBone("shoulder", "", {});
    b.addBone("elbow", "shoulder", Transform::fromTranslation({1, 0, 0}));
    b.addBone("wrist", "elbow", Transform::fromTranslation({1, 0, 0}));
    return *b.build();
}
} // namespace

TEST_CASE("FK: chain transforms and end effector") {
    auto s = makeChain(4);
    Pose p(*s);
    p.rotations()[1] = fromAxisAngle({0, 0, 1}, kHalfPi);
    auto chain = makeIkChain(*s, 0, 3);
    REQUIRE(chain.has_value());
    CHECK(chain->size() == 4);
    const Transform e = endEffector(*s, p, *chain);
    CHECK(approxEqual(e.translation, Vec3{-2, 1, 0}, 1e-5f));
    CHECK_FALSE(makeIkChain(*s, 3, 0).has_value()); // 뿌리가 끝의 조상이 아니다
}

TEST_CASE("IK: two-bone reaches reachable targets and honours the pole") {
    auto s = makeArm();
    for (Vec3 target : {Vec3{1.2f, 1.f, 0.f}, Vec3{0.5f, -1.2f, 0.4f}, Vec3{1.f, 0.f, 1.f}, Vec3{1.9f, 0.1f, 0.f}}) {
        Pose p(*s);
        p.rotations()[1] = fromAxisAngle({0, 0, 1}, 0.2f);
        const IkResult r = solveTwoBone(*s, p, 0, 1, 2, target, {1, 0, -1}, true);
        CAPTURE(target.x);
        CHECK(r.reachable);
        CHECK(r.converged);
        CHECK(r.error < 1e-3f);
        // 뼈 길이 유지
        std::vector<Transform> m(3);
        computeModelTransforms(*s, p, m);
        CHECK(length(m[1].translation - m[0].translation) == doctest::Approx(1.f).epsilon(1e-4));
        CHECK(length(m[2].translation - m[1].translation) == doctest::Approx(1.f).epsilon(1e-4));
    }
    // 극 벡터: 팔꿈치가 -Z 쪽
    Pose p(*s);
    p.rotations()[1] = fromAxisAngle({0, 1, 0}, 0.3f);
    solveTwoBone(*s, p, 0, 1, 2, {1.5f, 0, 0}, {0.75f, 0, -2}, true);
    std::vector<Transform> m(3);
    computeModelTransforms(*s, p, m);
    CHECK(m[1].translation.z < -0.1f);
}

TEST_CASE("IK: unreachable target stretches toward it without NaN") {
    auto s = makeArm();
    Pose p(*s);
    p.rotations()[1] = fromAxisAngle({0, 0, 1}, 0.4f);
    const IkResult r = solveTwoBone(*s, p, 0, 1, 2, {0, 10, 0}, {}, false);
    CHECK_FALSE(r.reachable);
    CHECK_FALSE(r.converged);
    std::vector<Transform> m(3);
    computeModelTransforms(*s, p, m);
    CHECK(isFinite(m[2].translation));
    CHECK(m[2].translation.y > 1.9f);
}

TEST_CASE("IK: CCD, FABRIK and Jacobian converge on a long chain") {
    auto s = makeChain(6); // 길이 5
    auto chain = *makeIkChain(*s, 0, 5);
    const Vec3 target{2.f, 3.f, 1.f};
    for (IkAlgorithm a : {IkAlgorithm::Ccd, IkAlgorithm::Fabrik, IkAlgorithm::JacobianDls, IkAlgorithm::JacobianTranspose}) {
        Pose p(*s);
        for (u32 i = 1; i < 6; ++i) {
            p.rotations()[i] = fromAxisAngle({0, 0, 1}, 0.1f);
        }
        IkSettings st;
        st.maxIterations = 64;
        st.tolerance = 1e-2f;
        const IkResult r = solveIk(a, *s, p, chain, target, st);
        CAPTURE(static_cast<int>(a));
        CHECK(r.reachable);
        CHECK(r.converged);
        CHECK(length(endEffector(*s, p, chain).translation - target) < 2e-2f);
        for (u32 i = 0; i < 6; ++i) {
            CHECK(isNormalized(p.rotations()[i]));
        }
    }
}

TEST_CASE("IK: weight blends with the original pose; joint limits clamp") {
    auto s = makeChain(3);
    auto chain = *makeIkChain(*s, 0, 2);
    Pose orig(*s);
    Pose half(*s);
    IkSettings st;
    st.weight = 0.f;
    solveFabrik(*s, half, chain, {1, 1, 0}, st);
    for (u32 i = 0; i < 3; ++i) {
        CHECK(sameRotation(half.rotations()[i], orig.rotations()[i]));
    }
    // 경첩: Z 축 둘레 [0, 0.5] 만
    std::array<JointLimit, 3> limits{};
    for (auto& l : limits) {
        l.type = JointLimitType::Hinge;
        l.axis = {0, 0, 1};
        l.minAngle = 0.f;
        l.maxAngle = 0.5f;
    }
    IkSettings lim;
    lim.limits = limits;
    lim.maxIterations = 32;
    Pose p(*s);
    solveCcd(*s, p, chain, {-1.5f, 0.5f, 0.3f}, lim);
    for (u32 i = 0; i < 3; ++i) {
        const AxisAngle aa = toAxisAngle(p.rotations()[i]);
        CHECK(aa.angle <= 0.5f + 1e-3f);
        if (aa.angle > 1e-3f) {
            CHECK(std::abs(aa.axis.z) == doctest::Approx(1.f).epsilon(1e-3));
        }
    }
    JointLimit cone;
    cone.type = JointLimitType::Cone;
    cone.axis = {0, 1, 0};
    cone.maxSwing = 0.3f;
    const Quat q = applyJointLimit(cone, fromAxisAngle({1, 0, 0}, 1.f), Quat{});
    CHECK(toAxisAngle(q).angle == doctest::Approx(0.3f).epsilon(1e-3));
}

TEST_CASE("IK: target position limit and multi-chain") {
    auto s = makeHumanoid();
    auto left = *makeIkChain(*s, "armL", "handL");
    auto right = *makeIkChain(*s, "armR", "handR");
    PositionLimit box;
    box.max = {10, 1.5f, 10};
    Pose p(*s);
    IkSettings st;
    st.targetLimit = &box;
    st.maxIterations = 32;
    solveFabrik(*s, p, left, {0.5f, 3.f, 0.f}, st);
    CHECK(endEffector(*s, p, left).translation.y <= 1.5f + 1e-2f);

    std::array<IkTask, 2> tasks{IkTask{&left, {0.6f, 1.3f, 0.2f}}, IkTask{&right, {-0.6f, 1.3f, 0.2f}}};
    const MultiChainResult mr = solveMultiChain(*s, p, tasks, 4, IkSettings{64, 1e-2f});
    CHECK(mr.converged == 2);
}

TEST_CASE("2D: transform helpers and mesh deformation") {
    const Transform2D parent{{1, 0}, kHalfPi, {2, 2}};
    const Transform2D local{{1, 0}, 0.f, {1, 1}};
    const Transform2D w = combine2D(parent, local);
    CHECK(w.position.x == doctest::Approx(1.f).epsilon(1e-5));
    CHECK(w.position.y == doctest::Approx(2.f));
    const Transform2D back = toTransform2D(toTransform3D(w));
    CHECK(back.rotation == doctest::Approx(w.rotation));
    CHECK(transformPoint2D(parent, {1, 0}).y == doctest::Approx(2.f));

    auto s = makeChain(2);
    Pose p(*s);
    p.rotations()[1] = fromAxisAngle({0, 0, 1}, kHalfPi);
    std::vector<Mat4> model(2), pal(2);
    computeModelMatrices(*s, p, model);
    computeSkinningPalette(*s, model, pal);
    const std::vector<Vec2> verts{{1, 1}};
    SkinInfluences4 inf;
    inf.joints = {1, 0, 0, 0};
    inf.weights = {1, 0, 0, 0};
    std::vector<Vec2> out(1);
    deformMesh2D(verts, inf, pal, out);
    CHECK(out[0].x == doctest::Approx(0.f).epsilon(1e-5));
    CHECK(out[0].y == doctest::Approx(2.f).epsilon(1e-5));
}
