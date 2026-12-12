#include <kinetoryta/skeletal/Lod.hpp>

#include <algorithm>
#include <atomic>
#include <numeric>

#include <kinetoryta/skinning/Skinning.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

LodDecision decideLod(const LodSettings& s, const LodInput& in, u64 frameIndex, u32 phase) noexcept {
    LodDecision d;
    if (!s.levels.empty()) {
        u32 level = static_cast<u32>(s.levels.size() - 1);
        for (u32 i = 0; i < s.levels.size(); ++i) {
            if (in.distance <= s.levels[i].maxDistance) {
                level = i;
                break;
            }
        }
        const LodLevel& l = s.levels[level];
        d.level = level;
        d.updateInterval = std::max(l.updateInterval, 1u);
        d.maxBoneDepth = l.maxBoneDepth;
        d.simplifiedIk = l.simplifiedIk;
        d.skipConstraints = l.skipConstraints;
    }
    if (!in.visible) {
        switch (s.invisible) {
        case InvisibleUpdate::Skip:
            d.evaluatePose = false;
            return d;
        case InvisibleUpdate::Reduced:
            d.updateInterval = std::max(d.updateInterval, std::max(s.invisibleInterval, 1u));
            break;
        case InvisibleUpdate::Always:
            break;
        }
    }
    d.evaluatePose = ((frameIndex + phase) % d.updateInterval) == 0;
    return d;
}

u32 selectByBudget(std::span<const LodInput> inputs, std::span<const u8> wants, std::span<const u32> framesSinceEval,
                   u32 budget, std::vector<u32>& selected) {
    selected.clear();
    for (u32 i = 0; i < inputs.size(); ++i) {
        if (i < wants.size() && wants[i] != 0) {
            selected.push_back(i);
        }
    }
    auto priority = [&](u32 i) {
        const f32 waited = i < framesSinceEval.size() ? static_cast<f32>(framesSinceEval[i]) : 0.f;
        return inputs[i].importance * (1.f + waited) / (1.f + std::max(inputs[i].distance, 0.f));
    };
    const usize keep = std::min<usize>(budget, selected.size());
    std::partial_sort(selected.begin(), selected.begin() + static_cast<std::ptrdiff_t>(keep), selected.end(),
                      [&](u32 a, u32 b) {
                          const f32 pa = priority(a), pb = priority(b);
                          return pa != pb ? pa > pb : a < b; // 같은 우선순위면 번호순 (재현성)
                      });
    selected.resize(keep);
    return static_cast<u32>(keep);
}

BatchStats evaluateBatch(Executor& executor, std::span<CharacterInstance> chars, f32 dt,
                         std::span<EventQueue> eventQueues, usize grain) {
    std::atomic<u32> updated{0};
    std::atomic<u32> evaluated{0};
    executor.parallelFor(chars.size(), grain, [&](usize begin, usize end, u32) {
        u32 up = 0, ev = 0;
        for (usize i = begin; i < end; ++i) {
            CharacterInstance& c = chars[i];
            if (c.player == nullptr) {
                continue;
            }
            c.player->update(dt, i < eventQueues.size() ? &eventQueues[i] : nullptr);
            ++up;
            if (!c.evaluatePose || c.pose == nullptr || !c.player->skeleton()) {
                continue;
            }
            const Skeleton& skel = *c.player->skeleton();
            c.player->evaluate(*c.pose, c.lodMask);
            if (!c.modelMatrices.empty()) {
                computeModelMatrices(skel, *c.pose, c.modelMatrices);
                if (!c.skinningPalette.empty()) {
                    computeSkinningPalette(skel, c.modelMatrices, c.skinningPalette);
                }
            }
            ++ev;
        }
        updated.fetch_add(up, std::memory_order_relaxed);
        evaluated.fetch_add(ev, std::memory_order_relaxed);
    });
    return {updated.load(), evaluated.load()};
}

} // namespace kinetoryta
