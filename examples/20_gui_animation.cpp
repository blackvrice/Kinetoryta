// 20. GUI Animation — CSS 와 같은 Transition · Keyframe Animation · Spring 을 위젯에 무관하게.
//     GXML/GCSS 파싱과 위젯 적용은 Genesyra 몫: 여기서는 changes() 를 출력하는 가짜 위젯으로 대신한다.
//     위젯이 사라지면 (LifetimeOwner 소멸) 애니메이션이 콜백 없이 정리된다 — 해제 후 사용 없음.
#include "common/ExampleRig.hpp"

#include <limits>
#include <memory>

#include <kinetoryta/tween/PropertyAnimation.hpp>

using namespace kinetoryta;

struct Button {
    TargetId id;
    LifetimeOwner life{};
    f32 opacity = 1.f;
    Color background{0.2f, 0.2f, 0.2f, 1.f};
    Vec2 position{};
};

int main() {
    const PropertyId opacity = NameId::of("opacity"), background = NameId::of("background"), position = NameId::of("position");
    PropertyAnimator anim;
    auto button = std::make_unique<Button>(Button{1});
    anim.addTarget(button->id, button->life.token());

    // GCSS 예:  transition: background 0.15s ease-out, position spring;
    TransitionSpec bg;
    bg.property = background;
    bg.duration = 0.15f;
    bg.ease = Easing::EaseOut;
    anim.setTransition(button->id, bg);
    TransitionSpec pos;
    pos.property = position;
    pos.spring = true;
    anim.setTransition(button->id, pos);
    anim.setValue(button->id, background, button->background, false);
    anim.setValue(button->id, position, button->position, false);

    auto apply = [&] { // Genesyra 가 하는 일: 바뀐 값을 위젯에
        for (const PropertyChange& c : anim.changes()) {
            if (c.property == opacity) {
                button->opacity = std::get<f32>(c.value);
            } else if (c.property == background) {
                button->background = std::get<Color>(c.value);
            } else if (c.property == position) {
                button->position = std::get<Vec2>(c.value);
            }
        }
    };

    // hover: 배경색 전이 + 위치 스프링
    anim.setValue(button->id, background, Color{0.3f, 0.5f, 0.9f, 1.f});
    anim.setValue(button->id, position, Vec2{0.f, -4.f});
    for (int i = 0; i < 6; ++i) {
        anim.update(1.f / 30.f);
        apply();
        std::printf("hover %d: background (%.2f, %.2f, %.2f) y %.2f\n", i, button->background.r, button->background.g,
                    button->background.b, button->position.y);
    }

    // @keyframes pulse { from { opacity: 1 } 50% { opacity: .4 } to { opacity: 1 } } — 무한 반복
    KeyframeAnimationSpec pulse;
    pulse.name = NameId::of("pulse");
    pulse.duration = 1.f;
    pulse.iterationCount = std::numeric_limits<f32>::infinity();
    pulse.stops = {{0.f, {{opacity, 1.f}}}, {0.5f, {{opacity, 0.4f}}, Easing::SineInOut}, {1.f, {{opacity, 1.f}}}};
    anim.play(button->id, pulse);
    for (int i = 0; i < 4; ++i) {
        anim.update(0.25f);
        apply();
        std::printf("pulse t=%.2f opacity %.2f\n", 0.25f * static_cast<f32>(i + 1), button->opacity);
    }
    EXAMPLE_CHECK(anim.active());

    // 위젯 삭제: 다음 update 에서 대상이 지워지고 아무것도 쓰지 않는다
    button.reset();
    anim.update(1.f / 30.f);
    std::printf("after widget destroyed: targets %zu, changes %zu\n", anim.targetCount(), anim.changes().size());
    EXAMPLE_CHECK(anim.targetCount() == 0 && anim.changes().empty());
    return 0;
}
