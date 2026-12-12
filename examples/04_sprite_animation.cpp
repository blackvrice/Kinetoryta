// 4. Sprite Animation — 스프라이트 시트 · 프레임 클립 · 방향 · 뒤집기 · 이벤트 · 상태 전환.
//    텍스처 로딩 · 그리기는 Thesoryta · Graphics SDK 몫 — 여기서는 "어느 영역을 어떻게" 만 정한다.
#include "common/ExampleRig.hpp"

#include <kinetoryta/sprite/Sprite.hpp>

using namespace kinetoryta;

int main() {
    auto sheet = SpriteSheet::grid(16, 256, 128, 32, 32); // 8 x 4 칸 중 16 개
    EXAMPLE_CHECK(sheet.has_value());
    auto idle = std::make_shared<SpriteClip>(SpriteClip::fromRange("idle", 0, 4, 6.f));
    auto run = std::make_shared<SpriteClip>(SpriteClip::fromRange("run", 8, 6, 12.f));
    run->addEvent({NameId::of("step"), 0.1f});
    run->addEvent({NameId::of("step"), 0.35f});
    EXAMPLE_CHECK(idle->validate().has_value() && run->validate().has_value());

    SpriteController ctrl;
    const u32 sIdle = ctrl.addState("idle", idle);
    const u32 sRun = ctrl.addState("run", run);
    ctrl.addTransition({sIdle, sRun, SpriteCondition::Moving});
    ctrl.addTransition({sRun, sIdle, SpriteCondition::Still});
    EXAMPLE_CHECK(ctrl.validate().has_value());
    ctrl.start(sIdle);

    EventQueue events;
    int steps = 0;
    for (int frame = 0; frame < 90; ++frame) {
        const Vec2 velocity = frame < 30 ? Vec2{0, 0} : frame < 70 ? Vec2{-3, 0} : Vec2{0, 0};
        events.clear();
        ctrl.update(1.f / 60.f, velocity, &events);
        ctrl.animator().flipWithVelocity(velocity);
        steps += static_cast<int>(events.size());
        if (frame % 15 == 0) {
            const SpriteDrawState d = ctrl.animator().drawState();
            const SpriteRegion& r = sheet->region(d.region);
            std::printf("frame %2d state %-4s region %2u px(%3.0f,%3.0f) uv(%.3f,%.3f) flipX %d\n", frame,
                        ctrl.stateName(ctrl.state()).c_str(), d.region, r.pixels.x, r.pixels.y, r.uv.x, r.uv.y, d.flipX);
        }
    }
    std::printf("step events: %d\n", steps);
    EXAMPLE_CHECK(steps > 0);
    EXAMPLE_CHECK(ctrl.state() == sIdle);
    EXAMPLE_CHECK(ctrl.animator().drawState().flipX); // 왼쪽으로 달린 뒤 그대로
    return 0;
}
