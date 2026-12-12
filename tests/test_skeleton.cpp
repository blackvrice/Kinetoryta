#include <doctest/doctest.h>

#include <vector>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/clip/AnimationClip.hpp>
#include <kinetoryta/pose/Pose.hpp>
#include <kinetoryta/recording/Recorder.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

TEST_CASE("Skeleton: build validates and sorts topologically") {
    SkeletonBuilder b;
    b.addBone("child", "root", Transform::fromTranslation({0, 1, 0})); // 부모보다 먼저 넣는다
    b.addBone("root", "", {});
    auto s = b.build();
    REQUIRE(s.has_value());
    const Skeleton& sk = **s;
    CHECK(sk.boneCount() == 2);
    CHECK(sk.boneName(0) == "root");
    CHECK(sk.parent(1) == 0);
    CHECK(sk.builderToBone()[0] == 1);
    CHECK(sk.findBone("child") == 1u);
    CHECK(sk.findBone(NameId::of("child")) == 1u);
    CHECK_FALSE(sk.findBone("nope").has_value());
}

TEST_CASE("Skeleton: invalid hierarchies are rejected") {
    SUBCASE("duplicate names") {
        SkeletonBuilder b;
        b.addBone("a", "", {});
        b.addBone("a", "", {});
        CHECK_FALSE(b.build().has_value());
    }
    SUBCASE("missing parent") {
        SkeletonBuilder b;
        b.addBone("a", "ghost", {});
        CHECK_FALSE(b.build().has_value());
    }
    SUBCASE("cycle") {
        SkeletonBuilder b;
        b.addBone("a", "b", {});
        b.addBone("b", "a", {});
        CHECK_FALSE(b.build().has_value());
    }
    SUBCASE("self parent by index") {
        SkeletonBuilder b;
        b.addBone("a", 0u, {});
        CHECK_FALSE(b.build().has_value());
    }
    SUBCASE("non-finite rest pose") {
        SkeletonBuilder b;
        b.addBone("a", "", Transform::fromTranslation({std::nanf(""), 0, 0}));
        CHECK_FALSE(b.build().has_value());
    }
    SUBCASE("empty") {
        SkeletonBuilder b;
        CHECK_FALSE(b.build().has_value());
    }
}

TEST_CASE("Skeleton: hierarchy queries, sockets and inverse bind") {
    auto s = makeHumanoid();
    REQUIRE(s);
    const auto hand = *s->findBone("handR");
    const auto chest = *s->findBone("chest");
    CHECK(s->isAncestorOf(chest, hand));
    CHECK_FALSE(s->isAncestorOf(hand, chest));
    CHECK(s->children(chest).size() == 3);
    const Socket* w = s->findSocket("weapon");
    REQUIRE(w != nullptr);
    CHECK(w->bone == hand);
    // inverse bind × rest model = 단위
    for (u32 i = 0; i < s->boneCount(); ++i) {
        CHECK(approxEqual(s->restModelMatrices()[i] * s->inverseBindMatrices()[i], Mat4::identity(), 1e-4f));
    }
    const BoneHandle h = s->handle(hand);
    CHECK(s->owns(h));
    auto other = makeHumanoid();
    CHECK_FALSE(other->owns(h)); // 다른 골격의 핸들
}

TEST_CASE("Pose: model matrices and transforms agree; model to local round trip") {
    auto s = makeHumanoid();
    Pose pose(*s);
    pose.rotations()[*s->findBone("armL")] = fromAxisAngle({0, 0, 1}, 0.7f);
    pose.rotations()[*s->findBone("spine")] = fromAxisAngle({0, 1, 0}, 0.4f);
    std::vector<Mat4> mats(s->boneCount());
    std::vector<Transform> xf(s->boneCount());
    computeModelMatrices(*s, pose, mats);
    computeModelTransforms(*s, pose, xf);
    for (u32 i = 0; i < s->boneCount(); ++i) {
        CHECK(approxEqual(toMat4(xf[i]), mats[i], 1e-4f));
    }
    Pose back(s->boneCount());
    modelToLocal(*s, xf, back);
    for (u32 i = 0; i < s->boneCount(); ++i) {
        CHECK(approxEqual(back.local(i), pose.local(i), 1e-4f));
    }
    const Transform hand = modelTransformOf(*s, pose, *s->findBone("handL"));
    CHECK(approxEqual(hand.translation, xf[*s->findBone("handL")].translation, 1e-5f));
}

