// SIMD 일관성: 모든 사용 가능한 경로가 같은 입력에서 스칼라 기준과 같은 결과 (허용 오차 안) 를 낸다.
#include <doctest/doctest.h>

#include <cmath>
#include <ostream>
#include <random>
#include <vector>

#include <kinetoryta/core/Simd.hpp>
#include <kinetoryta/math/Matrix.hpp>

using namespace kinetoryta;

namespace {

std::vector<f32> randomFloats(usize n, u32 seed, f32 lo = -2.f, f32 hi = 2.f) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<f32> d(lo, hi);
    std::vector<f32> v(n);
    for (f32& x : v) {
        x = d(rng);
    }
    return v;
}

std::vector<f32> randomQuats(usize n, u32 seed) {
    auto v = randomFloats(n * 4, seed, -1.f, 1.f);
    for (usize i = 0; i < n; ++i) {
        f32* q = v.data() + i * 4;
        const f32 l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        for (int k = 0; k < 4; ++k) {
            q[k] /= l;
        }
    }
    return v;
}

void checkClose(const std::vector<f32>& a, const std::vector<f32>& b, f32 tol) {
    REQUIRE(a.size() == b.size());
    f32 worst = 0.f;
    for (usize i = 0; i < a.size(); ++i) {
        worst = std::max(worst, std::abs(a[i] - b[i]));
    }
    CHECK(worst <= tol);
}

} // namespace

TEST_CASE("SIMD: scalar path is always available and unknown paths are refused") {
    const auto paths = availableSimdPaths();
    REQUIRE(!paths.empty());
    CHECK(paths.front() == SimdPath::Scalar);
    CHECK(simdPathAvailable(SimdPath::Scalar));
    if (!simdPathAvailable(SimdPath::Avx512)) {
        CHECK_FALSE(setActiveSimdPath(SimdPath::Avx512).has_value());
    }
    MESSAGE("best SIMD path: " << simdPathName(bestSimdPath()));
}

TEST_CASE("SIMD: every available path matches the scalar reference") {
    const SimdKernels& ref = simdKernels(SimdPath::Scalar);
    // 나머지 처리 (꼬리) 를 시험하려고 SIMD 폭의 배수가 아닌 크기
    const usize nf = 1003, nq = 257, nm = 37, nv = 131;
    const auto a = randomFloats(nf, 1), b = randomFloats(nf, 2);
    const auto qa = randomQuats(nq, 3), qb = randomQuats(nq, 4);
    std::vector<f32> mats(nm * 16), mats2(nm * 16);
    {
        std::mt19937 rng(5);
        std::uniform_real_distribution<f32> d(-1.f, 1.f);
        for (usize i = 0; i < nm; ++i) {
            const Mat4 m = composeTrs({d(rng), d(rng), d(rng)}, normalize(Quat{d(rng), d(rng), d(rng), 1.f}),
                                      {1.f + d(rng) * 0.2f, 1.f, 1.f});
            toColumnMajor(m, mats.data() + i * 16);
            const Mat4 m2 = composeTrs({d(rng), d(rng), d(rng)}, normalize(Quat{d(rng), 1.f, d(rng), d(rng)}), {1, 1, 1});
            toColumnMajor(m2, mats2.data() + i * 16);
        }
    }
    const auto pos = randomFloats(nv * 3, 6), nrm = randomFloats(nv * 3, 7);
    std::vector<u16> joints(nv * 4);
    std::vector<f32> weights(nv * 4);
    {
        std::mt19937 rng(8);
        for (usize v = 0; v < nv; ++v) {
            f32 sum = 0.f;
            for (usize k = 0; k < 4; ++k) {
                joints[v * 4 + k] = static_cast<u16>(rng() % nm);
                weights[v * 4 + k] = static_cast<f32>(rng() % 100) + 1.f;
                sum += weights[v * 4 + k];
            }
            for (usize k = 0; k < 4; ++k) {
                weights[v * 4 + k] /= sum;
            }
        }
    }

    auto runAll = [&](const SimdKernels& k) {
        std::vector<std::vector<f32>> out;
        std::vector<f32> o(nf);
        k.lerpFloats(a.data(), b.data(), 0.37f, o.data(), nf);
        out.push_back(o);
        std::vector<f32> acc(a);
        k.accumulateFloats(b.data(), 0.6f, acc.data(), nf);
        out.push_back(acc);
        std::vector<f32> q(nq * 4);
        k.nlerpQuats(qa.data(), qb.data(), 0.42f, q.data(), nq);
        out.push_back(q);
        std::vector<f32> qacc(nq * 4, 0.f);
        k.accumulateQuats(qb.data(), qa.data(), 0.7f, qacc.data(), nq);
        k.accumulateQuats(qa.data(), qa.data(), 0.3f, qacc.data(), nq);
        k.normalizeQuats(qacc.data(), nq);
        out.push_back(qacc);
        std::vector<f32> mm(nm * 16);
        k.multiplyMatrices(mats.data(), mats2.data(), mm.data(), nm);
        out.push_back(mm);
        std::vector<f32> op(nv * 3), on(nv * 3);
        SkinningKernelArgs s;
        s.positions = pos.data();
        s.normals = nrm.data();
        s.joints = joints.data();
        s.weights = weights.data();
        s.palette = mats.data();
        s.paletteSize = nm;
        s.vertexCount = nv;
        s.outPositions = op.data();
        s.outNormals = on.data();
        k.skinLinear4(s);
        out.push_back(op);
        out.push_back(on);
        return out;
    };

    const auto expected = runAll(ref);
    for (SimdPath p : availableSimdPaths()) {
        CAPTURE(simdPathName(p));
        const auto got = runAll(simdKernels(p));
        for (usize i = 0; i < expected.size(); ++i) {
            CAPTURE(i);
            checkClose(expected[i], got[i], 2e-5f);
        }
    }
}

TEST_CASE("SIMD: active path can be switched and restored") {
    const SimdPath before = activeSimdPath();
    REQUIRE(setActiveSimdPath(SimdPath::Scalar).has_value());
    CHECK(activeSimdKernels().path == SimdPath::Scalar);
    REQUIRE(setActiveSimdPath(before).has_value());
    CHECK(activeSimdPath() == before);
}
