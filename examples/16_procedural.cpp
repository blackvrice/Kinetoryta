// 16. Procedural Animation — 노이즈 · 사인파 · 스프링 · 2차 움직임 (꼬리) · 시선 · 호흡 · 카메라 흔들림 · 무기 흔들림/반동.
//     물리 충돌 · 강체는 Dynamoryta 몫 — 여기의 스프링은 가벼운 자세 계산용이다.
#include "common/ExampleRig.hpp"

#include <kinetoryta/procedural/Procedural.hpp>

using namespace kinetoryta;

int main() {
    // 노이즈 (결정적) · 감쇠 진동
    std::printf("value noise:");
    for (int i = 0; i < 5; ++i) {
        std::printf(" %.3f", fractalNoise1D(static_cast<f32>(i) * 0.37f, 42, 3));
    }
    std::printf("\n");
    EXAMPLE_CHECK(fractalNoise1D(1.23f, 42, 3) == fractalNoise1D(1.23f, 42, 3));

    // 스프링 (임계 감쇠, 하위 단계) — 큰 Δt 에서도 안정
    Vec3 v{}, vel{};
    const SpringDamper spring = SpringDamper::critical(3.f);
    for (int i = 0; i < 10; ++i) {
        stepSpring(spring, v, vel, {1, 0, 0}, 0.1f);
    }
    std::printf("spring after 1 s: x %.4f\n", v.x);
    EXAMPLE_CHECK(v.x > 0.95f && v.x <= 1.0001f);

    // 2차 움직임: 머리에 붙은 4 마디 꼬리, 캐릭터가 갑자기 움직이면 늦게 따라온다
    SkeletonBuilder b;
    b.addBone("root", "", {});
    b.addBone("head", "root", Transform::fromTranslation({0, 1.6f, 0}));
    for (int i = 0; i < 4; ++i) {
        b.addBone("tail" + std::to_string(i), i == 0 ? "head" : "tail" + std::to_string(i - 1),
                  Transform::fromTranslation({0, -0.1f, 0.05f}));
    }
    auto s = *b.build();
    Pose pose(*s);
    SecondaryMotion tail;
    EXAMPLE_CHECK(tail.initialize(*s, *makeIkChain(*s, "tail0", "tail3")).has_value());
    tail.reset(*s, pose);
    Transform world{};
    for (int i = 0; i < 60; ++i) {
        world.translation.x = i < 10 ? 0.f : 1.f; // 순간 이동 (관성)
        pose.setRest(*s);
        tail.update(*s, pose, 1.f / 60.f, world);
        if (i == 12 || i == 59) {
            std::printf("frame %2d tail0 swing %.3f rad\n", i, toAxisAngle(pose.rotations()[*s->findBone("tail0")]).angle);
        }
    }

    // 시선 (각도 제한 · 부드럽게)
    auto human = example::makeHumanoid();
    Pose hp(*human);
    LookAtController look;
    LookAtSettings ls;
    ls.bones = {*human->findBone("spine"), *human->findBone("chest"), *human->findBone("head")};
    ls.distribution = {0.2f, 0.3f, 0.5f};
    look.setSettings(ls);
    for (int i = 0; i < 30; ++i) {
        hp.setRest(*human);
        look.update(*human, hp, {2.f, 1.7f, -1.f}, true, 1.f / 30.f);
    }
    std::printf("look-at weight %.2f, head yaw %.3f rad\n", look.currentWeight(),
                toAxisAngle(hp.rotations()[*human->findBone("head")]).angle);

    // 호흡 · 카메라 흔들림 · 무기
    BreathingSettings breath;
    breath.chest = *human->findBone("chest");
    hp.setRest(*human);
    applyBreathing(breath, hp, 1.f);
    std::printf("breathing chest scale %.3f\n", hp.scales()[breath.chest].x);
    CameraShake shake;
    shake.addTrauma(0.8f);
    const Transform cam = shake.update(1.f / 60.f);
    std::printf("camera shake offset %.4f m, trauma %.2f\n", length(cam.translation), shake.trauma());
    WeaponSway sway;
    const Transform sw = sway.update({0.05f, 0.f}, {1.f, 0.f, 0.f}, 1.f / 60.f);
    WeaponRecoil recoil;
    recoil.fire();
    const Transform rc = recoil.update(1.f / 60.f);
    std::printf("weapon sway x %.4f, recoil kick z %.4f\n", sw.translation.x, rc.translation.z);
    return 0;
}
