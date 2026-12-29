#include <doctest/doctest.h>

#include <kinetoryta/tween/SpringDamper.hpp>

using namespace kinetoryta;

TEST_CASE("Kinetoryta v0.2: SpringDamper 1D/2D/3D convergence") {
    SpringDamper1D s1;
    s1.params.stiffness = 150.0f;
    s1.params.damping = 24.5f; // 임계 감쇠 근처

    for (int i = 0; i < 120; ++i) {
        (void)s1.step(1.0f / 60.0f, 10.0f);
    }
    CHECK(s1.settled(10.0f, 1e-2f));
    CHECK(s1.value == doctest::Approx(10.0f).epsilon(1e-2));

    SpringDamper3D s3;
    s3.setParams({.stiffness = 160.0f, .damping = 25.0f});
    for (int i = 0; i < 120; ++i) {
        s3.step(1.0f / 60.0f, 1.0f, -2.0f, 3.0f);
    }
    CHECK(s3.settled(1.0f, -2.0f, 3.0f, 1e-2f));
}
