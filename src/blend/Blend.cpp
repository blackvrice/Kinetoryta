#include <kinetoryta/blend/Blend.hpp>

#include <algorithm>
#include <cmath>
#include <numeric>

#include <kinetoryta/core/Simd.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

void blendPoses(const Pose& a, const Pose& b, f32 w, Pose& out) noexcept {
    const u32 n = std::min(a.boneCount(), b.boneCount());
    KINETORYTA_ASSERT(out.boneCount() >= n);
    const SimdKernels& k = activeSimdKernels();
    k.lerpFloats(a.translationFloats(), b.translationFloats(), w, out.translationFloats(), usize{n} * 3);
    k.lerpFloats(a.scaleFloats(), b.scaleFloats(), w, out.scaleFloats(), usize{n} * 3);
    k.nlerpQuats(a.rotationFloats(), b.rotationFloats(), w, out.rotationFloats(), n);
}

void blendPosesMasked(const Pose& a, const Pose& b, f32 w, const BoneMask& mask, Pose& out) noexcept {
    const u32 n = std::min({a.boneCount(), b.boneCount(), mask.boneCount()});
    for (u32 i = 0; i < n; ++i) {
        const f32 wi = w * mask[i];
        if (wi <= 0.f) {
            out.setLocal(i, a.local(i));
        } else if (wi >= 1.f) {
            out.setLocal(i, b.local(i));
        } else {
            out.setLocal(i, lerp(a.local(i), b.local(i), wi));
        }
    }
}

// ---- PoseAccumulator -----------------------------------------------------------------------------------------
void PoseAccumulator::begin(u32 n) {
    m_t.assign(n, Vec3{});
    m_r.assign(n, Quat{0.f, 0.f, 0.f, 0.f});
    m_s.assign(n, Vec3{});
    m_w.assign(n, 0.f);
    m_ref.resize(n);
    m_hasRef = false;
    m_uniform = true;
    m_total = 0.f;
}

void PoseAccumulator::add(const Pose& pose, f32 weight, const BoneMask* mask) {
    if (!(weight > 0.f)) {
        return;
    }
    const u32 n = std::min(pose.boneCount(), static_cast<u32>(m_w.size()));
    if (!m_hasRef) {
        std::copy_n(pose.rotations().begin(), n, m_ref.begin());
        m_hasRef = true;
    }
    m_total += weight;
    if (mask == nullptr) {
        const SimdKernels& k = activeSimdKernels();
        k.accumulateFloats(pose.translationFloats(), weight, &m_t.data()->x, usize{n} * 3);
        k.accumulateFloats(pose.scaleFloats(), weight, &m_s.data()->x, usize{n} * 3);
        k.accumulateQuats(pose.rotationFloats(), &m_ref.data()->x, weight, &m_r.data()->x, n);
        for (u32 i = 0; i < n; ++i) {
            m_w[i] += weight;
        }
        return;
    }
    m_uniform = false;
    const u32 mn = std::min(n, mask->boneCount());
    for (u32 i = 0; i < mn; ++i) {
        const f32 w = weight * (*mask)[i];
        if (w <= 0.f) {
            continue;
        }
        m_t[i] += pose.translations()[i] * w;
        m_s[i] += pose.scales()[i] * w;
        const Quat q = alignHemisphere(m_ref[i], pose.rotations()[i]);
        m_r[i] = kinetoryta::add(m_r[i], q * w);
        m_w[i] += w;
    }
}

void PoseAccumulator::finish(Pose& out) const {
    const u32 n = std::min(out.boneCount(), static_cast<u32>(m_w.size()));
    for (u32 i = 0; i < n; ++i) {
        const f32 w = m_w[i];
        if (w <= 1e-8f) {
            continue;
        }
        const f32 inv = 1.f / w;
        out.translations()[i] = m_t[i] * inv;
        out.scales()[i] = m_s[i] * inv;
        const Quat q = m_r[i];
        const f32 len = length(q);
        out.rotations()[i] = len > 1e-8f ? q * (1.f / len) : m_ref[i];
    }
}

