#pragma once
// Kinetoryta ↔ Thesoryta 어댑터 — .knta 애니메이션 문서를 Thesoryta AssetManager 로 읽고 캐시한다.
//
// 파일 읽기 · VFS · 캐시 · 비동기 · 핫 리로드 · 의존성은 Thesoryta 가 이미 한다 — Kinetoryta 는 바이트 → 객체 해석만
// (중복 구현 없음). 해석은 readDocument (검증 · CRC · 한계) 로, 신뢰할 수 없는 파일을 가정한다.
// 결과 객체는 불변 (shared_ptr<const ...>) 이라 여러 캐릭터 · 스레드가 복사 없이 같이 쓴다.
//
//   auto mgr = *thesoryta::AssetManager::create({.vfs = vfs});
//   registerKinetorytaLoaders(*mgr);
//   auto doc  = mgr->loadNow<AnimationDocument>("assets://hero.knta");     // 문서 전체
//   auto clip = mgr->loadNow<AnimationClipAsset>("assets://walk.knta");    // 첫 클립만 (편의)
#include <memory>
#include <string>
#include <vector>

#include <kinetoryta/serialization/Document.hpp>

#include <thesoryta/manager/AssetLoader.hpp>
#include <thesoryta/manager/AssetManager.hpp>
#include <thesoryta/registry/AssetRegistry.hpp>

namespace kinetoryta::integration::thesoryta {

// Thesoryta 종류 이름 (AssetMetadata::type · sidecar). 확장자 .knta
inline constexpr const char* kAnimationDocumentType = "kinetoryta.animation";

struct AnimationClipAsset {   // 문서의 첫 클립 + 그 문서의 첫 골격 (있으면)
    std::shared_ptr<const AnimationClip> clip;
    std::shared_ptr<const Skeleton> skeleton;
};
struct SkeletonAsset {
    std::shared_ptr<const Skeleton> skeleton;
};

class AnimationDocumentLoader final : public ::thesoryta::IAssetLoader {
public:
    explicit AnimationDocumentLoader(ReadOptions options = {}) : m_options(options) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "kinetoryta.document"; }
    [[nodiscard]] std::type_index resultType() const noexcept override { return typeid(AnimationDocument); }
    [[nodiscard]] std::vector<std::string> typeNames() const override { return {kAnimationDocumentType}; }
    [[nodiscard]] Result<::thesoryta::LoadResult> load(const ::thesoryta::LoadContext& context) const override;

private:
    ReadOptions m_options;
};

class AnimationClipLoader final : public ::thesoryta::IAssetLoader {
public:
    explicit AnimationClipLoader(ReadOptions options = {}) : m_options(options) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "kinetoryta.clip"; }
    [[nodiscard]] std::type_index resultType() const noexcept override { return typeid(AnimationClipAsset); }
    [[nodiscard]] std::vector<std::string> typeNames() const override { return {kAnimationDocumentType}; }
    [[nodiscard]] Result<::thesoryta::LoadResult> load(const ::thesoryta::LoadContext& context) const override;

private:
    ReadOptions m_options;
};

class SkeletonLoader final : public ::thesoryta::IAssetLoader {
public:
    explicit SkeletonLoader(ReadOptions options = {}) : m_options(options) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "kinetoryta.skeleton"; }
    [[nodiscard]] std::type_index resultType() const noexcept override { return typeid(SkeletonAsset); }
    [[nodiscard]] std::vector<std::string> typeNames() const override { return {kAnimationDocumentType}; }
    [[nodiscard]] Result<::thesoryta::LoadResult> load(const ::thesoryta::LoadContext& context) const override;

private:
    ReadOptions m_options;
};

// 레지스트리 항목 — Thesoryta 는 레지스트리에 없는 파일의 종류를 확장자로 정한다 (.knta → "binary").
// .knta 를 이 로더들로 읽으려면 종류가 kAnimationDocumentType 인 메타데이터를 등록한다 (sidecar 로도 된다).
[[nodiscard]] ::thesoryta::AssetMetadata makeAnimationAssetMetadata(std::string_view virtualPath);
Status registerAnimationAsset(::thesoryta::AssetRegistry& registry, std::string_view virtualPath);

// 세 로더를 등록한다
Status registerKinetorytaLoaders(::thesoryta::AssetManager& manager, const ReadOptions& options = {});

// 메모리 예산용 추정 (바이트)
[[nodiscard]] u64 estimateMemoryBytes(const AnimationDocument& document) noexcept;

} // namespace kinetoryta::integration::thesoryta
