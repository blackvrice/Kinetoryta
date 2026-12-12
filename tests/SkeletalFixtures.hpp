#pragma once
// 시험용 골격 · 클립 (여러 시험 파일 공용)
#include <memory>
#include <string>

#include <kinetoryta/clip/AnimationClip.hpp>
#include <kinetoryta/skeleton/Skeleton.hpp>

namespace kinetoryta::testing {

// root → hips → spine → chest → (head, armL → foreArmL → handL, armR → ...), hips → legL → shinL → footL, ...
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
    b.addSocket("weapon", "handR", T(0, 0, 0.1f));
    auto s = b.build();
    return s ? *s : nullptr;
}

// 체인 골격 (벤치마크 · 시험): bone0 → bone1 → ... 각 길이 1
inline std::shared_ptr<const Skeleton> makeChain(u32 n) {
    SkeletonBuilder b;
    for (u32 i = 0; i < n; ++i) {
        b.addBone("bone" + std::to_string(i), i == 0 ? kNoParent : i - 1,
                  Transform::fromTranslation({0, i == 0 ? 0.f : 1.f, 0}));
    }
    auto s = b.build();
    return s ? *s : nullptr;
}

// 걷기 비슷한 클립: 다리 회전 · 골반 이동 (루트 모션)
inline std::shared_ptr<const AnimationClip> makeWalk(f32 duration = 1.f, f32 speed = 1.5f, const char* name = "Walk") {
    ClipBuilder b(name);
    b.setDuration(duration).setLooping(true).setSampleRate(30.f);
    for (int i = 0; i <= 4; ++i) {
        const f32 t = duration * static_cast<f32>(i) / 4.f;
        const f32 phase = static_cast<f32>(i) / 4.f * kTwoPi;
        b.addRotationKey("legL", t, fromAxisAngle({1, 0, 0}, 0.5f * std::sin(phase)));
        b.addRotationKey("legR", t, fromAxisAngle({1, 0, 0}, -0.5f * std::sin(phase)));
        b.addTranslationKey("hips", t, {0, 1.f + 0.03f * std::cos(2.f * phase), -speed * t});
    }
    b.addEvent({NameId::of("FootstepL"), 0.f});
    b.addEvent({NameId::of("FootstepR"), duration * 0.5f});
    RootMotionSettings rm;
    rm.rootBone = "hips";
    b.setRootMotion(rm);
    auto c = b.build();
    return c ? *c : nullptr;
}

} // namespace kinetoryta::testing
