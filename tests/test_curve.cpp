#include <doctest/doctest.h>

#include <kinetoryta/curve/Curve.hpp>
#include <kinetoryta/curve/CurveOps.hpp>
#include <kinetoryta/curve/Easing.hpp>
#include <kinetoryta/curve/Interpolation.hpp>
#include <kinetoryta/curve/QuatCurve.hpp>

using namespace kinetoryta;

TEST_CASE("Easing: every preset maps 0 to 0 and 1 to 1") {
    for (u32 i = 0; i < static_cast<u32>(Easing::Count); ++i) {
        const auto e = static_cast<Easing>(i);
        CAPTURE(easingName(e));
        CHECK(ease(e, 0.f) == doctest::Approx(0.f).epsilon(1e-4));
        CHECK(ease(e, 1.f) == doctest::Approx(1.f).epsilon(1e-4));
    }
}

TEST_CASE("Easing: CSS cubic bezier and steps") {
    const Ease e = Ease::cubicBezier(0.25f, 0.1f, 0.25f, 1.f);
    CHECK(e(0.5f) == doctest::Approx(0.8024f).epsilon(2e-3)); // CSS "ease" 의 알려진 값
    const Ease s = Ease::steps(4);
    CHECK(s(0.1f) == doctest::Approx(0.f));
    CHECK(s(0.3f) == doctest::Approx(0.25f));
}

TEST_CASE("Interpolation: classic spline identities") {
    CHECK(hermite(0.f, 0.f, 1.f, 0.f, 0.5f) == doctest::Approx(0.5f));
    CHECK(catmullRom(0.f, 1.f, 2.f, 3.f, 0.5f) == doctest::Approx(1.5f));
    CHECK(bezier(0.f, 0.f, 1.f, 1.f, 0.5f) == doctest::Approx(0.5f));
    CHECK(bspline(1.f, 1.f, 1.f, 1.f, 0.3f) == doctest::Approx(1.f));
    CHECK(bilinear(0.f, 1.f, 2.f, 3.f, 0.5f, 0.5f) == doctest::Approx(1.5f));
    const f32 cube[8] = {0, 1, 0, 1, 0, 1, 0, 1};
    CHECK(trilinear(cube, 0.25f, 0.5f, 0.5f) == doctest::Approx(0.25f));
    CHECK(stepValue(1.f, 2.f, 0.99f) == doctest::Approx(1.f));
}

TEST_CASE("Interpolation: natural cubic spline passes through points") {
    CubicSpline<f32> s;
    const f32 xs[] = {0.f, 1.f, 2.f, 4.f};
    const f32 ys[] = {0.f, 1.f, 0.f, 2.f};
    REQUIRE(s.build(xs, ys));
    for (int i = 0; i < 4; ++i) {
        CHECK(s.evaluate(xs[i]) == doctest::Approx(ys[i]).epsilon(1e-5));
    }
    const f32 bad[] = {0.f, 0.f, 1.f, 2.f};
    CHECK_FALSE(s.build(bad, ys));
}

TEST_CASE("Curve: linear, constant and cubic keys with cursor cache") {
    Curve<f32> c;
    c.addKey(0.f, 0.f, KeyInterpolation::Linear);
    c.addKey(1.f, 10.f, KeyInterpolation::Constant);
    c.addKey(2.f, 0.f, KeyInterpolation::Cubic);
    c.addKey(3.f, 5.f);
    CurveCursor cur;
    CHECK(c.evaluate(0.5f, cur) == doctest::Approx(5.f));
    CHECK(c.evaluate(1.5f, cur) == doctest::Approx(10.f));
    CHECK(c.evaluate(2.f, cur) == doctest::Approx(0.f));
    // 커서가 뒤로 가도 정답
    CHECK(c.evaluate(0.25f, cur) == doctest::Approx(2.5f));
    // 범위 밖: Constant 외삽
    CHECK(c.evaluate(-1.f) == doctest::Approx(0.f));
    CHECK(c.evaluate(10.f) == doctest::Approx(5.f));
}

