#include <doctest/doctest.h>

#include <set>
#include <vector>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/procedural/Procedural.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

TEST_CASE("Procedural: noise is deterministic, bounded and continuous") {
    for (f32 x = -10.f; x < 10.f; x += 0.037f) {
        const f32 a = fractalNoise1D(x, 3);
        CHECK(a == fractalNoise1D(x, 3));
        CHECK(a >= -1.f);
        CHECK(a <= 1.f);
        CHECK(std::abs(valueNoise1D(x + 1e-3f, 5) - valueNoise1D(x, 5)) < 0.01f);
    }
    CHECK(valueNoise1D(0.5f, 1) != valueNoise1D(0.5f, 2));
    Random a(42), b(42);
    for (int i = 0; i < 100; ++i) {
        const f32 u = a.uniform();
        CHECK(u == b.uniform());
        CHECK(u >= 0.f);
        CHECK(u < 1.f);
    }
}

TEST_CASE("Procedural: waves and damped oscillation") {
    SineWave w{2.f, 0.5f, 0.f, 1.f};
    CHECK(w.evaluate(0.5f) == doctest::Approx(3.f));
    DampedOscillation d{1.f, 2.f, 3.f};
    CHECK(d.evaluate(0.f) == doctest::Approx(0.f));
    CHECK(std::abs(d.evaluate(3.f)) < 1e-3f);
}

TEST_CASE("Procedural: springs settle and stay stable with large dt") {
    const SpringDamper sp = SpringDamper::critical(4.f);
    Vec3 x{}, v{};
    for (int i = 0; i < 120; ++i) {
        stepSpring(sp, x, v, {1, 2, 3}, 1.f / 60.f);
    }
    CHECK(approxEqual(x, Vec3{1, 2, 3}, 1e-3f));
    f32 y = 0.f, vy = 0.f;
    stepSpring(SpringDamper{2000.f, 10.f}, y, vy, 1.f, 0.5f); // 부분 단계로 안정
    CHECK(std::isfinite(y));
    CHECK(std::abs(y) < 5.f);
    // 임계 감쇠: 넘어서지 않는다
    f32 z = 0.f, vz = 0.f, maxZ = 0.f;
    for (int i = 0; i < 300; ++i) {
        stepSpring(sp, z, vz, 1.f, 1.f / 60.f);
        maxZ = std::max(maxZ, z);
    }
    CHECK(maxZ <= 1.f + 1e-3f);
}

TEST_CASE("Procedural: follow smoothing is frame-rate independent") {
    Vec3 a{}, b{};
    for (int i = 0; i < 60; ++i) {
        a = followSmooth(a, {1, 0, 0}, 0.2f, 1.f / 60.f);
    }
    for (int i = 0; i < 30; ++i) {
        b = followSmooth(b, {1, 0, 0}, 0.2f, 1.f / 30.f);
    }
    CHECK(a.x == doctest::Approx(b.x).epsilon(1e-4));
}

TEST_CASE("Procedural: secondary motion lags then settles; preserves bone lengths") {
    auto s = makeChain(4);
    auto chain = *makeIkChain(*s, 0, 3);
    SecondaryMotion sm;
    REQUIRE(sm.initialize(*s, chain).has_value());
    Pose p(*s);
    sm.reset(*s, p);
    // 캐릭터를 갑자기 옆으로 움직인다
    Transform root = Transform::fromTranslation({0, 0, 1});
    Pose q = p;
    sm.update(*s, q, 1.f / 60.f, root);
    const Vec3 tip = endEffector(*s, q, chain).translation;
    CHECK(std::abs(tip.z) > 1e-3f); // 끝이 뒤처진다 (로컬 기준 -z 쪽)
    for (int i = 0; i < 600; ++i) {
        q = p;
        sm.update(*s, q, 1.f / 60.f, root);
    }
    CHECK(approxEqual(endEffector(*s, q, chain).translation, endEffector(*s, p, chain).translation, 1e-2f));
    std::vector<Transform> m(4);
    chainModelTransforms(*s, q, chain, m);
    for (usize i = 1; i < 4; ++i) {
        CHECK(length(m[i].translation - m[i - 1].translation) == doctest::Approx(1.f).epsilon(1e-4));
    }
    SecondaryMotion bad;
    CHECK_FALSE(bad.initialize(*s, IkChain{{0}}).has_value());
}

TEST_CASE("Procedural: look-at controller turns the head within limits") {
    auto s = makeHumanoid();
    LookAtController c;
    LookAtSettings st;
    st.bones = {*s->findBone("spine"), *s->findBone("chest"), *s->findBone("head")};
    st.distribution = {0.2f, 0.3f, 0.5f};
    st.maxAngle = 0.8f;
    st.timeConstant = 0.05f;
    c.setSettings(st);
    Pose p(*s);
    for (int i = 0; i < 120; ++i) {
        p = Pose(*s);
        c.update(*s, p, {5, 1.7f, 0}, true, 1.f / 60.f); // 오른쪽 90°
    }
    const Vec3 fwd = rotate(modelTransformOf(*s, p, *s->findBone("head")).rotation, {0, 0, -1});
    const f32 ang = std::acos(std::clamp(dot(fwd, Vec3{0, 0, -1}), -1.f, 1.f));
    CHECK(ang == doctest::Approx(0.8f).epsilon(2e-2));
    for (int i = 0; i < 240; ++i) {
        p = Pose(*s);
        c.update(*s, p, {}, false, 1.f / 60.f);
    }
    CHECK(c.currentWeight() < 1e-3f);
}

TEST_CASE("Procedural: breathing, idle variation, camera shake and weapon motion") {
    auto s = makeHumanoid();
    BreathingSettings b;
    b.chest = *s->findBone("chest");
    Pose p(*s);
    applyBreathing(b, p, 1.f); // sin(π/2) = 1
    CHECK(p.scales()[b.chest].x == doctest::Approx(1.02f));

    IdleVariation iv(4, 1.f, 2.f, 9);
    std::set<u32> picks;
    u32 last = kInvalidIndex;
    for (int i = 0; i < 2000; ++i) {
        const u32 v = iv.update(0.05f);
        if (v != kInvalidIndex) {
            CHECK(v >= 1);
            CHECK(v < 4);
            CHECK(v != last);
            last = v;
            picks.insert(v);
            iv.notifyFinished();
        }
    }
    CHECK(picks.size() == 3);

    CameraShake shake;
    CHECK(approxEqual(shake.update(0.016f).translation, Vec3{}, 1e-6f));
    shake.addTrauma(1.f);
    const Transform t = shake.update(0.016f);
    CHECK(length(t.translation) > 0.f);
    CHECK(length(t.translation) < 0.1f);
    for (int i = 0; i < 200; ++i) {
        shake.update(0.016f);
    }
    CHECK(shake.trauma() == 0.f);

    WeaponRecoil recoil;
    recoil.fire();
    const Transform r0 = recoil.update(0.f);
    CHECK(r0.translation.z == doctest::Approx(0.04f));
    Transform r;
    for (int i = 0; i < 120; ++i) {
        r = recoil.update(1.f / 60.f);
    }
    CHECK(length(r.translation) < 1e-3f);

    WeaponSway sway;
    Transform sw;
    for (int i = 0; i < 60; ++i) {
        sw = sway.update({100.f, 0.f}, {}, 1.f / 60.f);
    }
    CHECK(sameRotation(sw.rotation, fromEuler({0.f, -0.08f, 0.f}), 1e-2f));
}
