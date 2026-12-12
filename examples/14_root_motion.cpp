// 14. Root Motion — 클립에서 수평 이동 · 회전을 뽑아 (제자리 포즈) 응용에 넘긴다. 반복 경계 · 교차 페이드 혼합.
//     실제 오브젝트 이동 · 충돌 · 네트워크 권위 상태는 상위 시스템 몫 — 여기서는 누적기에 더하기만 한다.
#include "common/ExampleRig.hpp"

#include <kinetoryta/player/AnimationPlayer.hpp>

using namespace kinetoryta;

int main() {
    auto s = example::makeHumanoid();
    auto walk = example::makeWalk("Walk", 1.f, 1.5f);
    auto run = example::makeWalk("Run", 0.7f, 4.f);
    AnimationPlayer player(s);
    EXAMPLE_CHECK(player.play(walk).has_value());
    RootMotionAccumulator character; // 응용의 캐릭터 위치 (여기서는 단순 누적)
    Pose pose(*s);
    const BoneIndex hips = *s->findBone("hips");
    for (int tick = 1; tick <= 120; ++tick) {
        if (tick == 60) {
            EXAMPLE_CHECK(player.crossFade(run, 0.5f).has_value()); // 속도가 가중치로 섞인다
        }
        player.update(1.f / 60.f);
        player.evaluate(pose);
        const RootMotionDelta& d = player.rootMotionDelta();
        character.apply(d);
        EXAMPLE_CHECK(std::abs(pose.translations()[hips].z) < 1e-3f); // 제자리 (in-place)
        if (tick % 20 == 0) {
            std::printf("tick %3d  delta z %+.4f m  character z %+.3f m\n", tick, d.translation.z, character.position.z);
        }
    }
    // 첫 1 초: 1.5 m (반복 경계를 넘어도 튀지 않는다), 다음 1 초: 페이드 후 4 m/s
    std::printf("total distance %.3f m\n", -character.position.z);
    EXAMPLE_CHECK(character.position.z < -4.f && character.position.z > -5.6f);
    return 0;
}
