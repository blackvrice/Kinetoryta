#include <doctest/doctest.h>

#include <array>
#include <vector>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/blend/Blend.hpp>
#include <kinetoryta/morph/Morph.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

namespace {
Pose posed(const Skeleton& s, f32 angle) {
    Pose p(s);
    for (u32 i = 0; i < s.boneCount(); ++i) {
        p.rotations()[i] = fromAxisAngle({1, 0, 0}, angle);
        p.translations()[i] = {angle, 0, 0};
    }
    return p;
}
} // namespace

TEST_CASE("Blend: linear blend interpolates rotation along the short arc") {
    auto s = makeHumanoid();
    Pose a = posed(*s, 0.f), b = posed(*s, 1.f), out(*s);
    b.rotations()[0] = negate(b.rotations()[0]); // 반대 부호여도 같은 결과
    blendPoses(a, b, 0.5f, out);
    for (u32 i = 0; i < s->boneCount(); ++i) {
        CHECK(angleBetween(out.rotations()[i], fromAxisAngle({1, 0, 0}, 0.5f)) < 1e-3f);
        CHECK(out.translations()[i].x == doctest::Approx(0.5f));
    }
}

TEST_CASE("Blend: masked blend affects only the upper body") {
    auto s = makeHumanoid();
    const BoneMask upper = BoneMask::fromBranch(*s, "spine");
    Pose legs = posed(*s, 0.f), attack = posed(*s, 1.f), out(*s);
    blendPosesMasked(legs, attack, 1.f, upper, out);
    CHECK(out.translations()[*s->findBone("handR")].x == doctest::Approx(1.f));
    CHECK(out.translations()[*s->findBone("footL")].x == doctest::Approx(0.f));
}

TEST_CASE("Blend: weighted accumulation normalizes weights") {
    auto s = makeHumanoid();
    PoseAccumulator acc;
    acc.begin(s->boneCount());
    acc.add(posed(*s, 0.f), 2.f);
    acc.add(posed(*s, 1.f), 2.f);
    acc.add(posed(*s, 5.f), 0.f); // 무시
    Pose out(*s);
    acc.finish(out);
    CHECK(acc.totalWeight() == doctest::Approx(4.f));
    CHECK(out.translations()[3].x == doctest::Approx(0.5f));
    CHECK(angleBetween(out.rotations()[3], fromAxisAngle({1, 0, 0}, 0.5f)) < 1e-3f);
}

TEST_CASE("Blend: additive pose round trip and layered application") {
    auto s = makeHumanoid();
    Pose ref = posed(*s, 0.2f), src = posed(*s, 0.7f), add(*s);
    makeAdditivePose(src, ref, add);
    Pose base = ref;
    applyAdditivePose(base, add, 1.f);
    for (u32 i = 0; i < s->boneCount(); ++i) {
        CHECK(approxEqual(base.local(i), src.local(i), 1e-4f));
    }
    // 절반 가중치 = 회전 절반
    Pose half = ref;
    applyAdditivePose(half, add, 0.5f);
    CHECK(angleBetween(half.rotations()[2], fromAxisAngle({1, 0, 0}, 0.45f)) < 2e-3f);

    // 레이어: 하체 걷기 + 상체 공격 (override, mask) + 숨쉬기 (additive)
    Pose walk = posed(*s, 0.f), attack = posed(*s, 1.f);
    const BoneMask upper = BoneMask::fromBranch(*s, "spine");
    Pose breathe(*s);
    breathe.setIdentity();
    breathe.translations()[*s->findBone("chest")] = {0, 0.01f, 0};
    const std::array<PoseLayer, 2> layers{PoseLayer{&attack, 1.f, LayerBlendMode::Override, &upper},
                                          PoseLayer{&breathe, 1.f, LayerBlendMode::Additive, nullptr}};
    applyLayers(walk, layers);
    CHECK(walk.translations()[*s->findBone("handL")].x == doctest::Approx(1.f));
    CHECK(walk.translations()[*s->findBone("footL")].x == doctest::Approx(0.f));
    CHECK(walk.translations()[*s->findBone("chest")].y == doctest::Approx(0.01f));
}

TEST_CASE("Blend: additive clip subtracts the reference frame") {
    auto s = makeHumanoid();
    auto walk = makeWalk();
    auto add = makeAdditiveClip(*walk, *s, 0.f);
    REQUIRE(add.has_value());
    CHECK((*add)->additive());
    auto bind = *ClipBinding::create(*s, **add);
    Pose p(*s);
    p.setIdentity();
    sampleClip(**add, *bind, 0.f, p);
    for (u32 i = 0; i < s->boneCount(); ++i) {
        CHECK(approxEqual(p.local(i), Transform{}, 1e-4f)); // 기준 프레임에서 덧셈 = 단위
    }
}

TEST_CASE("BlendSpace1D: idle-walk-run weights") {
    BlendSpace1D bs;
    bs.addSample(0.f);   // idle
    bs.addSample(4.f);   // run
    bs.addSample(1.5f);  // walk
    REQUIRE(bs.build().has_value());
    std::array<BlendSample, 2> out{};
    REQUIRE(bs.evaluate(0.75f, out) == 2);
    CHECK(out[0].index == 0);
    CHECK(out[0].weight == doctest::Approx(0.5f));
    CHECK(out[1].index == 2);
    CHECK(bs.evaluate(10.f, out) == 1);
    CHECK(out[0].index == 1);
    BlendSpace1D dup;
    dup.addSample(1.f);
    dup.addSample(1.f);
    CHECK_FALSE(dup.build().has_value());
}