TEST_CASE("Curve: extrapolation modes") {
    Curve<f32> c;
    c.addKey(0.f, 0.f, KeyInterpolation::Linear);
    c.addKey(1.f, 1.f, KeyInterpolation::Linear);
    c.postExtrapolation = Extrapolation::Linear;
    CHECK(c.evaluate(2.f) == doctest::Approx(2.f));
    c.postExtrapolation = Extrapolation::Cycle;
    CHECK(c.evaluate(1.25f) == doctest::Approx(0.25f));
    c.postExtrapolation = Extrapolation::CycleWithOffset;
    CHECK(c.evaluate(1.25f) == doctest::Approx(1.25f));
    c.postExtrapolation = Extrapolation::Oscillate;
    CHECK(c.evaluate(1.25f) == doctest::Approx(0.75f));
}

TEST_CASE("Curve: auto tangents do not overshoot monotonic data") {
    Curve<f32> c;
    c.addKey(0.f, 0.f);
    c.addKey(1.f, 1.f);
    c.addKey(2.f, 1.f);
    c.addKey(3.f, 2.f);
    for (f32 t = 0.f; t <= 3.f; t += 0.05f) {
        const f32 v = c.evaluate(t);
        CHECK(v >= -1e-4f);
        CHECK(v <= 2.f + 1e-4f);
        if (t > 1.f && t < 2.f) {
            CHECK(v == doctest::Approx(1.f).epsilon(1e-3)); // 평평한 구간 유지
        }
    }
}

TEST_CASE("Curve: editing keeps order and moveKey returns new index") {
    Curve<f32> c;
    c.addKey(0.f, 0.f);
    c.addKey(1.f, 1.f);
    c.addKey(2.f, 2.f);
    const usize i = c.moveKey(0, 1.5f);
    CHECK(i == 1);
    CHECK(c.keys()[1].time == doctest::Approx(1.5f));
    c.removeKey(0);
    CHECK(c.keyCount() == 2);
}

TEST_CASE("CurveOps: bake, resample, simplify and blend") {
    Curve<f32> c;
    for (int i = 0; i <= 20; ++i) {
        const f32 t = static_cast<f32>(i) * 0.1f;
        c.addKey(t, 2.f * t, KeyInterpolation::Linear); // 직선
    }
    const auto baked = bakeCurve(c, 10.f);
    CHECK(baked.size() == 21);
    const Curve<f32> simple = simplifyCurve(c, 1e-4f);
    CHECK(simple.keyCount() == 2); // 직선은 양 끝만
    CHECK(maxCurveError(c, simple, 60.f) < 1e-3f);
    const Curve<f32> re = resampleCurve(c, 5.f);
    CHECK(re.keyCount() == 11);
    Curve<f32> zero;
    zero.addKey(0.f, 0.f, KeyInterpolation::Linear);
    zero.addKey(2.f, 0.f, KeyInterpolation::Linear);
    const Curve<f32> half = blendCurves(c, zero, 0.5f, 10.f);
    CHECK(half.evaluate(1.f) == doctest::Approx(1.f).epsilon(1e-3));
}

TEST_CASE("QuatCurve: hemisphere alignment avoids long way round") {
    QuatCurve qc(QuatInterpolation::Slerp);
    qc.addKey(0.f, fromAxisAngle({0, 1, 0}, 0.f));
    qc.addKey(1.f, negate(fromAxisAngle({0, 1, 0}, 0.4f)));
    const Quat mid = qc.evaluate(0.5f);
    CHECK(angleBetween(mid, fromAxisAngle({0, 1, 0}, 0.2f)) < 1e-3f);
    QuatCurve sq(QuatInterpolation::Squad);
    sq.addKey(0.f, Quat{});
    sq.addKey(1.f, fromAxisAngle({1, 0, 0}, 1.f));
    sq.addKey(2.f, fromAxisAngle({1, 0, 0}, 2.f));
    CHECK(angleBetween(sq.evaluate(1.f), fromAxisAngle({1, 0, 0}, 1.f)) < 1e-3f);
    CHECK(isNormalized(sq.evaluate(0.7f)));
}
