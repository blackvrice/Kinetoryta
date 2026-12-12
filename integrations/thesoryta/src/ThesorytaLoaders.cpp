#include <kinetoryta_integration/thesoryta/ThesorytaLoaders.hpp>

namespace kinetoryta::integration::thesoryta {

namespace {
Result<AnimationDocument> parse(const ::thesoryta::LoadContext& ctx, const ReadOptions& options) {
    auto doc = readDocument(ctx.bytes, options);
    if (!doc) {
        Error e = doc.error();
        e.context = std::string(ctx.virtualPath) + (e.context.empty() ? "" : ": " + e.context);
        return std::unexpected(std::move(e));
    }
    return doc;
}
} // namespace

u64 estimateMemoryBytes(const AnimationDocument& d) noexcept {
    u64 bytes = sizeof(AnimationDocument);
    for (const auto& s : d.skeletons) {
        bytes += s ? static_cast<u64>(s->boneCount()) * (sizeof(Transform) * 2 + sizeof(Mat4) + 64) : 0;
    }
    for (const auto& c : d.clips) {
        bytes += c ? c->memoryBytes() : 0;
    }
    for (const auto& c : d.compressedClips) {
        bytes += c ? c->memoryBytes() : 0;
    }
    return bytes;
}

Result<::thesoryta::LoadResult> AnimationDocumentLoader::load(const ::thesoryta::LoadContext& ctx) const {
    auto doc = parse(ctx, m_options);
    if (!doc) {
        return std::unexpected(doc.error());
    }
    auto obj = std::make_shared<const AnimationDocument>(std::move(*doc));
    const u64 mem = estimateMemoryBytes(*obj);
    return ::thesoryta::makeLoadResult<AnimationDocument>(std::move(obj), mem);
}

Result<::thesoryta::LoadResult> AnimationClipLoader::load(const ::thesoryta::LoadContext& ctx) const {
    auto doc = parse(ctx, m_options);
    if (!doc) {
        return std::unexpected(doc.error());
    }
    if (doc->clips.empty()) {
        return makeError(ErrorCode::NotFound, "document has no animation clip", std::string(ctx.virtualPath));
    }
    auto obj = std::make_shared<AnimationClipAsset>();
    obj->clip = doc->clips.front();
    obj->skeleton = doc->skeletons.empty() ? nullptr : doc->skeletons.front();
    const u64 mem = obj->clip->memoryBytes();
    return ::thesoryta::makeLoadResult<AnimationClipAsset>(std::shared_ptr<const AnimationClipAsset>(std::move(obj)), mem);
}

Result<::thesoryta::LoadResult> SkeletonLoader::load(const ::thesoryta::LoadContext& ctx) const {
    auto doc = parse(ctx, m_options);
    if (!doc) {
        return std::unexpected(doc.error());
    }
    if (doc->skeletons.empty()) {
        return makeError(ErrorCode::NotFound, "document has no skeleton", std::string(ctx.virtualPath));
    }
    auto obj = std::make_shared<const SkeletonAsset>(SkeletonAsset{doc->skeletons.front()});
    const u64 mem = static_cast<u64>(obj->skeleton->boneCount()) * (sizeof(Transform) * 2 + sizeof(Mat4) + 64);
    return ::thesoryta::makeLoadResult<SkeletonAsset>(std::move(obj), mem);
}

::thesoryta::AssetMetadata makeAnimationAssetMetadata(std::string_view virtualPath) {
    ::thesoryta::AssetMetadata m;
    m.id = ::thesoryta::AssetId::fromPath(virtualPath);
    m.typeName = kAnimationDocumentType;
    m.virtualPath = std::string(virtualPath);
    const auto slash = virtualPath.find_last_of('/');
    m.name = std::string(slash == std::string_view::npos ? virtualPath : virtualPath.substr(slash + 1));
    m.importer = "kinetoryta";
    m.importerVersion = 1;
    return m;
}

Status registerAnimationAsset(::thesoryta::AssetRegistry& registry, std::string_view virtualPath) {
    return registry.upsert(makeAnimationAssetMetadata(virtualPath));
}

Status registerKinetorytaLoaders(::thesoryta::AssetManager& manager, const ReadOptions& options) {
    for (std::shared_ptr<const ::thesoryta::IAssetLoader> l :
         {std::shared_ptr<const ::thesoryta::IAssetLoader>(std::make_shared<AnimationDocumentLoader>(options)),
          std::shared_ptr<const ::thesoryta::IAssetLoader>(std::make_shared<AnimationClipLoader>(options)),
          std::shared_ptr<const ::thesoryta::IAssetLoader>(std::make_shared<SkeletonLoader>(options))}) {
        if (auto r = manager.addLoader(std::move(l)); !r) {
            return std::unexpected(r.error());
        }
    }
    return {};
}

} // namespace kinetoryta::integration::thesoryta
