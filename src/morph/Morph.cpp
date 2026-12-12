#include <kinetoryta/morph/Morph.hpp>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

u32 MorphTargetSet::addTargetDense(std::string name, std::span<const Vec3> pos, std::span<const Vec3> nrm,
                                   f32 threshold) {
    MorphTarget t;
    t.id = NameId::of(name);
    t.name = std::move(name);
    const f32 th2 = threshold * threshold;
    for (usize v = 0; v < pos.size(); ++v) {
        const bool posMoves = lengthSquared(pos[v]) > th2;
        const bool nrmMoves = v < nrm.size() && lengthSquared(nrm[v]) > th2;
        if (posMoves || nrmMoves) {
            t.indices.push_back(static_cast<u32>(v));
            t.positionDeltas.push_back(pos[v]);
            if (!nrm.empty()) {
                t.normalDeltas.push_back(v < nrm.size() ? nrm[v] : Vec3{});
            }
        }
    }
    m_vertexCount = std::max(m_vertexCount, static_cast<u32>(pos.size()));
    return addTarget(std::move(t));
}

u32 MorphTargetSet::addTarget(MorphTarget target) {
    if (target.id.value == 0 && !target.name.empty()) {
        target.id = NameId::of(target.name);
    }
    if (!target.indices.empty()) {
        m_vertexCount = std::max(m_vertexCount, target.indices.back() + 1);
    }
    m_targets.push_back(std::move(target));
    return static_cast<u32>(m_targets.size() - 1);
}

Status MorphTargetSet::validate() const {
    for (const MorphTarget& t : m_targets) {
        if (t.indices.size() != t.positionDeltas.size() ||
            (!t.normalDeltas.empty() && t.normalDeltas.size() != t.indices.size())) {
            return makeError(ErrorCode::ValidationFailed, "morph target array sizes differ", t.name);
        }
        for (usize i = 0; i < t.indices.size(); ++i) {
            if (t.indices[i] >= m_vertexCount || (i > 0 && t.indices[i] <= t.indices[i - 1])) {
                return makeError(ErrorCode::ValidationFailed, "morph target indices not ascending or out of range",
                                 t.name);
            }
            if (!isFinite(t.positionDeltas[i])) {
                return makeError(ErrorCode::ValidationFailed, "morph delta not finite", t.name);
            }
        }
    }
    for (const CorrectiveMorph& c : m_correctives) {
        if (c.target >= m_targets.size() || c.drivers.empty()) {
            return makeError(ErrorCode::ValidationFailed, "corrective morph has invalid target or no drivers");
        }
        for (u32 d : c.drivers) {
            if (d >= m_targets.size() || d == c.target) {
                return makeError(ErrorCode::ValidationFailed, "corrective morph driver invalid");
            }
        }
    }
    return ok();
}

u32 MorphTargetSet::findTarget(NameId id) const noexcept {
    for (u32 i = 0; i < m_targets.size(); ++i) {
        if (m_targets[i].id == id) {
            return i;
        }
    }
    return kInvalidIndex;
}

usize MorphTargetSet::memoryBytes() const noexcept {
    usize b = 0;
    for (const MorphTarget& t : m_targets) {
        b += t.indices.capacity() * sizeof(u32) + (t.positionDeltas.capacity() + t.normalDeltas.capacity()) * sizeof(Vec3);
    }
    return b;
}

void blendMorphWeights(const MorphWeights& a, const MorphWeights& b, f32 w, MorphWeights& out) noexcept {
    const u32 n = std::min({a.size(), b.size(), out.size()});
    for (u32 i = 0; i < n; ++i) {
        out.set(i, lerpf(a[i], b[i], w));
    }
}

void applyCorrectives(const MorphTargetSet& set, MorphWeights& weights) noexcept {
    for (const CorrectiveMorph& c : set.correctives()) {
        if (c.target >= weights.size()) {
            continue;
        }
        f32 w = 1.f;
        for (u32 d : c.drivers) {
            w *= d < weights.size() ? clamp01(weights[d]) : 0.f;
        }
        weights.set(c.target, w);
    }
}

MorphChannelBinding::MorphChannelBinding(const AnimationClip& clip, const MorphTargetSet& set) {
    const auto tracks = clip.floatTracks();
    for (u32 i = 0; i < tracks.size(); ++i) {
        const u32 t = set.findTarget(tracks[i].id);
        if (t != kInvalidIndex) {
            m_pairs.emplace_back(i, t);
        }
    }
}

void MorphChannelBinding::sample(const AnimationClip& clip, f32 time, MorphWeights& out) const noexcept {
    const auto tracks = clip.floatTracks();
    for (auto [track, target] : m_pairs) {
        if (track < tracks.size() && target < out.size()) {
            out.set(target, sampleFloatTrack(tracks[track], time));
        }
    }
}

void applyVisemes(std::span<const VisemeMapping> map, std::span<const std::pair<NameId, f32>> visemeWeights,
                  MorphWeights& out) noexcept {
    for (const VisemeMapping& m : map) {
        if (m.target < out.size()) {
            out.set(m.target, 0.f);
        }
    }
    for (const auto& [id, w] : visemeWeights) {
        for (const VisemeMapping& m : map) {
            if (m.viseme == id && m.target < out.size()) {
                out.set(m.target, std::clamp(out[m.target] + w * m.scale, 0.f, 1.f));
            }
        }
    }
}