// ---- Additive ------------------------------------------------------------------------------------------------
void makeAdditivePose(const Pose& source, const Pose& reference, Pose& additive) noexcept {
    const u32 n = std::min(source.boneCount(), reference.boneCount());
    KINETORYTA_ASSERT(additive.boneCount() >= n);
    for (u32 i = 0; i < n; ++i) {
        const Vec3 rs = reference.scales()[i];
        const Vec3 ss = source.scales()[i];
        additive.translations()[i] = source.translations()[i] - reference.translations()[i];
        additive.rotations()[i] = normalize(inverse(reference.rotations()[i]) * source.rotations()[i]);
        additive.scales()[i] = {std::abs(rs.x) > 1e-8f ? ss.x / rs.x : 1.f, std::abs(rs.y) > 1e-8f ? ss.y / rs.y : 1.f,
                                std::abs(rs.z) > 1e-8f ? ss.z / rs.z : 1.f};
    }
}

void applyAdditivePose(Pose& base, const Pose& additive, f32 weight, const BoneMask* mask) noexcept {
    const u32 n = std::min(base.boneCount(), additive.boneCount());
    const Quat identity{};
    for (u32 i = 0; i < n; ++i) {
        const f32 w = mask != nullptr ? (i < mask->boneCount() ? weight * (*mask)[i] : 0.f) : weight;
        if (w == 0.f) {
            continue;
        }
        base.translations()[i] += additive.translations()[i] * w;
        const Quat dr = w == 1.f ? additive.rotations()[i] : nlerp(identity, additive.rotations()[i], w);
        base.rotations()[i] = normalize(base.rotations()[i] * dr);
        const Vec3 ds = lerp(Vec3{1.f, 1.f, 1.f}, additive.scales()[i], w);
        base.scales()[i] = mul(base.scales()[i], ds);
    }
}

namespace {

Result<std::shared_ptr<const AnimationClip>> additiveFrom(const AnimationClip& src, const Skeleton& skel,
                                                          const Pose& ref) {
    ClipBuilder b(src.name() + "_additive");
    b.setDuration(src.duration())
        .setSampleRate(src.sampleRate())
        .setLooping(src.looping())
        .setAdditive(true)
        .setVersion(src.version())
        .setRotationSampling(src.rotationSampling())
        .setRootMotion(src.rootMotion());
    for (const auto& [k, v] : src.metadata()) {
        b.setMetadata(k, v);
    }
    for (const AnimationEvent& e : src.events().events()) {
        b.addEvent(e);
    }
    for (const ClipMarker& m : src.markers()) {
        b.addMarker(m.name, m.time);
    }
    for (const FloatTrack& f : src.floatTracks()) {
        b.addFloatTrack(f);
    }
    for (const BoneTrack& t : src.boneTracks()) {
        const auto bone = skel.findBone(t.boneId);
        if (!bone) {
            continue; // 골격에 없는 뼈: 덧셈 결과가 의미 없다
        }
        const Transform r = ref.local(*bone);
        BoneTrack out;
        out.bone = t.bone;
        out.boneId = t.boneId;
        out.translation.times = t.translation.times;
        for (Vec3 v : t.translation.values) {
            out.translation.values.push_back(v - r.translation);
        }
        out.rotation.times = t.rotation.times;
        const Quat inv = inverse(r.rotation);
        for (Quat q : t.rotation.values) {
            out.rotation.values.push_back(normalize(inv * q));
        }
        out.scale.times = t.scale.times;
        for (Vec3 s : t.scale.values) {
            out.scale.values.push_back({std::abs(r.scale.x) > 1e-8f ? s.x / r.scale.x : 1.f,
                                        std::abs(r.scale.y) > 1e-8f ? s.y / r.scale.y : 1.f,
                                        std::abs(r.scale.z) > 1e-8f ? s.z / r.scale.z : 1.f});
        }
        b.addBoneTrack(std::move(out));
    }
    return b.build();
}

} // namespace

Result<std::shared_ptr<const AnimationClip>> makeAdditiveClip(const AnimationClip& source, const Skeleton& skeleton,
                                                              f32 referenceTime) {
    auto binding = ClipBinding::create(skeleton, source);
    if (!binding) {
        return std::unexpected(binding.error());
    }
    Pose ref(skeleton);
    sampleClip(source, **binding, referenceTime, ref);
    return additiveFrom(source, skeleton, ref);
}