TEST_CASE("BlendSpace2D: delaunay barycentric weights and hull projection") {
    BlendSpace2D bs;
    bs.addSample({0, 0});   // idle
    bs.addSample({0, 1});   // forward
    bs.addSample({0, -1});  // back
    bs.addSample({1, 0});   // right
    bs.addSample({-1, 0});  // left
    REQUIRE(bs.build().has_value());
    CHECK(bs.triangles().size() == 4);
    std::array<BlendSample, 3> out{};
    const u32 n = bs.evaluate({0.25f, 0.5f}, out);
    f32 sum = 0.f;
    Vec2 recon{0, 0};
    for (u32 i = 0; i < n; ++i) {
        sum += out[i].weight;
        recon = {recon.x + bs.position(out[i].index).x * out[i].weight,
                 recon.y + bs.position(out[i].index).y * out[i].weight};
    }
    CHECK(sum == doctest::Approx(1.f));
    CHECK(recon.x == doctest::Approx(0.25f)); // 무게중심 좌표가 입력을 재현한다
    CHECK(recon.y == doctest::Approx(0.5f));
    // 껍질 밖 → 가장 가까운 변 위
    const u32 m = bs.evaluate({2.f, 2.f}, out);
    CHECK(m >= 1);
    for (u32 i = 0; i < m; ++i) {
        CHECK(out[i].index != 0);
    }
    // 한 직선 위의 샘플 → 선분으로 대체
    BlendSpace2D line;
    line.addSample({0, 0});
    line.addSample({1, 0});
    line.addSample({2, 0});
    REQUIRE(line.build().has_value());
    CHECK(line.evaluate({0.5f, 3.f}, out) == 2);
}

TEST_CASE("BlendSpace: synced duration for locomotion cycles") {
    const std::array<BlendSample, 2> w{BlendSample{0, 0.5f}, BlendSample{1, 0.5f}};
    const std::array<f32, 2> d{1.f, 0.6f};
    CHECK(syncedDuration(w, d) == doctest::Approx(0.8f));
}

TEST_CASE("Morph: sparse targets, correctives, channel binding and GPU buffer") {
    MorphTargetSet set;
    std::vector<Vec3> smile(4, Vec3{}), jaw(4, Vec3{}), fix(4, Vec3{});
    smile[1] = {0, 1, 0};
    jaw[2] = {0, -1, 0};
    fix[1] = {0, 0, 1};
    set.addTargetDense("smile", smile);
    set.addTargetDense("jawOpen", jaw);
    set.addTargetDense("smile_jaw_fix", fix);
    set.addCorrective({2, {0, 1}});
    REQUIRE(set.validate().has_value());
    CHECK(set.target(0).indices.size() == 1); // 희소

    MorphWeights w(3);
    w.set(0, 0.5f);
    w.set(1, 1.f);
    applyCorrectives(set, w);
    CHECK(w[2] == doctest::Approx(0.5f));

    const std::vector<Vec3> base(4, Vec3{1, 1, 1});
    std::vector<Vec3> out(4);
    applyMorphTargets(set, w, base, {}, out, {});
    CHECK(approxEqual(out[1], Vec3{1, 1.5f, 1.5f}, 1e-6f));
    CHECK(approxEqual(out[2], Vec3{1, 0, 1}, 1e-6f));

    ClipBuilder cb("face");
    cb.addFloatKey("smile", 0.f, 0.f);
    cb.addFloatKey("smile", 1.f, 1.f);
    auto clip = *cb.build();
    MorphChannelBinding bind(*clip, set);
    CHECK(bind.boundCount() == 1);
    bind.sample(*clip, 0.25f, w);
    CHECK(w[0] == doctest::Approx(0.25f));

    std::vector<f32> dense(3 * 4 * 3);
    CHECK(buildDenseMorphBuffer(set, dense) == dense.size());
    CHECK(dense[1 * 3 + 1] == doctest::Approx(1.f));

    std::array<u32, 2> ids{};
    std::array<f32, 2> ws{};
    CHECK(selectActiveMorphs(w, 2, ids, ws) == 2);
    CHECK(ids[0] == 1); // 가장 큰 가중치
}

TEST_CASE("Morph: visemes and vertex animation") {
    const std::array<VisemeMapping, 2> map{VisemeMapping{NameId::of("AA"), 0, 1.f},
                                           VisemeMapping{NameId::of("OH"), 0, 0.5f}};
    MorphWeights w(1);
    const std::array<std::pair<NameId, f32>, 2> vis{std::pair{NameId::of("AA"), 0.4f}, std::pair{NameId::of("OH"), 0.4f}};
    applyVisemes(map, vis, w);
    CHECK(w[0] == doctest::Approx(0.6f));

    std::vector<std::vector<Vec3>> frames{{Vec3{0, 0, 0}}, {Vec3{1, 0, 0}}};
    auto va = VertexAnimationClip::create(1, 1.f, frames, false);
    REQUIRE(va.has_value());
    std::array<Vec3, 1> o{};
    va->sample(0.5f, o);
    CHECK(o[0].x == doctest::Approx(0.5f));
    CHECK_FALSE(VertexAnimationClip::create(2, 1.f, frames, false).has_value());
}
