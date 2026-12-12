#include <doctest/doctest.h>

#include <vector>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/retargeting/Retarget.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

namespace {
// 같은 구조, 다른 이름 (Mixamo 식) · 다른 비율
std::shared_ptr<const Skeleton> makeMixamo(f32 scale) {
    SkeletonBuilder b;
    auto T = [scale](f32 x, f32 y, f32 z) { return Transform::fromTranslation(Vec3{x, y, z} * scale); };
    b.addBone("mixamorig:Hips", "", T(0, 1, 0));
    b.addBone("mixamorig:Spine", "mixamorig:Hips", T(0, 0.2f, 0));
    b.addBone("mixamorig:LeftUpLeg", "mixamorig:Hips", T(0.1f, -0.05f, 0));
    b.addBone("mixamorig:LeftLeg", "mixamorig:LeftUpLeg", T(0, -0.45f, 0));
    b.addBone("mixamorig:Tail", "mixamorig:Hips", T(0, 0, 0.2f)); // 대응 없음
    return *b.build();
}
} // namespace

TEST_CASE("Retarget: bone name normalization and humanoid aliases") {
    CHECK(normalizeBoneName("mixamorig:LeftArm") == "leftarm");
    CHECK(normalizeBoneName("Left_Fore-Arm") == "leftforearm");
    CHECK(normalizeBoneName("Bip001 Pelvis") == "pelvis");
    CHECK(!humanoidBones().empty());
}

TEST_CASE("Retarget: map by name, report unmapped bones and scale translation") {
    auto src = makeMixamo(1.f);
    auto dst = makeMixamo(2.f);
    auto map = RetargetMap::byName(*src, *dst);
    CHECK(map.mappedCount() == 5);
    auto rt = Retargeter::create(src, dst, map);
    REQUIRE(rt.has_value());
    CHECK(rt->translationScale() == doctest::Approx(2.f));

    Pose sp(*src), dp(*dst);
    const BoneIndex hips = *src->findBone("mixamorig:Hips");
    const BoneIndex leg = *src->findBone("mixamorig:LeftUpLeg");
    sp.translations()[hips] = {0, 1, -0.5f};
    sp.rotations()[leg] = fromAxisAngle({1, 0, 0}, 0.6f);
    Retargeter::Scratch scratch;
    rt->retarget(sp, dp, scratch);
    CHECK(approxEqual(dp.translations()[*dst->findBone("mixamorig:Hips")], Vec3{0, 2, -1}, 1e-5f));
    CHECK(angleBetween(dp.rotations()[*dst->findBone("mixamorig:LeftUpLeg")], fromAxisAngle({1, 0, 0}, 0.6f)) < 1e-4f);
    // 뼈 길이: 대상 rest 유지
    CHECK(approxEqual(dp.translations()[*dst->findBone("mixamorig:LeftLeg")], Vec3{0, -0.9f, 0}, 1e-5f));
    const RootMotionDelta d = rt->retargetRootMotion({{0, 0, -1}, Quat{}});
    CHECK(d.translation.z == doctest::Approx(-2.f));
}

TEST_CASE("Retarget: different rest orientations are corrected through model space") {
    // 소스 다리는 아래 (-Y) 를 향하는 rest, 대상 다리 뼈는 rest 회전이 90° 다르다
    SkeletonBuilder a;
    a.addBone("hips", "", Transform::fromTranslation({0, 1, 0}));
    a.addBone("leg", "hips", {});
    auto src = *a.build();
    SkeletonBuilder b;
    b.addBone("hips", "", Transform::fromTranslation({0, 1, 0}));
    b.addBone("leg", "hips", Transform::fromRotation(fromAxisAngle({0, 0, 1}, kHalfPi)));
    auto dst = *b.build();
    auto rt = *Retargeter::create(src, dst, RetargetMap::byName(*src, *dst));
    Pose sp(*src), dp(*dst);
    const Quat kick = fromAxisAngle({1, 0, 0}, 0.8f);
    sp.rotations()[1] = kick;
    Retargeter::Scratch scratch;
    rt.retarget(sp, dp, scratch);
    // 대상 모델 회전 = kick * restDst
    CHECK(angleBetween(dp.rotations()[1], kick * fromAxisAngle({0, 0, 1}, kHalfPi)) < 1e-4f);
}

TEST_CASE("Retarget: offline clip retargeting keeps events and duration") {
    auto src = makeHumanoid(1.f);
    auto dst = makeHumanoid(1.3f);
    auto walk = makeWalk();
    auto rt = *Retargeter::create(src, dst, RetargetMap::byName(*src, *dst));
    auto out = retargetClip(*walk, rt, 30.f);
    REQUIRE(out.has_value());
    CHECK((*out)->duration() == doctest::Approx(walk->duration()));
    CHECK((*out)->events().size() == walk->events().size());
    CHECK((*out)->rootMotion().rootBone == "hips");
    auto bind = *ClipBinding::create(*dst, **out);
    Pose p(*dst);
    sampleClip(**out, *bind, 0.5f, p);
    CHECK(p.translations()[*dst->findBone("hips")].z == doctest::Approx(-0.75f * 1.3f).epsilon(1e-3));
}

TEST_CASE("Retarget: invalid maps are rejected") {
    auto src = makeChain(2);
    auto dst = makeChain(2);
    RetargetMap empty;
    CHECK_FALSE(Retargeter::create(src, dst, empty).has_value());
    RetargetMap bad;
    bad.map(99, 0);
    CHECK_FALSE(Retargeter::create(src, dst, bad).has_value());
    CHECK_FALSE(Retargeter::create(nullptr, dst, RetargetMap::byName(*src, *dst)).has_value());
}
