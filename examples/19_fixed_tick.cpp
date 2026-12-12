// 19. Fixed Tick Animation — 시뮬레이션은 고정 60 Hz 틱 (이벤트 · 루트 모션), 렌더 프레임은 마지막 두 틱 포즈를 보간.
//     같은 입력이면 렌더 프레임률이 달라도 틱 결과 (이벤트 수 · 위치) 가 같다 (같은 플랫폼 기준).
#include "common/ExampleRig.hpp"

#include <cmath>

#include <kinetoryta/blend/Blend.hpp>
#include <kinetoryta/player/AnimationPlayer.hpp>
#include <kinetoryta/time/Time.hpp>

using namespace kinetoryta;

struct TickResult {
    u64 ticks = 0;
    u64 events = 0;
    f32 z = 0.f;
};

TickResult simulate(f64 renderDelta, f64 seconds, bool print) {
    auto s = example::makeHumanoid();
    auto walk = example::makeWalk();
    AnimationPlayer player(s);
    (void)player.play(walk);
    FixedTicker ticker(1.0 / 60.0);
    Pose previous(*s), current(*s), render(*s);
    RootMotionAccumulator root;
    EventQueue events;
    TickResult r;
    // 틱 수로 비교한다 (렌더 Δt 를 실수로 더하면 경계에서 틱 하나가 다음 프레임으로 밀릴 수 있다)
    const u64 targetTicks = static_cast<u64>(std::llround(seconds * 60.0));
    while (ticker.tick() < targetTicks) {
        const u32 ticks = ticker.advance(renderDelta);
        for (u32 i = 0; i < ticks && r.ticks < targetTicks; ++i) { // 게임 플레이에 영향 주는 상태는 틱에서만
            ++r.ticks;
            previous = current;
            events.clear();
            player.update(static_cast<f32>(ticker.fixedDelta()), &events);
            player.evaluate(current);
            root.apply(player.rootMotionDelta());
            r.events += events.size();
        }
        blendPoses(previous, current, static_cast<f32>(ticker.alpha()), render); // 렌더 보간 (이벤트 없음)
        if (print && ticks == 0) {
            std::printf("  render frame without a tick: alpha %.2f\n", ticker.alpha());
        }
    }
    r.z = root.position.z;
    return r;
}

int main() {
    const TickResult a = simulate(1.0 / 144.0, 2.0, false); // 144 Hz 모니터
    const TickResult b = simulate(1.0 / 30.0, 2.0, false);  // 30 Hz
    const TickResult c = simulate(1.0 / 50.0, 2.0, false);  // 50 Hz (틱과 어긋남)
    std::printf("144 Hz render: %llu footstep events, root z %.4f\n", static_cast<unsigned long long>(a.events), a.z);
    std::printf(" 30 Hz render: %llu footstep events, root z %.4f\n", static_cast<unsigned long long>(b.events), b.z);
    std::printf(" 50 Hz render: %llu footstep events, root z %.4f\n", static_cast<unsigned long long>(c.events), c.z);
    EXAMPLE_CHECK(a.events == b.events && b.events == c.events);
    EXAMPLE_CHECK(a.z == b.z && b.z == c.z); // 같은 틱 순서 → 같은 값
    std::printf("tick time for tick 120 at 60 Hz: %.3f s (tick x dt, no accumulated drift)\n", fixedTickTime(120, 1.0 / 60.0));
    return 0;
}
