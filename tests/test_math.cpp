#include <doctest/doctest.h>

#include <kinetoryta/math/Color.hpp>
#include <kinetoryta/math/Coordinate.hpp>
#include <kinetoryta/math/DualQuat.hpp>
#include <kinetoryta/math/Math.hpp>
#include <kinetoryta/math/Matrix.hpp>
#include <kinetoryta/math/Transform.hpp>

using namespace kinetoryta;

namespace {
bool near(f32 a, f32 b, f32 tol = 1e-4f) {
    return std::abs(a - b) <= tol;
}
} // namespace

TEST_CASE("Math: quaternion multiply applies right operand first") {
    const Quat qx = fromAxisAngle({1, 0, 0}, kHalfPi);
    const Quat qy = fromAxisAngle({0, 1, 0}, kHalfPi);
    // qy * qx: 먼저 X 로 90°, 다음 Y 로 90°. (0,1,0) → X90 → (0,0,1) → Y90 → (1,0,0)
    const Vec3 v = rotate(qy * qx, Vec3{0, 1, 0});
    CHECK(approxEqual(v, Vec3{1, 0, 0}, 1e-5f));
}

TEST_CASE("Math: quaternion inverse and normalization") {
    const Quat q = normalize(Quat{0.3f, -0.2f, 0.5f, 0.8f});
    CHECK(isNormalized(q));
    const Quat id = q * inverse(q);
    CHECK(sameRotation(id, Quat{}));
    CHECK(near(length(normalize(Quat{0, 0, 0, 5})), 1.f));
}

TEST_CASE("Math: slerp and nlerp take the shortest path across hemispheres") {
    const Quat a = fromAxisAngle({0, 1, 0}, 0.1f);
    const Quat b = negate(fromAxisAngle({0, 1, 0}, 0.3f)); // 같은 회전, 반대 부호
    const Quat s = slerp(a, b, 0.5f);
    const Quat n = nlerp(a, b, 0.5f);
    CHECK(near(angleBetween(s, fromAxisAngle({0, 1, 0}, 0.2f)), 0.f, 1e-3f));
    CHECK(near(angleBetween(n, fromAxisAngle({0, 1, 0}, 0.2f)), 0.f, 1e-3f));
}

TEST_CASE("Math: euler round trip for every order") {
    const Vec3 angles{0.3f, -0.4f, 0.7f};
    for (auto order : {EulerOrder::XYZ, EulerOrder::XZY, EulerOrder::YXZ, EulerOrder::YZX, EulerOrder::ZXY,
                       EulerOrder::ZYX}) {
        const Quat q = fromEuler(angles, order);
        const Vec3 back = toEuler(q, order);
        CHECK(sameRotation(fromEuler(back, order), q));
    }
}

TEST_CASE("Math: axis angle and swing twist") {
    const Quat q = fromAxisAngle({0, 0, 1}, 1.2f);
    const AxisAngle aa = toAxisAngle(q);
    CHECK(near(aa.angle, 1.2f));
    CHECK(approxEqual(aa.axis, Vec3{0, 0, 1}, 1e-5f));
    const Quat combo = fromAxisAngle({1, 0, 0}, 0.5f) * fromAxisAngle({0, 1, 0}, 0.8f);
    Quat swing, twist;
    swingTwist(combo, {0, 1, 0}, swing, twist);
    CHECK(sameRotation(swing * twist, combo));
}

TEST_CASE("Math: TRS compose and decompose including negative scale") {
    const Quat r = fromAxisAngle(normalize(Vec3{1, 2, 3}), 0.9f);
    const Mat4 m = composeTrs({1, 2, 3}, r, {2, 3, 4});
    Vec3 t, s;
    Quat r2;
    CHECK(decomposeTrs(m, t, r2, s));
    CHECK(approxEqual(t, Vec3{1, 2, 3}, 1e-4f));
    CHECK(approxEqual(s, Vec3{2, 3, 4}, 1e-4f));
    CHECK(sameRotation(r, r2));

    const Mat4 mn = composeTrs({0, 0, 0}, r, {-1, 1, 1});
    CHECK(decomposeTrs(mn, t, r2, s));
    CHECK(s.x < 0.f);
    CHECK(approxEqual(composeTrs(t, r2, s), mn, 1e-4f));
}

