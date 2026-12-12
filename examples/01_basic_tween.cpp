// 1. Basic Tween — 값 하나를 0.25 초 동안 CubicOut 으로, 완료 콜백 · 반복 · 시퀀스.
#include "common/ExampleRig.hpp"

#include <kinetoryta/tween/TweenGroup.hpp>

using namespace kinetoryta;

int main() {
    f32 opacity = 0.f;
    bool done = false;
    Tween<f32> tween;
    tween.from(0.f).to(1.f).duration(0.25f).ease(Easing::CubicOut).onUpdate([&](f32 v) { opacity = v; }).onComplete([&] {
        done = true;
    });
    tween.play();
    for (int frame = 0; frame < 20 && !done; ++frame) {
        tween.update(1.f / 60.f);
        std::printf("frame %2d opacity %.3f\n", frame, opacity);
    }
    EXAMPLE_CHECK(done && opacity == 1.f);

    // 왕복 (ping-pong) 2 회: 0 → 1 → 0
    Vec2 pos{};
    Tween<Vec2> slide;
    slide.from({0, 0}).to({100, 0}).duration(0.5f).ease(Easing::SineInOut).pingPong(2).onUpdate([&](Vec2 v) { pos = v; });
    slide.play();
    for (int i = 0; i < 60; ++i) {
        slide.update(1.f / 60.f);
    }
    std::printf("ping-pong end x = %.2f\n", pos.x);
    EXAMPLE_CHECK(std::abs(pos.x) < 1e-3f);

    // 순차: 이동 → 0.1 초 쉼 → 크기
    f32 x = 0.f, scale = 1.f;
    TweenGroup seq(TweenGroup::Mode::Sequence);
    seq.add(Tween<f32>().from(0.f).to(10.f).duration(0.2f).onUpdate([&](f32 v) { x = v; }));
    seq.addInterval(0.1f);
    seq.add(Tween<f32>().from(1.f).to(2.f).duration(0.2f).ease(Easing::BackOut).onUpdate([&](f32 v) { scale = v; }));
    seq.play();
    for (int i = 0; i < 40; ++i) {
        seq.update(1.f / 60.f);
    }
    std::printf("sequence: x %.2f scale %.2f\n", x, scale);
    EXAMPLE_CHECK(x == 10.f && std::abs(scale - 2.f) < 1e-4f);
    return 0;
}