Result<std::shared_ptr<const AnimationClip>> makeAdditiveClip(const AnimationClip& source, const Skeleton& skeleton,
                                                              const Pose& reference) {
    if (reference.boneCount() != skeleton.boneCount()) {
        return makeError(ErrorCode::InvalidArgument, "reference pose bone count mismatch");
    }
    return additiveFrom(source, skeleton, reference);
}

void applyLayers(Pose& base, std::span<const PoseLayer> layers) noexcept {
    for (const PoseLayer& l : layers) {
        if (l.pose == nullptr || l.weight <= 0.f) {
            continue;
        }
        if (l.mode == LayerBlendMode::Additive) {
            applyAdditivePose(base, *l.pose, l.weight, l.mask);
        } else if (l.mask != nullptr) {
            blendPosesMasked(base, *l.pose, l.weight, *l.mask, base);
        } else {
            blendPoses(base, *l.pose, std::min(l.weight, 1.f), base);
        }
    }
}

// ---- BlendSpace1D --------------------------------------------------------------------------------------------
u32 BlendSpace1D::addSample(f32 position) {
    m_positions.push_back(position);
    return static_cast<u32>(m_positions.size() - 1);
}

Status BlendSpace1D::build() {
    if (m_positions.empty()) {
        return makeError(ErrorCode::InvalidArgument, "blend space has no samples");
    }
    m_order.resize(m_positions.size());
    std::iota(m_order.begin(), m_order.end(), 0u);
    std::stable_sort(m_order.begin(), m_order.end(), [&](u32 a, u32 b) { return m_positions[a] < m_positions[b]; });
    for (usize i = 0; i < m_order.size(); ++i) {
        if (!isFinite(m_positions[m_order[i]])) {
            return makeError(ErrorCode::InvalidArgument, "blend space sample is not finite");
        }
        if (i > 0 && m_positions[m_order[i]] == m_positions[m_order[i - 1]]) {
            return makeError(ErrorCode::InvalidArgument, "duplicate blend space sample position");
        }
    }
    return ok();
}

u32 BlendSpace1D::evaluate(f32 x, std::span<BlendSample> out) const noexcept {
    if (m_order.empty() || out.empty()) {
        return 0;
    }
    if (m_order.size() == 1 || x <= m_positions[m_order.front()]) {
        out[0] = {m_order.front(), 1.f};
        return 1;
    }
    if (x >= m_positions[m_order.back()]) {
        out[0] = {m_order.back(), 1.f};
        return 1;
    }
    usize hi = 1;
    while (hi < m_order.size() && m_positions[m_order[hi]] < x) {
        ++hi;
    }
    const u32 a = m_order[hi - 1];
    const u32 b = m_order[hi];
    const f32 t = (x - m_positions[a]) / (m_positions[b] - m_positions[a]);
    if (out.size() < 2) {
        out[0] = {t < 0.5f ? a : b, 1.f};
        return 1;
    }
    out[0] = {a, 1.f - t};
    out[1] = {b, t};
    return 2;
}

// ---- BlendSpace2D --------------------------------------------------------------------------------------------
u32 BlendSpace2D::addSample(Vec2 position) {
    m_points.push_back(position);
    return static_cast<u32>(m_points.size() - 1);
}

