// 17. Animation Compression — 압축 전후 크기 · 오차 · 샘플링을 비교하고 .knta 문서로 저장 · 검증하며 다시 읽는다.
#include "common/ExampleRig.hpp"

#include <chrono>

#include <kinetoryta/compression/Compression.hpp>
#include <kinetoryta/serialization/Document.hpp>

using namespace kinetoryta;

int main() {
    auto s = example::makeHumanoid();
    // 60 Hz 로 구운 (bake) 3 초 클립 — 가져온 모션 캡처와 비슷하게 키가 촘촘하다
    ClipBuilder b("Mocap");
    b.setDuration(3.f).setSampleRate(60.f).setLooping(true);
    for (int f = 0; f <= 180; ++f) {
        const f32 t = static_cast<f32>(f) / 60.f;
        for (u32 i = 1; i < s->boneCount(); ++i) {
            b.addRotationKey(std::string(s->boneName(i)), t,
                             fromAxisAngle(normalize(Vec3{1.f, 0.2f * static_cast<f32>(i % 3), 0.1f}),
                                           0.4f * std::sin(t * 2.5f + static_cast<f32>(i))));
            b.addTranslationKey(std::string(s->boneName(i)), t, s->restPose()[i].translation); // 상수 → 제거
        }
        b.addTranslationKey("hips", t, {0.02f * std::sin(t * 9.f), 1.f, -1.4f * t});
    }
    auto clip = *b.build();

    CompressionSettings settings;
    settings.maxPoseError = 1e-3f; // 1 mm (껍데기 점 기준)
    CompressionStats stats;
    const auto t0 = std::chrono::steady_clock::now();
    auto compressed = CompressedClip::compress(*clip, *s, settings, &stats);
    const auto t1 = std::chrono::steady_clock::now();
    EXAMPLE_CHECK(compressed.has_value());
    std::printf("keys %llu B -> %llu B (ratio %.2f), constant/rest channels %u/%u, animated %u, kept %llu of %llu frames\n",
                static_cast<unsigned long long>(stats.originalBytes), static_cast<unsigned long long>(stats.compressedBytes),
                stats.ratio, stats.constantChannels, stats.restChannels, stats.animatedChannels, static_cast<unsigned long long>(stats.keptKeys),
                static_cast<unsigned long long>(stats.totalFrames));
    std::printf("compression time %.2f ms, max pose error %.3f mm, threshold met %d\n",
                std::chrono::duration<double, std::milli>(t1 - t0).count(), stats.maxPoseError * 1000.f, stats.thresholdMet);
    const CompressionError err = measureCompressionError(*clip, **compressed, *s, settings.shellDistance, 240.f);
    std::printf("measured at 240 Hz: max position %.4f mm, max rotation %.5f rad, max pose %.4f mm\n",
                err.maxTranslation * 1000.f, err.maxRotation, err.maxPose * 1000.f);
    EXAMPLE_CHECK(stats.thresholdMet && err.maxPose < 2e-3f);

    // 저장 → 손상 검사 → 읽기
    AnimationDocument doc;
    doc.metadata = {{"source", "example"}};
    doc.skeletons = {s};
    doc.compressedClips = {*compressed};
    auto bytes = writeDocument(doc);
    EXAMPLE_CHECK(bytes.has_value());
    std::printf(".knta document %zu bytes\n", bytes->size());
    auto back = readDocument(*bytes);
    EXAMPLE_CHECK(back.has_value() && back->compressedClips.size() == 1);
    std::vector<u8> corrupt = *bytes;
    corrupt[corrupt.size() / 2] ^= 0x01;
    auto bad = readDocument(corrupt);
    std::printf("corrupted copy rejected: %s\n", bad ? "no" : bad.error().message.c_str());
    EXAMPLE_CHECK(!bad.has_value());

    // 읽은 압축 클립을 임의 접근으로 샘플링
    const auto bind = back->compressedClips[0]->bind(*back->skeletons[0]);
    Pose pose(*back->skeletons[0]);
    back->compressedClips[0]->sample(bind, 1.234f, pose);
    std::printf("sampled hips z at 1.234 s: %.3f\n", pose.translations()[*s->findBone("hips")].z);
    return 0;
}