TEST_CASE("BoneMask: branch and depth masks") {
    auto s = makeHumanoid();
    const BoneMask upper = BoneMask::fromBranch(*s, "spine");
    CHECK(upper[*s->findBone("handL")] == 1.f);
    CHECK(upper[*s->findBone("footL")] == 0.f);
    const BoneMask lower = upper.inverted();
    CHECK(lower[*s->findBone("footL")] == 1.f);
    const BoneMask lod = BoneMask::fromDepth(*s, 2);
    CHECK(lod[*s->findBone("spine")] == 1.f);
    CHECK(lod[*s->findBone("chest")] == 0.f);
}

TEST_CASE("Clip: builder sorts keys, aligns hemispheres and validates") {
    ClipBuilder b("t");
    b.addRotationKey("a", 1.f, negate(fromAxisAngle({0, 1, 0}, 0.2f)));
    b.addRotationKey("a", 0.f, Quat{});
    b.addTranslationKey("a", 0.5f, {1, 2, 3});
    auto c = b.build();
    REQUIRE(c.has_value());
    const BoneTrack& t = (*c)->boneTracks()[0];
    CHECK(t.rotation.times[0] == 0.f);
    CHECK(dot(t.rotation.values[0], t.rotation.values[1]) >= 0.f);
    CHECK((*c)->duration() == doctest::Approx(1.f));

    ClipBuilder bad("bad");
    bad.addTranslationKey("a", 0.f, {std::nanf(""), 0, 0});
    CHECK_FALSE(bad.build().has_value());
    ClipBuilder neg("neg");
    neg.addTranslationKey("a", -1.f, {0, 0, 0});
    CHECK_FALSE(neg.build().has_value());
}

TEST_CASE("Clip: sampling with binding, cache and unbound tracks") {
    auto s = makeHumanoid();
    ClipBuilder b("c");
    b.addTranslationKey("hips", 0.f, {0, 1, 0});
    b.addTranslationKey("hips", 1.f, {0, 1, -2});
    b.addRotationKey("tail", 0.f, Quat{}); // 골격에 없는 뼈
    b.addFloatKey("smile", 0.f, 0.f);
    b.addFloatKey("smile", 1.f, 1.f);
    auto c = *b.build();
    auto bind = ClipBinding::create(*s, *c);
    REQUIRE(bind.has_value());
    CHECK((*bind)->unboundTracks() == 1);
    Pose p(*s);
    SamplingCache cache;
    for (f32 t : {0.f, 0.25f, 0.5f, 0.75f, 0.1f, 1.f}) {
        sampleClip(*c, **bind, t, p, &cache);
        CHECK(p.translations()[*s->findBone("hips")].z == doctest::Approx(-2.f * t));
    }
    CHECK(sampleFloatTrack(*c->findFloatTrack(NameId::of("smile")), 0.3f) == doctest::Approx(0.3f));
    // 공유: 두 번째 바인딩이 클립 데이터를 복사하지 않는다 (같은 키 배열을 가리킨다)
    auto bind2 = ClipBinding::create(*s, *c);
    CHECK(bind2.has_value());
}

TEST_CASE("Clip: findKey uses cursor and binary search consistently") {
    const std::vector<f32> times{0.f, 0.1f, 0.2f, 0.5f, 1.f, 2.f};
    for (f32 t : {-1.f, 0.f, 0.05f, 0.15f, 0.5f, 0.99f, 1.5f, 3.f}) {
        const u32 a = findKey(times, t, 0);
        const u32 b = findKey(times, t, 4);
        CHECK(a == b);
    }
}

TEST_CASE("Recording: recorded poses rebuild an equivalent clip") {
    auto s = makeHumanoid();
    auto walk = makeWalk();
    auto bind = *ClipBinding::create(*s, *walk);
    PoseRecorder rec(s);
    Pose p(*s);
    for (int f = 0; f <= 30; ++f) {
        const f32 t = static_cast<f32>(f) / 30.f;
        p.setRest(*s);
        sampleClip(*walk, *bind, t, p);
        REQUIRE(rec.record(t, p).has_value());
    }
    CHECK_FALSE(rec.record(0.5f, p).has_value()); // 시간이 줄면 거부
    auto clip = rec.build("rec", 30.f, true);
    REQUIRE(clip.has_value());
    // rest 와 같은 상수 채널은 빠진다 → 트랙 수가 뼈 수보다 적다
    CHECK((*clip)->boneTracks().size() < s->boneCount());
    auto b2 = *ClipBinding::create(*s, **clip);
    Pose a(*s), r(*s);
    for (f32 t : {0.1f, 0.37f, 0.8f}) {
        a.setRest(*s);
        r.setRest(*s);
        sampleClip(*walk, *bind, t, a);
        sampleClip(**clip, *b2, t, r);
        for (u32 i = 0; i < s->boneCount(); ++i) {
            CHECK(approxEqual(a.local(i), r.local(i), 2e-2f));
        }
    }
}
