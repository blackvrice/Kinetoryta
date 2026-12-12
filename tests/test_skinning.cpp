#include <doctest/doctest.h>

#include <array>
#include <vector>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/core/Executor.hpp>
#include <kinetoryta/skinning/Skinning.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

namespace {

struct Mesh {
    std::vector<Vec3> pos, nrm;
    SkinInfluences4 inf;
};

// 체인 골격을 따라 세운 원기둥 비슷한 정점들
Mesh makeMesh(const Skeleton& s, usize perBone) {
    Mesh m;
    for (u32 b = 0; b < s.boneCount(); ++b) {
        for (usize i = 0; i < perBone; ++i) {
            const f32 a = static_cast<f32>(i) * 0.7f;
            m.pos.push_back({std::cos(a) * 0.1f, static_cast<f32>(b) + 0.5f, std::sin(a) * 0.1f});
            m.nrm.push_back({std::cos(a), 0, std::sin(a)});
            const u16 j0 = static_cast<u16>(b);
            const u16 j1 = static_cast<u16>(std::min(b + 1, s.boneCount() - 1));
            m.inf.joints.insert(m.inf.joints.end(), {j0, j1, 0, 0});
            m.inf.weights.insert(m.inf.weights.end(), {0.7f, 0.3f, 0.f, 0.f});
        }
    }
    return m;
}

} // namespace

TEST_CASE("Skinning: rest pose palette is identity and skinning is a no-op") {
    auto s = makeChain(8);
    Pose pose(*s);
    std::vector<Mat4> model(s->boneCount()), palette(s->boneCount());
    computeModelMatrices(*s, pose, model);
    computeSkinningPalette(*s, model, palette);
    for (const Mat4& m : palette) {
        CHECK(approxEqual(m, Mat4::identity(), 1e-5f));
    }
    Mesh mesh = makeMesh(*s, 16);
    std::vector<Vec3> op(mesh.pos.size()), on(mesh.pos.size());
    skinLinear({mesh.pos, mesh.nrm, {}}, mesh.inf, palette, {op, on, {}});
    for (usize i = 0; i < op.size(); ++i) {
        CHECK(approxEqual(op[i], mesh.pos[i], 1e-5f));
    }
}

TEST_CASE("Skinning: SIMD paths, 8-influence and variable paths agree with scalar LBS") {
    auto s = makeChain(16);
    Pose pose(*s);
    for (u32 i = 1; i < s->boneCount(); ++i) {
        pose.rotations()[i] = fromAxisAngle({0, 0, 1}, 0.15f * static_cast<f32>(i % 3));
    }
    std::vector<Mat4> model(s->boneCount()), palette(s->boneCount());
    computeModelMatrices(*s, pose, model);
    computeSkinningPalette(*s, model, palette);
    Mesh mesh = makeMesh(*s, 33);
    const usize n = mesh.pos.size();
    REQUIRE(validateInfluences(mesh.inf.joints, mesh.inf.weights, 4, s->boneCount()).ok());

    std::vector<Vec3> refP(n), refN(n);
    SkinOptions scalar;
    scalar.useActivePath = false;
    scalar.forcePath = SimdPath::Scalar;
    skinLinear({mesh.pos, mesh.nrm, {}}, mesh.inf, palette, {refP, refN, {}}, scalar);
    for (SimdPath p : availableSimdPaths()) {
        CAPTURE(simdPathName(p));
        SkinOptions o;
        o.useActivePath = false;
        o.forcePath = p;
        std::vector<Vec3> op(n), on(n);
        skinLinear({mesh.pos, mesh.nrm, {}}, mesh.inf, palette, {op, on, {}}, o);
        for (usize i = 0; i < n; ++i) {
            CHECK(approxEqual(op[i], refP[i], 1e-4f));
            CHECK(approxEqual(on[i], refN[i], 1e-4f));
        }
    }
    // 8 영향 (뒤 4 칸 0) · 가변 영향이 같은 결과
    SkinInfluences8 inf8;
    SkinInfluencesVar var;
    for (usize v = 0; v < n; ++v) {
        for (usize k = 0; k < 8; ++k) {
            inf8.joints.push_back(k < 4 ? mesh.inf.joints[v * 4 + k] : 0);
            inf8.weights.push_back(k < 4 ? mesh.inf.weights[v * 4 + k] : 0.f);
        }
        var.addVertex(std::span(mesh.inf.joints).subspan(v * 4, 2), std::span(mesh.inf.weights).subspan(v * 4, 2));
    }
    std::vector<Vec3> p8(n), pv(n);
    skinLinear({mesh.pos, {}, {}}, inf8, palette, {p8, {}, {}});
    skinLinear({mesh.pos, {}, {}}, var, palette, {pv, {}, {}});
    for (usize i = 0; i < n; ++i) {
        CHECK(approxEqual(p8[i], refP[i], 1e-4f));
        CHECK(approxEqual(pv[i], refP[i], 1e-4f));
    }
    // 병렬 = 직렬
    std::vector<Vec3> pp(n), pn(n);
    JobSystemExecutor exec(3);
    skinLinearParallel(exec, {mesh.pos, mesh.nrm, {}}, mesh.inf, palette, {pp, pn, {}}, 64);
    for (usize i = 0; i < n; ++i) {
        CHECK(approxEqual(pp[i], refP[i], 1e-4f));
    }
}

