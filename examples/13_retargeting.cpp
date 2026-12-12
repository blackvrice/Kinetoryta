// 13. Animation Retargeting — 이름이 다르고 (Mixamo 식) 비율이 다른 골격으로 걷기 클립을 옮긴다.
//     자동 사상은 출발점일 뿐 — 사상 안 된 뼈를 보고하고, 수동 사상 · 회전 보정 · 이동 방식을 바꿀 수 있다.
#include "common/ExampleRig.hpp"

#include <kinetoryta/retargeting/Retarget.hpp>

using namespace kinetoryta;

int main() {
    auto src = example::makeHumanoid(1.f);
    SkeletonBuilder b; // 1.25 배 큰 캐릭터, 다른 이름, 꼬리 (대응 없음)
    auto T = [](f32 x, f32 y, f32 z) { return Transform::fromTranslation(Vec3{x, y, z} * 1.25f); };
    b.addBone("Root", "", {});
    b.addBone("mixamorig:Hips", "Root", T(0, 1, 0));
    b.addBone("mixamorig:Spine", "mixamorig:Hips", T(0, 0.2f, 0));
    b.addBone("mixamorig:LeftUpLeg", "mixamorig:Hips", T(0.1f, -0.05f, 0));
    b.addBone("mixamorig:LeftLeg", "mixamorig:LeftUpLeg", T(0, -0.45f, 0));
    b.addBone("mixamorig:RightUpLeg", "mixamorig:Hips", T(-0.1f, -0.05f, 0));
    b.addBone("mixamorig:RightLeg", "mixamorig:RightUpLeg", T(0, -0.45f, 0));
    b.addBone("Tail", "mixamorig:Hips", T(0, 0, 0.3f));
    auto dst = *b.build();

    RetargetMap map = RetargetMap::byName(*src, *dst); // 정규화 + 사람형 별칭 (UpLeg ↔ leg 등)
    std::printf("auto-mapped %u bones\n", map.mappedCount());
    for (BoneIndex t = 0; t < dst->boneCount(); ++t) {
        const BoneIndex sb = map.sourceOf(t);
        std::printf("  %-22s <- %s\n", std::string(dst->boneName(t)).c_str(),
                    sb == kInvalidIndex ? "(unmapped)" : std::string(src->boneName(sb)).c_str());
    }
    // 자동 사상의 한계: 사람형 별칭은 Mixamo 관례 (LeftUpLeg = 허벅지, LeftLeg = 정강이) 를 따른다.
    // 이 원본 골격은 허벅지를 "legL" 로 부르므로 자동 결과가 한 마디 어긋난다 → 수동으로 고친다.
    map.map(*src->findBone("legL"), *dst->findBone("mixamorig:LeftUpLeg"));
    map.map(*src->findBone("shinL"), *dst->findBone("mixamorig:LeftLeg"));
    map.map(*src->findBone("legR"), *dst->findBone("mixamorig:RightUpLeg"));
    map.map(*src->findBone("shinR"), *dst->findBone("mixamorig:RightLeg"));
    std::printf("after manual correction: %u bones mapped (Tail stays unmapped -> keeps its rest pose)\n", map.mappedCount());
    map.setTranslationMode(*dst->findBone("mixamorig:Hips"), TranslationMode::AnimationScaled);

    auto rt = Retargeter::create(src, dst, map);
    EXAMPLE_CHECK(rt.has_value());
    std::printf("translation scale %.3f (hips height ratio)\n", rt->translationScale());

    // 런타임 리타깃 (포즈마다)
    auto walk = example::makeWalk();
    Pose sp(*src), dp(*dst);
    sampleClip(*walk, **ClipBinding::create(*src, *walk), 0.25f, sp);
    Retargeter::Scratch scratch;
    rt->retarget(sp, dp, scratch);
    const f32 srcLeg = toAxisAngle(sp.rotations()[*src->findBone("legL")]).angle;
    const f32 dstLeg = toAxisAngle(dp.rotations()[*dst->findBone("mixamorig:LeftUpLeg")]).angle;
    std::printf("runtime: legL %.3f rad -> LeftUpLeg %.3f rad\n", srcLeg, dstLeg);
    EXAMPLE_CHECK(std::abs(srcLeg - dstLeg) < 1e-4f);

    // 오프라인 리타깃 (클립 전체, 이벤트 · 루트 모션 유지 — 루트 모션은 비율만큼)
    auto out = retargetClip(*walk, *rt, 30.f);
    EXAMPLE_CHECK(out.has_value());
    const RootMotionDelta d = rt->retargetRootMotion({{0, 0, -1.5f}, Quat{}});
    std::printf("offline clip '%s': %.2f s, %zu events, root motion 1.5 m -> %.3f m\n",
                std::string((*out)->name()).c_str(), (*out)->duration(), (*out)->events().size(), -d.translation.z);
    EXAMPLE_CHECK(std::abs(d.translation.z + 1.875f) < 1e-4f);
    return 0;
}
