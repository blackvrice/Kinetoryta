// Thesoryta 어댑터 시험 — 실제 Thesoryta 0.1 AssetManager · VFS (메모리 저장소) 로 .knta 를 읽는다.
#include <doctest/doctest.h>

#include "SkeletalFixtures.hpp"

#include <kinetoryta_integration/thesoryta/ThesorytaLoaders.hpp>

#include <thesoryta/vfs/MemoryFileProvider.hpp>
#include <thesoryta/vfs/VirtualFileSystem.hpp>

using namespace kinetoryta;
namespace kt = kinetoryta::integration::thesoryta;

namespace {
struct Fixture {
    std::shared_ptr<thesoryta::VirtualFileSystem> vfs = std::make_shared<thesoryta::VirtualFileSystem>();
    std::shared_ptr<thesoryta::MemoryFileProvider> mem = std::make_shared<thesoryta::MemoryFileProvider>();
    std::shared_ptr<thesoryta::AssetRegistry> registry = std::make_shared<thesoryta::AssetRegistry>();
    std::unique_ptr<thesoryta::AssetManager> mgr;
    Fixture() {
        AnimationDocument doc;
        doc.skeletons = {testing::makeHumanoid()};
        doc.clips = {testing::makeWalk()};
        auto bytes = writeDocument(doc);
        REQUIRE(bytes.has_value());
        REQUIRE(mem->add("hero.knta", *bytes).has_value());
        std::vector<u8> corrupt = *bytes;
        corrupt[corrupt.size() - 9] ^= 0xFF;
        REQUIRE(mem->add("broken.knta", corrupt).has_value());
        AnimationDocument empty;
        REQUIRE(mem->add("empty.knta", *writeDocument(empty)).has_value());
        REQUIRE(vfs->mount("assets://", mem).has_value());
        for (const char* p : {"assets://hero.knta", "assets://broken.knta", "assets://empty.knta", "assets://missing.knta"}) {
            REQUIRE(kt::registerAnimationAsset(*registry, p).has_value());
        }
        thesoryta::AssetManagerOptions o;
        o.vfs = vfs;
        o.registry = registry;
        auto m = thesoryta::AssetManager::create(std::move(o));
        REQUIRE(m.has_value());
        mgr = std::move(*m);
        REQUIRE(kt::registerKinetorytaLoaders(*mgr).has_value());
    }
};
} // namespace

TEST_CASE("Thesoryta: load and cache .knta documents through AssetManager") {
    Fixture f;
    auto h = f.mgr->loadNow<AnimationDocument>("assets://hero.knta");
    if (!h) {
        FAIL_CHECK("load: " << h.error().message << " | " << h.error().context);
    }
    REQUIRE(h.has_value());
    REQUIRE(h->ready());
    std::shared_ptr<const AnimationDocument> doc = h->get();
    REQUIRE(doc);
    CHECK(doc->skeletons.size() == 1);
    CHECK(doc->clips.size() == 1);

    // 같은 경로 · 같은 종류 → 캐시된 같은 객체 (복사 없음)
    auto h2 = f.mgr->loadNow<AnimationDocument>("assets://hero.knta");
    REQUIRE(h2.has_value());
    CHECK(h2->get().get() == doc.get());

    // 편의 로더: 첫 클립 · 골격
    auto clip = f.mgr->loadNow<kt::AnimationClipAsset>("assets://hero.knta");
    REQUIRE(clip.has_value());
    REQUIRE(clip->get());
    CHECK(clip->get()->clip->duration() == doctest::Approx(doc->clips[0]->duration()));
    auto skel = f.mgr->loadNow<kt::SkeletonAsset>("assets://hero.knta");
    REQUIRE(skel.has_value());
    CHECK(skel->get()->skeleton->boneCount() == doc->skeletons[0]->boneCount());
}

TEST_CASE("Thesoryta: corrupted or unsuitable files fail cleanly") {
    Fixture f;
    auto broken = f.mgr->loadNow<AnimationDocument>("assets://broken.knta");
    CHECK((!broken.has_value() || broken->failed()));
    auto noClip = f.mgr->loadNow<kt::AnimationClipAsset>("assets://empty.knta");
    CHECK((!noClip.has_value() || noClip->failed()));
    auto missing = f.mgr->loadNow<AnimationDocument>("assets://missing.knta");
    CHECK((!missing.has_value() || missing->failed()));
}
