// Serivexa 어댑터 시험 — 실제 Serivexa 0.1 바이너리 · JSON 직렬화기로 왕복한다.
#include <doctest/doctest.h>

#include "SkeletalFixtures.hpp"

#include <kinetoryta_integration/serivexa/SerivexaAdapter.hpp>

#include <serivexa/binary/Binary.hpp>
#include <serivexa/json/Json.hpp>

using namespace kinetoryta;
namespace ks = kinetoryta::integration::serivexa;

namespace {
AnimationDocument makeDoc() {
    AnimationDocument doc;
    doc.metadata = {{"author", "test"}, {"category", "locomotion"}};
    doc.skeletons = {testing::makeHumanoid()};
    doc.clips = {testing::makeWalk()};
    return doc;
}
void checkSame(const AnimationDocument& a, const AnimationDocument& b) {
    REQUIRE(b.skeletons.size() == 1);
    REQUIRE(b.clips.size() == 1);
    CHECK(b.skeletons[0]->boneCount() == a.skeletons[0]->boneCount());
    Pose pa(*a.skeletons[0]), pb(*b.skeletons[0]);
    sampleClip(*a.clips[0], **ClipBinding::create(*a.skeletons[0], *a.clips[0]), 0.37f, pa);
    sampleClip(*b.clips[0], **ClipBinding::create(*b.skeletons[0], *b.clips[0]), 0.37f, pb);
    for (u32 i = 0; i < pa.boneCount(); ++i) {
        CHECK(pa.rotations()[i] == pb.rotations()[i]);
        CHECK(pa.translations()[i] == pb.translations()[i]);
    }
}
} // namespace

TEST_CASE("Serivexa: binary and JSON round trip of an animation record") {
    const AnimationDocument doc = makeDoc();
    auto rec = ks::toRecord(doc, "hero");
    REQUIRE(rec.has_value());
    CHECK(rec->metadata.at("category") == "locomotion");

    auto bin = serivexa::binary::serialize(*rec);
    REQUIRE(bin.has_value());
    auto backBin = serivexa::binary::deserialize<ks::AnimationAssetRecord>(*bin);
    REQUIRE(backBin.has_value());
    auto d1 = ks::fromRecord(*backBin);
    REQUIRE(d1.has_value());
    checkSame(doc, *d1);

    auto json = serivexa::json::serialize(*rec, ks::jsonWriteOptions());
    if (!json) {
        FAIL_CHECK("json: " << json.error().message << " at " << json.error().fieldPath);
    }
    REQUIRE(json.has_value());
    CHECK(json->find("\"name\"") != std::string::npos);
    auto backJson = serivexa::json::deserialize<ks::AnimationAssetRecord>(*json, ks::jsonParseOptions());
    REQUIRE(backJson.has_value());
    CHECK(backJson->knta == rec->knta);
    auto d2 = ks::fromRecord(*backJson);
    REQUIRE(d2.has_value());
    checkSame(doc, *d2);
    MESSAGE("Serivexa binary " << bin->size() << " B, JSON " << json->size() << " B, .knta " << rec->knta.bytes.size() << " B");
}

TEST_CASE("Serivexa: tampered records are rejected") {
    auto rec = *ks::toRecord(makeDoc(), "hero");
    auto badMeta = rec;
    badMeta.metadata["author"] = "someone else";
    CHECK_FALSE(ks::fromRecord(badMeta).has_value());
    auto badVersion = rec;
    badVersion.formatMajor = 99;
    CHECK(ks::fromRecord(badVersion).error().code == ErrorCode::VersionMismatch);
    auto badBytes = rec;
    badBytes.knta.bytes[badBytes.knta.bytes.size() / 2] ^= 0x40;
    CHECK_FALSE(ks::fromRecord(badBytes).has_value());
    auto truncated = serivexa::binary::serialize(rec);
    REQUIRE(truncated.has_value());
    truncated->resize(truncated->size() / 2);
    CHECK_FALSE(serivexa::binary::deserialize<ks::AnimationAssetRecord>(*truncated).has_value());
}