void applyMorphTargets(const MorphTargetSet& set, const MorphWeights& weights, std::span<const Vec3> basePos,
                       std::span<const Vec3> baseNrm, std::span<Vec3> outPos, std::span<Vec3> outNrm,
                       f32 epsilon) noexcept {
    const usize vc = std::min(basePos.size(), outPos.size());
    if (outPos.data() != basePos.data()) {
        std::copy_n(basePos.begin(), vc, outPos.begin());
    }
    const bool normals = !baseNrm.empty() && outNrm.size() >= vc && baseNrm.size() >= vc;
    if (normals && outNrm.data() != baseNrm.data()) {
        std::copy_n(baseNrm.begin(), vc, outNrm.begin());
    }
    const u32 n = std::min(set.targetCount(), weights.size());
    bool touchedNormals = false;
    for (u32 ti = 0; ti < n; ++ti) {
        const f32 w = weights[ti];
        if (std::abs(w) < epsilon) {
            continue;
        }
        const MorphTarget& t = set.target(ti);
        for (usize k = 0; k < t.indices.size(); ++k) {
            const u32 v = t.indices[k];
            if (v >= vc) {
                break;
            }
            outPos[v] += t.positionDeltas[k] * w;
            if (normals && !t.normalDeltas.empty()) {
                outNrm[v] += t.normalDeltas[k] * w;
                touchedNormals = true;
            }
        }
    }
    if (touchedNormals) {
        for (usize v = 0; v < vc; ++v) {
            outNrm[v] = safeNormalize(outNrm[v], baseNrm[v]);
        }
    }
}

usize buildDenseMorphBuffer(const MorphTargetSet& set, std::span<f32> out) noexcept {
    const usize vc = set.vertexCount();
    const usize need = usize{set.targetCount()} * vc * 3;
    if (out.size() < need) {
        return 0;
    }
    std::fill_n(out.begin(), need, 0.f);
    for (u32 ti = 0; ti < set.targetCount(); ++ti) {
        const MorphTarget& t = set.target(ti);
        f32* base = out.data() + usize{ti} * vc * 3;
        for (usize k = 0; k < t.indices.size(); ++k) {
            f32* d = base + usize{t.indices[k]} * 3;
            d[0] = t.positionDeltas[k].x;
            d[1] = t.positionDeltas[k].y;
            d[2] = t.positionDeltas[k].z;
        }
    }
    return need;
}

u32 selectActiveMorphs(const MorphWeights& weights, u32 maxActive, std::span<u32> outTargets,
                       std::span<f32> outWeights, f32 epsilon) noexcept {
    const u32 cap = std::min({maxActive, static_cast<u32>(outTargets.size()), static_cast<u32>(outWeights.size())});
    u32 count = 0;
    for (u32 i = 0; i < weights.size(); ++i) {
        const f32 w = weights[i];
        if (std::abs(w) < epsilon) {
            continue;
        }
        // 삽입 정렬 (|w| 큰 순, cap 개)
        u32 pos = count;
        while (pos > 0 && std::abs(outWeights[pos - 1]) < std::abs(w)) {
            if (pos < cap) {
                outTargets[pos] = outTargets[pos - 1];
                outWeights[pos] = outWeights[pos - 1];
            }
            --pos;
        }
        if (pos < cap) {
            outTargets[pos] = i;
            outWeights[pos] = w;
            count = std::min(count + 1, cap);
        }
    }
    return count;
}

Result<VertexAnimationClip> VertexAnimationClip::create(u32 vertexCount, f32 frameRate,
                                                        std::vector<std::vector<Vec3>> frames, bool looping) {
    if (frames.empty() || vertexCount == 0 || !(frameRate > 0.f) || !std::isfinite(frameRate)) {
        return makeError(ErrorCode::InvalidArgument, "vertex animation needs frames, vertices and a positive rate");
    }
    VertexAnimationClip c;
    c.m_frames = static_cast<u32>(frames.size());
    c.m_vertices = vertexCount;
    c.m_rate = frameRate;
    c.m_looping = looping;
    c.m_data.reserve(usize{vertexCount} * frames.size());
    for (const auto& f : frames) {
        if (f.size() != vertexCount) {
            return makeError(ErrorCode::InvalidArgument, "vertex animation frame size mismatch");
        }
        c.m_data.insert(c.m_data.end(), f.begin(), f.end());
    }
    return c;
}

f32 VertexAnimationClip::duration() const noexcept {
    if (m_frames == 0) {
        return 0.f;
    }
    return static_cast<f32>(m_looping ? m_frames : m_frames - 1) / m_rate;
}

void VertexAnimationClip::sample(f32 time, std::span<Vec3> out) const noexcept {
    if (m_frames == 0) {
        return;
    }
    const usize vc = std::min<usize>(m_vertices, out.size());
    f32 f = time * m_rate;
    if (m_looping) {
        f = std::fmod(f, static_cast<f32>(m_frames));
        if (f < 0.f) {
            f += static_cast<f32>(m_frames);
        }
    } else {
        f = std::clamp(f, 0.f, static_cast<f32>(m_frames - 1));
    }
    const u32 a = std::min(static_cast<u32>(f), m_frames - 1);
    const u32 b = m_looping ? (a + 1) % m_frames : std::min(a + 1, m_frames - 1);
    const f32 u = f - static_cast<f32>(a);
    const Vec3* fa = m_data.data() + usize{a} * m_vertices;
    const Vec3* fb = m_data.data() + usize{b} * m_vertices;
    for (usize v = 0; v < vc; ++v) {
        out[v] = lerp(fa[v], fb[v], u);
    }
}

} // namespace kinetoryta
