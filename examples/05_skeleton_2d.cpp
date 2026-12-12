// 5. 2D Skeleton Animation — 2D 뼈 (Z 축 회전) · 2D 메쉬 변형 · 2D IK.
//    2D 골격은 3D 골격을 Z 회전만 써서 표현한다 (Transform2D ↔ Transform 변환 제공).
#include "common/ExampleRig.hpp"

#include <vector>

#include <kinetoryta/kinematics/Ik.hpp>
#include <kinetoryta/pose/Pose.hpp>
#include <kinetoryta/skeletal/Skeletal2D.hpp>
#include <kinetoryta/skinning/Skinning.hpp>

using namespace kinetoryta;

int main() {
    // 팔: shoulder → elbow → wrist (각 1 단위, +X 방향)
    SkeletonBuilder b;
    b.addBone("shoulder", "", toTransform3D(Transform2D{{0, 0}, 0.f, {1, 1}}));
    b.addBone("elbow", "shoulder", toTransform3D(Transform2D{{1, 0}, 0.f, {1, 1}}));
    b.addBone("wrist", "elbow", toTransform3D(Transform2D{{1, 0}, 0.f, {1, 1}}));
    auto s = *b.build();

    // 2D 회전 키프레임 클립 (Z 축)
    ClipBuilder cb("wave");
    cb.setDuration(1.f).setLooping(true);
    for (int i = 0; i <= 10; ++i) {
        const f32 t = static_cast<f32>(i) / 10.f;
        cb.addRotationKey("elbow", t, fromAxisAngle({0, 0, 1}, 0.8f * std::sin(t * 2.f * kPi)));
    }
    auto clip = *cb.build();
    auto bind = *ClipBinding::create(*s, *clip);
    Pose pose(*s);
    sampleClip(*clip, *bind, 0.25f, pose); // 팔꿈치 +0.8 rad
    std::vector<Mat4> model(3), palette(3);
    computeModelMatrices(*s, pose, model);
    computeSkinningPalette(*s, model, palette);

    // 팔뚝 위의 정점 두 개 (팔꿈치 뼈에 묶임) 를 2D 로 변형
    const std::vector<Vec2> verts{{1.5f, 0.1f}, {2.f, -0.1f}};
    SkinInfluences4 inf;
    inf.joints = {1, 0, 0, 0, 1, 0, 0, 0};
    inf.weights = {1, 0, 0, 0, 1, 0, 0, 0};
    std::vector<Vec2> out(2);
    deformMesh2D(verts, inf, palette, out);
    for (usize i = 0; i < out.size(); ++i) {
        std::printf("vertex %zu: (%.3f, %.3f) -> (%.3f, %.3f)\n", i, verts[i].x, verts[i].y, out[i].x, out[i].y);
    }
    EXAMPLE_CHECK(out[1].y > 0.5f); // 위로 굽었다

    // 2D IK: 손목을 (1, 1) 로 (회전축 Z — 평면 유지)
    pose.setRest(*s);
    const IkResult r = solveTwoBone(*s, pose, 0, 1, 2, {1.f, 1.f, 0.f}, {2.f, 2.f, 0.f}, true);
    Transform wrist = endEffector(*s, pose, *makeIkChain(*s, 0, 2));
    std::printf("2D IK reachable %d, wrist (%.3f, %.3f, %.3f)\n", r.reachable, wrist.translation.x, wrist.translation.y,
                wrist.translation.z);
    EXAMPLE_CHECK(std::abs(wrist.translation.x - 1.f) < 1e-3f && std::abs(wrist.translation.y - 1.f) < 1e-3f);
    EXAMPLE_CHECK(std::abs(wrist.translation.z) < 1e-4f);
    const Transform2D w2 = toTransform2D(Transform{pose.local(1)});
    std::printf("elbow local 2D rotation %.3f rad\n", w2.rotation);
    return 0;
}
