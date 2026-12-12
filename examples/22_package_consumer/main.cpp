// 22. Binary Package Consumer (C++) — 설치된 헤더 · 라이브러리만 쓴다.
#include <cmath>
#include <cstdio>

#include <kinetoryta/core/Version.hpp>
#include <kinetoryta/player/AnimationPlayer.hpp>
#include <kinetoryta/tween/Tween.hpp>

using namespace kinetoryta;

int main() {
    std::printf("Kinetoryta %s\n", KINETORYTA_VERSION_STRING);

    float opacity = 0.f;
    Tween<f32> tween;
    tween.from(0.f).to(1.f).duration(0.25f).ease(Easing::CubicOut).onUpdate([&](f32 v) { opacity = v; });
    tween.play();
    for (int i = 0; i < 20; ++i) {
        tween.update(1.f / 60.f);
    }

    SkeletonBuilder b;
    b.addBone("root", "", {});
    b.addBone("arm", "root", Transform::fromTranslation({0, 1, 0}));
    auto skeleton = b.build();
    ClipBuilder cb("Raise");
    cb.setDuration(1.f);
    cb.addRotationKey("arm", 0.f, Quat{});
    cb.addRotationKey("arm", 1.f, fromAxisAngle({0, 0, 1}, 1.f));
    auto clip = cb.build();
    if (!skeleton || !clip) {
        return 1;
    }
    AnimationPlayer player(*skeleton);
    if (!player.play(*clip)) {
        return 1;
    }
    player.update(0.5f);
    Pose pose(**skeleton);
    player.evaluate(pose);
    const f32 angle = toAxisAngle(pose.rotations()[1]).angle;
    std::printf("tween opacity %.3f, arm angle at 0.5 s %.3f rad\n", opacity, angle);
    return (opacity == 1.f && std::abs(angle - 0.5f) < 1e-4f) ? 0 : 1;
}
