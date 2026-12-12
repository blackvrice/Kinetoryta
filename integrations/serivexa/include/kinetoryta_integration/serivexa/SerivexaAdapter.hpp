#pragma once
// Kinetoryta ↔ Serivexa 어댑터 — 애니메이션 데이터를 Serivexa 문서 (바이너리 · JSON) 안에 넣는다.
//
// 설계: Kinetoryta 의 애니메이션 데이터 (Skeleton · Clip · 압축 클립 · Graph · State Machine · Timeline · Curve ·
// Retarget Map · 메타데이터) 는 이미 검증 · 무결성 검사가 있는 네이티브 형식 (.knta, serialization/Document.hpp) 으로
// 직렬화된다. 그 구조를 Serivexa 필드 하나하나로 다시 기술하면 두 형식이 갈라진다 — 그래서 Serivexa 문서에는
// "AnimationAssetRecord" (이름 · 형식 버전 · 메타데이터 + .knta 바이트) 를 넣는다. 메타데이터는 Serivexa 쪽에서
// 바로 읽고 검색할 수 있게 문자열 맵으로 따로 둔다. 읽을 때는 항상 readDocument 로 검증한다 (신뢰할 수 없는 입력).
//
//   AnimationAssetRecord rec = *toRecord(doc, "hero");
//   auto bytes = serivexa::binary::serialize(rec);                 // 또는 serivexa::json::serialize(rec)
//   auto back  = serivexa::binary::deserialize<AnimationAssetRecord>(*bytes);
//   AnimationDocument doc2 = *fromRecord(*back);
#include <map>
#include <string>

#include <kinetoryta/serialization/Document.hpp>

#include <serivexa/archive/Traits.hpp>
#include <serivexa/json/JsonReader.hpp>
#include <serivexa/json/JsonWriter.hpp>

namespace kinetoryta::integration::serivexa {

struct AnimationAssetRecord {
    std::string name;
    std::string sdkVersion;            // 쓴 Kinetoryta 버전 (정보용)
    u32 formatMajor = 0;               // .knta 형식 버전 — 바이트 안의 머리말과 같아야 한다
    u32 formatMinor = 0;
    std::map<std::string, std::string> metadata; // AnimationDocument::metadata 사본 (검색용)
    ::serivexa::ByteBuffer knta;       // .knta 문서 전체

    template <class Archive>
    void serialize(Archive& ar) {
        ar.field("name", name);
        ar.field("sdkVersion", sdkVersion);
        ar.field("formatMajor", formatMajor);
        ar.field("formatMinor", formatMinor);
        ar.fieldOr("metadata", metadata, std::map<std::string, std::string>{});
        ar.field("knta", knta);
    }
};

[[nodiscard]] Result<AnimationAssetRecord> toRecord(const AnimationDocument& document, std::string name,
                                                    const WriteOptions& options = {});
// 레코드의 형식 버전 · 메타데이터가 .knta 바이트와 맞는지까지 검사한다
[[nodiscard]] Result<AnimationDocument> fromRecord(const AnimationAssetRecord& record, const ReadOptions& options = {},
                                                   ReadReport* report = nullptr);

// JSON 에는 바이너리 형이 없다 — .knta 바이트를 base64 문자열로 쓰고 읽는 옵션 (바이너리 형식은 기본 옵션 그대로)
[[nodiscard]] inline ::serivexa::json::WriteOptions jsonWriteOptions() {
    ::serivexa::json::WriteOptions o;
    o.binary = ::serivexa::json::BinaryPolicy::Base64String;
    return o;
}
[[nodiscard]] inline ::serivexa::json::ParseOptions jsonParseOptions() {
    ::serivexa::json::ParseOptions o;
    o.acceptBase64Binary = true;
    return o;
}

// Serivexa 오류 → Kinetoryta 오류 (fieldPath 를 context 에)
template <class E>
[[nodiscard]] Error toKinetorytaError(const E& e) {
    return Error{ErrorCode::ParseError, e.message, e.fieldPath, 0};
}

} // namespace kinetoryta::integration::serivexa
