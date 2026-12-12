// 15. Morph Target — 블렌드 셰이프 · 보정 타깃 · 클립 채널 → 가중치 · 립싱크 (비즘) · GPU 조밀 버퍼 · 정점 애니메이션.
//     가중치 계산과 정점 처리를 분리: CPU 는 applyMorphTargets, GPU 는 buildDenseMorphBuffer 결과를 상위가 올린다.
#include "common/ExampleRig.hpp"

#include <array>
#include <vector>

#include <kinetoryta/morph/Morph.hpp>

using namespace kinetoryta;

int main() {
    // 얼굴 메쉬 정점 4 개 (입꼬리 L/R · 윗입술 · 턱)
    const std::vector<Vec3> base{{-0.03f, 0, 0}, {0.03f, 0, 0}, {0, 0.01f, 0}, {0, -0.03f, 0}};
    MorphTargetSet set;
    const std::vector<Vec3> smile{{-0.01f, 0.01f, 0}, {0.01f, 0.01f, 0}, {}, {}};
    const std::vector<Vec3> jaw{{}, {}, {}, {0, -0.02f, 0}};
    const std::vector<Vec3> fix{{0, -0.005f, 0}, {0, -0.005f, 0}, {}, {}};
    set.addTargetDense("smile", smile);
    set.addTargetDense("jawOpen", jaw);
    set.addTargetDense("smile_jawOpen_fix", fix);
    set.addCorrective({2, {0, 1}}); // fix = smile × jawOpen
    EXAMPLE_CHECK(set.validate().has_value());

    // 표정 클립: f32 채널이 타깃 이름과 이어진다
    ClipBuilder cb("talk");
    cb.setDuration(1.f).setLooping(true);
    cb.addFloatKey("smile", 0.f, 0.f);
    cb.addFloatKey("smile", 0.5f, 1.f);
    cb.addFloatKey("jawOpen", 0.f, 0.f);
    cb.addFloatKey("jawOpen", 1.f, 1.f);
    auto clip = *cb.build();
    MorphChannelBinding binding(*clip, set);
    MorphWeights w(set.targetCount());
    std::vector<Vec3> out(base.size());
    for (f32 t : {0.f, 0.5f, 1.f}) {
        binding.sample(*clip, t, w);
        applyCorrectives(set, w);
        applyMorphTargets(set, w, base, {}, out, {});
        std::printf("t=%.1f weights smile %.2f jaw %.2f fix %.2f  mouth corner L y %.4f, jaw y %.4f\n", t, w[0], w[1], w[2],
                    out[0].y, out[3].y);
    }
    EXAMPLE_CHECK(std::abs(w[2] - w[0] * w[1]) < 1e-6f);

    // 립싱크: 음성 분석기 (외부) 가 준 비즘 가중치 → 타깃 가중치
    const std::array<VisemeMapping, 2> visemes{VisemeMapping{NameId::of("AA"), 1, 1.f}, VisemeMapping{NameId::of("EE"), 0, 0.6f}};
    const std::array<std::pair<NameId, f32>, 2> frame{std::pair{NameId::of("AA"), 0.7f}, std::pair{NameId::of("EE"), 0.5f}};
    MorphWeights lip(set.targetCount());
    applyVisemes(visemes, frame, lip);
    std::printf("visemes -> smile %.2f jaw %.2f\n", lip[0], lip[1]);

    // GPU: [타깃][정점] xyz 조밀 버퍼 + 활성 타깃 상위 N 개
    std::vector<f32> dense(set.targetCount() * base.size() * 3);
    EXAMPLE_CHECK(buildDenseMorphBuffer(set, dense) == dense.size());
    std::array<u32, 2> ids{};
    std::array<f32, 2> ws{};
    const u32 active = selectActiveMorphs(w, 2, ids, ws);
    std::printf("GPU buffer %zu floats, %u active targets (first %u w=%.2f)\n", dense.size(), active, ids[0], ws[0]);

    // 정점 애니메이션 (프레임별 위치, 보간)
    std::vector<std::vector<Vec3>> frames{base, out};
    auto va = VertexAnimationClip::create(static_cast<u32>(base.size()), 1.f, frames, true);
    EXAMPLE_CHECK(va.has_value());
    std::vector<Vec3> mid(base.size());
    va->sample(0.5f, mid);
    std::printf("vertex animation at 0.5: jaw y %.4f\n", mid[3].y);
    return 0;
}