TEST_CASE("Skinning: weight normalization, validation and influence reduction") {
    std::vector<f32> w{2, 2, 0, 0, 0, 0, 0, 0};
    CHECK(normalizeWeights(w, 4) == 1); // 두 번째 정점은 합 0
    CHECK(w[0] == doctest::Approx(0.5f));
    CHECK(w[4] == doctest::Approx(1.f));

    std::vector<u16> j{0, 9, 0, 0};
    std::vector<f32> ww{0.5f, 0.5f, 0, 0};
    CHECK_FALSE(validateInfluences(j, ww, 4, 4).ok()); // 관절 9 > 팔레트
    std::vector<f32> neg{-0.5f, 1.5f, 0, 0};
    CHECK_FALSE(validateInfluences(std::vector<u16>{0, 1, 0, 0}, neg, 4, 4).ok());

    SkinInfluencesVar var;
    const std::array<u16, 6> vj{0, 1, 2, 3, 4, 5};
    const std::array<f32, 6> vw{0.4f, 0.3f, 0.1f, 0.1f, 0.05f, 0.05f};
    var.addVertex(vj, vw);
    SkinInfluences4 four;
    const f32 dropped = reduceInfluences(var, four);
    CHECK(dropped == doctest::Approx(0.1f));
    CHECK(four.weights[0] + four.weights[1] + four.weights[2] + four.weights[3] == doctest::Approx(1.f));
    SkinInfluences4 two;
    reduceInfluenceCount(four, 2, two);
    CHECK(two.weights[2] == 0.f);
    CHECK(two.weights[0] + two.weights[1] == doctest::Approx(1.f));
}

TEST_CASE("Skinning: DQS preserves volume and falls back to LBS for non-uniform scale") {
    // 두 뼈 사이를 180° 가까이 비틀면 LBS 는 정점이 축으로 붕괴, DQS 는 반지름 유지
    std::vector<Mat4> palette{Mat4::identity(), toMat4(Transform::fromRotation(fromAxisAngle({0, 1, 0}, 3.f)))};
    const std::vector<Vec3> pos{{1, 0, 0}};
    SkinInfluences4 inf;
    inf.joints = {0, 1, 0, 0};
    inf.weights = {0.5f, 0.5f, 0, 0};
    std::vector<Vec3> lbs(1), dqs(1);
    skinLinear({pos, {}, {}}, inf, palette, {lbs, {}, {}});
    DualQuatPalette dq;
    buildDualQuatPalette(palette, dq);
    CHECK(dq.bonesNeedingLinear == 0);
    skinDualQuat({pos, {}, {}}, inf, dq, palette, {dqs, {}, {}});
    CHECK(length(lbs[0]) < 0.2f);
    CHECK(length(dqs[0]) == doctest::Approx(1.f).epsilon(1e-4));

    palette[1] = composeTrs({0, 0, 0}, Quat{}, {2, 1, 1}); // 비균일
    buildDualQuatPalette(palette, dq);
    CHECK(dq.bonesNeedingLinear == 1);
    CHECK(dq.classes[1] == DqsBoneClass::NeedsLinear);
    skinDualQuat({pos, {}, {}}, inf, dq, palette, {dqs, {}, {}});
    skinLinear({pos, {}, {}}, inf, palette, {lbs, {}, {}});
    CHECK(approxEqual(dqs[0], lbs[0], 1e-5f));

    palette[1] = composeTrs({1, 0, 0}, Quat{}, {2, 2, 2}); // 균일 크기
    buildDualQuatPalette(palette, dq);
    CHECK(dq.classes[1] == DqsBoneClass::UniformScale);
    inf.weights = {0.f, 1.f, 0, 0};
    skinDualQuat({pos, {}, {}}, inf, dq, palette, {dqs, {}, {}});
    CHECK(approxEqual(dqs[0], Vec3{3, 0, 0}, 1e-4f));
}

TEST_CASE("Skinning: GPU palette layouts and packed influences") {
    const std::vector<Mat4> palette{composeTrs({1, 2, 3}, fromAxisAngle({0, 1, 0}, 0.5f), {1, 1, 1})};
    std::vector<f32> buf(16);
    CHECK(writeGpuPalette(palette, GpuPaletteLayout::Mat4ColumnMajor, buf) == 16);
    CHECK(buf[12] == doctest::Approx(1.f));
    CHECK(writeGpuPalette(palette, GpuPaletteLayout::Mat3x4RowMajor, buf) == 12);
    CHECK(buf[3] == doctest::Approx(1.f)); // 첫 행의 이동
    CHECK(writeGpuPalette(palette, GpuPaletteLayout::DualQuat, buf) == 8);
    std::vector<f32> small(4);
    CHECK(writeGpuPalette(palette, GpuPaletteLayout::Mat4ColumnMajor, small) == 0);

    SkinInfluences4 inf;
    inf.joints = {1, 2, 3, 300};
    inf.weights = {0.333f, 0.333f, 0.334f, 0.f};
    std::vector<u8> packed(16);
    CHECK(packInfluencesForGpu(inf, {false, true}, packed) == 12);
    CHECK(packed[8] + packed[9] + packed[10] + packed[11] == 255);
    CHECK(packInfluencesForGpu(inf, {true, true}, packed) == 0); // 300 > 255
}

TEST_CASE("Skinning: custom joint order through SkinBinding") {
    auto s = makeChain(3);
    Pose pose(*s);
    pose.translations()[2] = {0, 2, 0};
    std::vector<Mat4> model(3);
    computeModelMatrices(*s, pose, model);
    SkinBinding b;
    b.jointToBone = {2, 0};
    std::vector<Mat4> pal(2);
    computeSkinningPalette(*s, model, pal, &b);
    CHECK(approxEqual(transformPoint(pal[0], Vec3{0, 2, 0}), Vec3{0, 3, 0}, 1e-5f));
    CHECK(approxEqual(pal[1], Mat4::identity(), 1e-5f));
}