TEST_CASE("Math: affine inverse matches general inverse") {
    const Mat4 m = composeTrs({4, -1, 2}, fromAxisAngle({0, 1, 0}, 0.7f), {2, 2, 2});
    const auto a = inverseAffine(m);
    const auto g = inverse(m);
    REQUIRE(a.has_value());
    REQUIRE(g.has_value());
    CHECK(approxEqual(*a, *g, 1e-4f));
    CHECK(approxEqual(m * *a, Mat4::identity(), 1e-4f));
}

TEST_CASE("Math: transform combine matches matrix product (uniform scale)") {
    const Transform parent{{1, 0, 0}, fromAxisAngle({0, 0, 1}, 0.5f), {2, 2, 2}};
    const Transform local{{0, 1, 0}, fromAxisAngle({1, 0, 0}, 0.3f), {1, 1, 1}};
    const Transform w = combine(parent, local);
    CHECK(approxEqual(toMat4(w), toMat4(parent) * toMat4(local), 1e-4f));
    CHECK(approxEqual(relative(parent, w), local, 1e-4f));
    CHECK(approxEqual(combine(w, inverse(w)), Transform{}, 1e-4f));
}

TEST_CASE("Math: parent-child propagation") {
    const Transform local[3] = {Transform::fromTranslation({0, 1, 0}), Transform::fromTranslation({0, 1, 0}),
                                Transform::fromRotation(fromAxisAngle({0, 0, 1}, kHalfPi))};
    const u32 parents[3] = {kInvalidIndex, 0, 1};
    Transform world[3];
    propagateTransforms(local, parents, 3, world);
    CHECK(approxEqual(world[1].translation, Vec3{0, 2, 0}, 1e-5f));
    CHECK(approxEqual(transformPoint(world[2], {1, 0, 0}), Vec3{0, 3, 0}, 1e-5f));
}

TEST_CASE("Math: dual quaternion transforms like the rigid matrix") {
    const Quat r = fromAxisAngle({0, 1, 0}, 1.f);
    const Vec3 t{1, 2, 3};
    const DualQuat dq = DualQuat::fromRigid(r, t);
    const Vec3 p{0.5f, -1.f, 2.f};
    CHECK(approxEqual(transformPoint(dq, p), rotate(r, p) + t, 1e-5f));
    CHECK(approxEqual(translationOf(dq), t, 1e-5f));
}

TEST_CASE("Math: coordinate conversion Z-up to canonical Y-up") {
    const CoordinateSystem zup{Axis::PosZ, Axis::PosY, Handedness::Right};
    const CoordinateConverter c(zup, kCanonicalSpace);
    REQUIRE(c.valid());
    CHECK_FALSE(c.flipsHandedness());
    CHECK(approxEqual(c.convertVector({0, 0, 1}), Vec3{0, 1, 0}, 1e-5f)); // up → up
    CHECK(approxEqual(c.convertVector({0, 1, 0}), Vec3{0, 0, -1}, 1e-5f)); // forward → forward
    const CoordinateSystem lh{Axis::PosY, Axis::PosZ, Handedness::Left};
    CHECK(CoordinateConverter(lh, kCanonicalSpace).flipsHandedness());
}

TEST_CASE("Math: color space conversions round trip") {
    for (f32 v : {0.f, 0.02f, 0.25f, 0.5f, 0.75f, 1.f}) {
        CHECK(near(linearToSrgb(srgbToLinear(v)), v, 1e-4f));
    }
    const Color mid = lerpColorLinearSpace({0, 0, 0, 1}, {1, 1, 1, 1}, 0.5f);
    CHECK(mid.r > 0.5f); // 선형 공간 중간 → sRGB 로는 0.5 보다 밝다
}
