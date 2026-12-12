// Dynamoryta 어댑터 시험 — 실제 Dynamoryta 0.1 캡슐 모양 · 질량 · Transform3 로 사상한다.
#include <doctest/doctest.h>

#include "SkeletalFixtures.hpp"

#include <kinetoryta_integration/dynamoryta/RagdollBridge.hpp>

using namespace kinetoryta;
namespace kd = kinetoryta::integration::dynamoryta;

TEST_CASE("Dynamoryta: ragdoll definition from a skeleton") {
    auto s = testing::makeHumanoid();
    auto r = kd::buildRagdoll(*s);
    REQUIRE(r.has_value());
    CHECK(r->bodies.size() >= 8);
    CHECK(r->totalMass() > 1.f);
    for (const kd::RagdollBody& b : r->bodies) {
        REQUIRE(b.shape);
        CHECK(b.shape->type() == dynamoryta::ShapeType3D::Capsule);
        CHECK(b.mass.mass > 0.f);
    }
    const BoneIndex shin = *s->findBone("shinL");
    const i32 bi = r->bodyOfBone[shin];
    REQUIRE(bi >= 0);
    CHECK(r->bodies[static_cast<usize>(bi)].parentBody == static_cast<BoneIndex>(r->bodyOfBone[*s->findBone("legL")]));
    kd::RagdollSettings bad;
    bad.bones = {"noSuchBone"};
    CHECK(kd::buildRagdoll(*s, bad).error().code == ErrorCode::NotFound);
}

TEST_CASE("Dynamoryta: pose -> bodies -> pose round trip and physics blend") {
    auto s = testing::makeHumanoid();
    auto walk = testing::makeWalk();
    const auto r = *kd::buildRagdoll(*s);
    Pose pose(*s);
    sampleClip(*walk, **ClipBinding::create(*s, *walk), 0.3f, pose);
    const Transform world{{2.f, 0.f, -1.f}, fromAxisAngle({0, 1, 0}, 0.7f), {1, 1, 1}};
    std::vector<dynamoryta::Transform3> bodies(r.bodies.size());
    std::vector<Transform> scratch;
    kd::poseToBodies(r, *s, pose, world, bodies, scratch);

    Pose back(*s);
    back.copyFrom(pose);
    // 다른 자세에서 시작해도 강체가 있는 뼈는 강체를 따라간다
    for (BoneIndex i = 0; i < s->boneCount(); ++i) {
        if (r.bodyOfBone[i] >= 0) {
            back.rotations()[i] = Quat{};
        }
    }
    kd::bodiesToPose(r, *s, bodies, world, back, scratch);
    for (BoneIndex i = 0; i < s->boneCount(); ++i) {
        if (r.bodyOfBone[i] >= 0) {
            CHECK(std::abs(dot(back.rotations()[i], pose.rotations()[i])) == doctest::Approx(1.f).epsilon(1e-4));
        }
    }

    bool dropped = false;
    (void)kd::toTransform3(Transform{{}, {}, {2.f, 1.f, 1.f}}, &dropped);
    CHECK(dropped);

    kd::PhysicsBlendController blend;
    blend.toPhysics(0.2f);
    blend.update(0.1f);
    CHECK(blend.weight() == doctest::Approx(0.5f));
    blend.update(0.5f);
    CHECK(blend.weight() == 1.f);
    blend.toAnimation(1.f); // Ragdoll 회복
    blend.update(0.25f);
    CHECK(blend.weight() == doctest::Approx(0.75f));
    Pose out(*s);
    blend.blend(pose, back, out);
}
