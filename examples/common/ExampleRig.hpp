#pragma once
// 예제 공용: 작은 사람형 골격 · 걷기 클립 · 확인 매크로. 렌더링 없이 (headless) 콘솔에 결과를 쓴다.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#include <kinetoryta/clip/AnimationClip.hpp>
#include <kinetoryta/skeleton/Skeleton.hpp>

// 예제가 기대한 결과를 확인한다 (실패하면 종료 코드 1 — ctest 가 예제도 돌린다)
#define EXAMPLE_CHECK(cond)                                                                                            \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);                              \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (0)

namespace example {
using namespace kinetoryta;

// root → hips → spine → chest → head / 팔 / 다리 (미터, +Y 위, -Z 앞)
inline std::shared_ptr<const Skeleton> makeHumanoid(f32 scale = 1.f) {
    SkeletonBuilder b;
    auto T = [scale](f32 x, f32 y, f32 z) { return Transform::fromTranslation(Vec3{x, y, z} * scale); };
    b.addBone("root", "", {});
    b.addBone("hips", "root", T(0, 1, 0));
    b.addBone("spine", "hips", T(0, 0.2f, 0));
    b.addBone("chest", "spine", T(0, 0.2f, 0));
    b.addBone("head", "chest", T(0, 0.3f, 0));
    b.addBone("armL", "chest", T(0.2f, 0.2f, 0));
    b.addBone("foreArmL", "armL", T(0.3f, 0, 0));
    b.addBone("handL", "foreArmL", T(0.25f, 0, 0));
    b.addBone("armR", "chest", T(-0.2f, 0.2f, 0));
    b.addBone("foreArmR", "armR", T(-0.3f, 0, 0));
    b.addBone("handR", "foreArmR", T(-0.25f, 0, 0));
    b.addBone("legL", "hips", T(0.1f, -0.05f, 0));
    b.addBone("shinL", "legL", T(0, -0.45f, 0));
    b.addBone("footL", "shinL", T(0, -0.45f, 0));
    b.addBone("legR", "hips", T(-0.1f, -0.05f, 0));
    b.addBone("shinR", "legR", T(0, -0.45f, 0));
    b.addBone("footR", "shinR", T(0, -0.45f, 0));
    auto s = b.build();
    EXAMPLE_CHECK(s.has_value());
    return *s;
}

// 다리를 흔들고 골반이 -Z 로 speed m/s 움직이는 반복 클립 + 발소리 이벤트
inline std::shared_ptr<const AnimationClip> makeWalk(const char* name = "Walk", f32 duration = 1.f, f32 speed = 1.5f,
                                                     f32 swing = 0.5f) {
    ClipBuilder b(name);
    b.setDuration(duration).setSampleRate(30.f).setLooping(true);
    for (int i = 0; i <= 30; ++i) {
        const f32 t = duration * static_cast<f32>(i) / 30.f;
        const f32 a = swing * std::sin(t / duration * 2.f * kPi);
        b.addRotationKey("legL", t, fromAxisAngle({1, 0, 0}, a));
        b.addRotationKey("legR", t, fromAxisAngle({1, 0, 0}, -a));
        b.addRotationKey("armL", t, fromAxisAngle({1, 0, 0}, -0.5f * a));
        b.addTranslationKey("hips", t, {0.f, 1.f, -speed * t});
    }
    b.addEvent({NameId::of("FootL"), 0.25f * duration});
    b.addEvent({NameId::of("FootR"), 0.75f * duration});
    b.setRootMotion({"hips"});
    auto c = b.build();
    EXAMPLE_CHECK(c.has_value());
    return *c;
}

// 한 뼈만 일정한 회전 (자세 클립)
inline std::shared_ptr<const AnimationClip> makePoseClip(const char* name, const char* bone, Vec3 axis, f32 angle,
                                                         f32 duration = 1.f) {
    ClipBuilder b(name);
    b.setDuration(duration).setLooping(true);
    b.addRotationKey(bone, 0.f, fromAxisAngle(axis, angle));
    b.addRotationKey(bone, duration, fromAxisAngle(axis, angle));
    auto c = b.build();
    EXAMPLE_CHECK(c.has_value());
    return *c;
}

inline void printVec(const char* label, Vec3 v) {
    std::printf("%s (%.3f, %.3f, %.3f)\n", label, v.x, v.y, v.z);
}

} // namespace example
