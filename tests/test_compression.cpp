#include <doctest/doctest.h>

#include <cmath>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/compression/Compression.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

namespace {
// 촘촘한 키 (60 Hz) · 부드러운 곡선 · 상수 채널 · 기본 자세 채널이 섞인 클립
std::shared_ptr<const AnimationClip> makeDenseClip(const Skeleton& s, f32 duration = 2.f) {
    ClipBuilder b("Dense");
    b.setDuration(duration).setSampleRate(60.f).setLooping(true);
    const u32 n = static_cast<u32>(duration * 60.f);
    for (u32 i = 0; i <= n; ++i) {
        const f32 t = static_cast<f32>(i) / 60.f;
        for (u32 bi = 0; bi < s.boneCount(); ++bi) {
            const std::string& name = std::string(s.boneName(bi));
            const Transform rest = s.restPose()[bi];
            b.addTranslationKey(name, t, rest.translation); // 기본 자세와 같음 → 제거
            b.addScaleKey(name, t, {1.f, 1.f, 1.f});
            b.addRotationKey(name, t,
                             fromAxisAngle(normalize(Vec3{0.3f, 1.f, 0.2f * static_cast<f32>(bi % 3)}),
                                           0.6f * std::sin(t * 2.f + static_cast<f32>(bi))));
        }
        b.addTranslationKey("hips", t, {0.1f * std::sin(t * 3.f), 1.f, -1.5f * t}); // 이동 (애니메이션)
    }
    b.addRotationKey("head", 0.f, fromAxisAngle({0, 1, 0}, 0.3f)); // 덮어쓰기 아님: 같은 시각은 나중 값
    b.addEvent({NameId::of("Mark"), 0.5f});
    b.addMarker("half", duration * 0.5f);
    return *b.build();
}
} // namespace

TEST_CASE("Compression: ratio and quality within thresholds") {
    auto s = makeHumanoid();
    auto clip = makeDenseClip(*s);
    CompressionSettings st;
    st.maxPoseError = 1e-3f;
    CompressionStats stats;
    auto c = CompressedClip::compress(*clip, *s, st, &stats);
    REQUIRE(c.has_value());
    CHECK(stats.thresholdMet);
    CHECK(stats.ratio > 4.0);
    CHECK(stats.restChannels >= s->boneCount() * 2 - 1); // 이동 (hips 제외) + 크기
    CHECK(stats.animatedChannels >= s->boneCount());
    CHECK(stats.keptKeys < stats.totalFrames);
    MESSAGE("ratio " << stats.ratio << ", original " << stats.originalBytes << " B, compressed "
                     << stats.compressedBytes << " B, max pose error " << stats.maxPoseError << " m, iterations "
                     << stats.iterations);
    const CompressionError e = measureCompressionError(*clip, **c, *s, st.shellDistance, 240.f);
    CHECK(e.maxPose <= st.maxPoseError * 1.5f); // 프레임 사이 시각도 (재샘플 오차 포함)
    CHECK(e.maxRotation < 5e-3f);
    // 껍데기에 이벤트 · 마커 보존
    CHECK((*c)->shell().events().size() == 1);
    CHECK((*c)->shell().markers().size() == 1);
    CHECK((*c)->shell().boneTracks().empty());
}

TEST_CASE("Compression: tighter thresholds cost more bytes") {
    auto s = makeHumanoid();
    auto clip = makeDenseClip(*s);
    CompressionStats loose, tight;
    CompressionSettings a;
    a.rotationTolerance = 5e-3f;
    a.maxPoseError = 1e-2f;
    CompressionSettings b;
    b.rotationTolerance = 5e-5f;
    b.translationTolerance = 1e-5f;
    b.maxPoseError = 1e-4f;
    REQUIRE(CompressedClip::compress(*clip, *s, a, &loose).has_value());
    REQUIRE(CompressedClip::compress(*clip, *s, b, &tight).has_value());
    CHECK(tight.compressedBytes > loose.compressedBytes);
    CHECK(tight.maxPoseError < loose.maxPoseError);
}

TEST_CASE("Compression: random access equals sequential sampling; decompress round trip") {
    auto s = makeHumanoid();
    auto clip = makeDenseClip(*s);
    auto c = *CompressedClip::compress(*clip, *s);
    const auto bind = c->bind(*s);
    CompressedSamplingCache cache;
    Pose seq(*s), rnd(*s);
    for (int i = 0; i <= 200; ++i) {
        const f32 t = 2.f * static_cast<f32>(i) / 200.f;
        c->sample(bind, t, seq, &cache);
        const f32 tr = 2.f * static_cast<f32>((i * 37) % 201) / 200.f;
        c->sample(bind, tr, rnd, &cache); // 커서가 엉뚱한 곳
        Pose ref(*s);
        c->sample(bind, tr, ref, nullptr);
        for (u32 b = 0; b < s->boneCount(); ++b) {
            CHECK(std::abs(dot(rnd.rotations()[b], ref.rotations()[b])) > 1.f - 1e-6f);
        }
    }
    auto d = c->decompress(*s);
    REQUIRE(d.has_value());
    const auto b2 = ClipBinding::create(*s, **d);
    Pose x(*s), y(*s);
    for (f32 t = 0.f; t <= 2.f; t += 0.07f) {
        x.setRest(*s);
        y.setRest(*s);
        c->sample(bind, t, x);
        sampleClip(**d, **b2, t, y);
        for (u32 b = 0; b < s->boneCount(); ++b) {
            CHECK(sameRotation(x.rotations()[b], y.rotations()[b], 1e-4f));
            CHECK(approxEqual(x.translations()[b], y.translations()[b], 1e-4f));
        }
    }
}

TEST_CASE("Compression: corrupted data is rejected") {
    auto s = makeHumanoid();
    auto clip = makeDenseClip(*s, 0.5f);
    auto c = *CompressedClip::compress(*clip, *s);
    CHECK(CompressedClip::fromData(c->data()).has_value());
    auto mutate = [&](auto fn) {
        CompressedClipData d = c->data();
        fn(d);
        return CompressedClip::fromData(std::move(d)).has_value();
    };
    CHECK_FALSE(mutate([](CompressedClipData& d) { d.bitstream.resize(d.bitstream.size() / 2); }));
    CHECK_FALSE(mutate([](CompressedClipData& d) { d.frameCount = 0; }));
    CHECK_FALSE(mutate([](CompressedClipData& d) { d.shell.reset(); }));
    CHECK_FALSE(mutate([](CompressedClipData& d) {
        for (auto& t : d.tracks) {
            for (auto& ch : t.channels) {
                if (ch.kind == ChannelKind::Animated) {
                    ch.bits = 31;
                    return;
                }
            }
        }
    }));
    CHECK_FALSE(mutate([](CompressedClipData& d) {
        if (d.keyFrames.size() > 2) {
            std::swap(d.keyFrames[1], d.keyFrames[2]);
        }
    }));
    CHECK_FALSE(mutate([](CompressedClipData& d) {
        for (auto& t : d.tracks) {
            if (t.channels[1].kind == ChannelKind::Animated) {
                t.channels[1].keyCount = 60000;
                return;
            }
        }
    }));
    CHECK_FALSE(CompressedClip::compress(*clip, *s, CompressionSettings{0.f}).has_value());
}