namespace {

f32 orient(Vec2 a, Vec2 b, Vec2 c) noexcept {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool inCircumcircle(Vec2 a, Vec2 b, Vec2 c, Vec2 p) noexcept {
    // a, b, c 반시계 전제
    const f64 ax = a.x - p.x, ay = a.y - p.y;
    const f64 bx = b.x - p.x, by = b.y - p.y;
    const f64 cx = c.x - p.x, cy = c.y - p.y;
    const f64 det = (ax * ax + ay * ay) * (bx * cy - cx * by) - (bx * bx + by * by) * (ax * cy - cx * ay) +
                    (cx * cx + cy * cy) * (ax * by - bx * ay);
    return det > 1e-12;
}

Vec2 sub(Vec2 a, Vec2 b) noexcept {
    return {a.x - b.x, a.y - b.y};
}

} // namespace

Status BlendSpace2D::build() {
    m_tris.clear();
    m_hull.clear();
    m_collinear = false;
    const u32 n = static_cast<u32>(m_points.size());
    if (n == 0) {
        return makeError(ErrorCode::InvalidArgument, "blend space has no samples");
    }
    for (u32 i = 0; i < n; ++i) {
        if (!isFinite(m_points[i].x) || !isFinite(m_points[i].y)) {
            return makeError(ErrorCode::InvalidArgument, "blend space sample is not finite");
        }
        for (u32 j = 0; j < i; ++j) {
            if (std::abs(m_points[i].x - m_points[j].x) < 1e-6f && std::abs(m_points[i].y - m_points[j].y) < 1e-6f) {
                return makeError(ErrorCode::InvalidArgument, "duplicate blend space sample position");
            }
        }
    }
    // 한 직선 위인가
    bool collinear = true;
    if (n >= 3) {
        for (u32 i = 2; i < n && collinear; ++i) {
            if (std::abs(orient(m_points[0], m_points[1], m_points[i])) > 1e-6f) {
                collinear = false;
            }
        }
    }
    if (n < 3 || collinear) {
        m_collinear = true;
        return ok();
    }

    // Bowyer–Watson: 큰 삼각형에서 시작해 점을 하나씩 넣는다
    Vec2 mn = m_points[0], mx = m_points[0];
    for (Vec2 p : m_points) {
        mn = {std::min(mn.x, p.x), std::min(mn.y, p.y)};
        mx = {std::max(mx.x, p.x), std::max(mx.y, p.y)};
    }
    const f32 d = std::max(mx.x - mn.x, mx.y - mn.y) * 20.f + 1.f;
    const Vec2 c{(mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f};
    std::vector<Vec2> pts = m_points;
    pts.push_back({c.x - d, c.y - d});
    pts.push_back({c.x + d, c.y - d});
    pts.push_back({c.x, c.y + d});
    std::vector<Triangle> tris{{n, n + 1, n + 2}};
    std::vector<std::pair<u32, u32>> edges;
    for (u32 i = 0; i < n; ++i) {
        edges.clear();
        std::vector<Triangle> keep;
        keep.reserve(tris.size());
        for (const Triangle& t : tris) {
            if (inCircumcircle(pts[t.a], pts[t.b], pts[t.c], pts[i])) {
                edges.emplace_back(t.a, t.b);
                edges.emplace_back(t.b, t.c);
                edges.emplace_back(t.c, t.a);
            } else {
                keep.push_back(t);
            }
        }
        // 경계 변 = 한 번만 나온 변
        for (usize e = 0; e < edges.size(); ++e) {
            bool shared = false;
            for (usize f = 0; f < edges.size(); ++f) {
                if (e != f && edges[e].first == edges[f].second && edges[e].second == edges[f].first) {
                    shared = true;
                    break;
                }
            }
            if (!shared) {
                Triangle t{edges[e].first, edges[e].second, i};
                if (orient(pts[t.a], pts[t.b], pts[t.c]) < 0.f) {
                    std::swap(t.a, t.b);
                }
                keep.push_back(t);
            }
        }
        tris = std::move(keep);
    }
    for (const Triangle& t : tris) {
        if (t.a < n && t.b < n && t.c < n && std::abs(orient(m_points[t.a], m_points[t.b], m_points[t.c])) > 1e-9f) {
            m_tris.push_back(t);
        }
    }
    // 볼록 껍질 변: 한 삼각형에만 속한 변
    for (const Triangle& t : m_tris) {
        const std::pair<u32, u32> es[3] = {{t.a, t.b}, {t.b, t.c}, {t.c, t.a}};
        for (auto e : es) {
            bool shared = false;
            for (const Triangle& o : m_tris) {
                const std::pair<u32, u32> os[3] = {{o.a, o.b}, {o.b, o.c}, {o.c, o.a}};
                for (auto f : os) {
                    if (f.first == e.second && f.second == e.first) {
                        shared = true;
                    }
                }
            }
            if (!shared) {
                m_hull.push_back(e);
            }
        }
    }
    if (m_tris.empty()) {
        m_collinear = true;
    }
    return ok();
}

u32 BlendSpace2D::evaluateSegment(Vec2 p, u32 a, u32 b, std::span<BlendSample> out) const noexcept {
    const Vec2 ab = sub(m_points[b], m_points[a]);
    const f32 len2 = dot(ab, ab);
    const f32 t = len2 > 0.f ? std::clamp(dot(sub(p, m_points[a]), ab) / len2, 0.f, 1.f) : 0.f;
    if (out.size() < 2 || t <= 0.f) {
        out[0] = {t < 0.5f ? a : b, 1.f};
        return 1;
    }
    if (t >= 1.f) {
        out[0] = {b, 1.f};
        return 1;
    }
    out[0] = {a, 1.f - t};
    out[1] = {b, t};
    return 2;
}

u32 BlendSpace2D::evaluate(Vec2 p, std::span<BlendSample> out) const noexcept {
    const u32 n = static_cast<u32>(m_points.size());
    if (n == 0 || out.empty()) {
        return 0;
    }
    if (n == 1) {
        out[0] = {0, 1.f};
        return 1;
    }
    if (m_collinear) {
        // 가장 가까운 선분
        f32 best = std::numeric_limits<f32>::max();
        u32 ba = 0, bb = 1;
        for (u32 i = 0; i < n; ++i) {
            for (u32 j = i + 1; j < n; ++j) {
                const Vec2 ab = sub(m_points[j], m_points[i]);
                const f32 t = std::clamp(dot(sub(p, m_points[i]), ab) / std::max(dot(ab, ab), 1e-12f), 0.f, 1.f);
                const Vec2 q{m_points[i].x + ab.x * t, m_points[i].y + ab.y * t};
                const f32 d2 = dot(sub(p, q), sub(p, q));
                if (d2 < best) {
                    best = d2;
                    ba = i;
                    bb = j;
                }
            }
        }
        return evaluateSegment(p, ba, bb, out);
    }
    for (const Triangle& t : m_tris) {
        const Vec2 a = m_points[t.a], b = m_points[t.b], c = m_points[t.c];
        const f32 area = orient(a, b, c);
        const f32 wa = orient(b, c, p) / area;
        const f32 wb = orient(c, a, p) / area;
        const f32 wc = 1.f - wa - wb;
        constexpr f32 eps = -1e-5f;
        if (wa >= eps && wb >= eps && wc >= eps) {
            const BlendSample s[3] = {{t.a, std::max(wa, 0.f)}, {t.b, std::max(wb, 0.f)}, {t.c, std::max(wc, 0.f)}};
            const f32 sum = s[0].weight + s[1].weight + s[2].weight;
            u32 count = 0;
            for (const BlendSample& x : s) {
                if (x.weight > 0.f && count < out.size()) {
                    out[count++] = {x.index, x.weight / sum};
                }
            }
            return count;
        }
    }
    // 껍질 밖: 가장 가까운 껍질 변으로 투영
    f32 best = std::numeric_limits<f32>::max();
    std::pair<u32, u32> be = m_hull.empty() ? std::pair<u32, u32>{0, 1} : m_hull.front();
    for (auto e : m_hull) {
        const Vec2 ab = sub(m_points[e.second], m_points[e.first]);
        const f32 t = std::clamp(dot(sub(p, m_points[e.first]), ab) / std::max(dot(ab, ab), 1e-12f), 0.f, 1.f);
        const Vec2 q{m_points[e.first].x + ab.x * t, m_points[e.first].y + ab.y * t};
        const f32 d2 = dot(sub(p, q), sub(p, q));
        if (d2 < best) {
            best = d2;
            be = e;
        }
    }
    return evaluateSegment(p, be.first, be.second, out);
}

f32 syncedDuration(std::span<const BlendSample> samples, std::span<const f32> durations) noexcept {
    f32 d = 0.f;
    f32 w = 0.f;
    for (const BlendSample& s : samples) {
        if (s.index < durations.size()) {
            d += durations[s.index] * s.weight;
            w += s.weight;
        }
    }
    return w > 0.f ? d / w : 0.f;
}

void sampleBlendSpace(std::span<const BlendSpaceClip> clips, std::span<const BlendSample> weights, f32 normalizedTime,
                      const Skeleton& skeleton, Pose& scratch, PoseAccumulator& acc, Pose& out) {
    acc.begin(skeleton.boneCount());
    for (const BlendSample& s : weights) {
        if (s.index >= clips.size() || s.weight <= 0.f) {
            continue;
        }
        const BlendSpaceClip& c = clips[s.index];
        if (c.clip == nullptr || c.binding == nullptr) {
            continue;
        }
        scratch.setRest(skeleton);
        sampleClip(*c.clip, *c.binding, normalizedTime * c.clip->duration(), scratch);
        acc.add(scratch, s.weight);
    }
    acc.finish(out);
}

} // namespace kinetoryta
