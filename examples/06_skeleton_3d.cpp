// 6. 3D Skeleton Animation — 골격 정의 공유 · 클립 공유 · 재생 · 포즈 → 계층 변환 → 스키닝 팔레트.
//    포즈 계산 · 계층 변환 · 팔레트 생성은 서로 다른 단계다 (각각 따로 쓸 수 있다).
#include "common/ExampleRig.hpp"

#include <vector>

#include <kinetoryta/player/AnimationPlayer.hpp>
#include <kinetoryta/skinning/Skinning.hpp>

using namespace kinetoryta;

int main() {
    auto skeleton = example::makeHumanoid(); // 불변 · 여러 인스턴스가 공유
    auto walk = example::makeWalk();         // 불변 · 공유 (복사 없음)
    std::printf("skeleton: %u bones, clip '%s' %.2f s, %zu bone tracks\n", skeleton->boneCount(),
                std::string(walk->name()).c_str(), walk->duration(), walk->boneTracks().size());
    for (u32 i = 0; i < skeleton->boneCount(); ++i) {
        const BoneIndex p = skeleton->parent(i);
        std::printf("  [%2u] %-9s parent %s\n", i, std::string(skeleton->boneName(i)).c_str(),
                    p == kNoParent ? "-" : std::string(skeleton->boneName(p)).c_str());
    }

    // 캐릭터 세 명이 같은 골격 · 클립을 다른 위상으로 재생
    std::vector<AnimationPlayer> players;
    std::vector<Pose> poses;
    for (int c = 0; c < 3; ++c) {
        players.emplace_back(skeleton);
        PlayOptions o;
        o.startTime = 0.3f * static_cast<f32>(c);
        EXAMPLE_CHECK(players.back().play(walk, o).has_value());
        poses.emplace_back(*skeleton);
    }
    std::vector<Mat4> model(skeleton->boneCount()), palette(skeleton->boneCount());
    const BoneIndex footL = *skeleton->findBone("footL");
    for (int frame = 0; frame < 30; ++frame) {
        for (usize c = 0; c < players.size(); ++c) {
            players[c].update(1.f / 30.f);
            players[c].evaluate(poses[c]); // 1) 로컬 포즈
        }
    }
    for (usize c = 0; c < players.size(); ++c) {
        computeModelMatrices(*skeleton, poses[c], model);       // 2) 계층 (모델 공간)
        computeSkinningPalette(*skeleton, model, palette);      // 3) 스키닝 행렬 (GPU 로 올릴 값)
        const Vec4 foot = model[footL].columns[3];
        std::printf("character %zu: t=%.2f footL model (%.3f, %.3f, %.3f)\n", c, players[c].time(), foot.x, foot.y, foot.z);
    }
    EXAMPLE_CHECK(players[0].time() != players[1].time());
    EXAMPLE_CHECK(walk.use_count() >= 4); // 클립 하나를 공유
    return 0;
}
