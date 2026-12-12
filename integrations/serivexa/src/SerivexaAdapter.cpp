#include <kinetoryta_integration/serivexa/SerivexaAdapter.hpp>

#include <algorithm>

#include <kinetoryta/core/Version.hpp>

namespace kinetoryta::integration::serivexa {

Result<AnimationAssetRecord> toRecord(const AnimationDocument& document, std::string name, const WriteOptions& options) {
    auto bytes = writeDocument(document, options);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    AnimationAssetRecord r;
    r.name = std::move(name);
    r.sdkVersion = KINETORYTA_VERSION_STRING;
    r.formatMajor = kFormatVersionMajor;
    r.formatMinor = kFormatVersionMinor;
    for (const auto& [k, v] : document.metadata) {
        r.metadata[k] = v;
    }
    r.knta.bytes = std::move(*bytes);
    return r;
}

Result<AnimationDocument> fromRecord(const AnimationAssetRecord& record, const ReadOptions& options, ReadReport* report) {
    if (record.formatMajor != kFormatVersionMajor) {
        return makeError(ErrorCode::VersionMismatch,
                         "record format major " + std::to_string(record.formatMajor) + " != " +
                             std::to_string(kFormatVersionMajor),
                         record.name);
    }
    auto doc = readDocument(record.knta.bytes, options, report);
    if (!doc) {
        return std::unexpected(doc.error());
    }
    for (const auto& [k, v] : record.metadata) {
        auto it = std::find_if(doc->metadata.begin(), doc->metadata.end(), [&](const auto& kv) { return kv.first == k; });
        if (it == doc->metadata.end() || it->second != v) {
            return makeError(ErrorCode::ValidationFailed, "record metadata '" + k + "' does not match the .knta data",
                             record.name);
        }
    }
    return doc;
}

} // namespace kinetoryta::integration::serivexa
