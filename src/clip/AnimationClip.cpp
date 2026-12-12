#include <kinetoryta/clip/AnimationClip.hpp>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

const FloatTrack* AnimationClip::findFloatTrack(NameId id) const noexcept {
    for (const FloatTrack& t : m_floatTracks) {
        if (t.id == id) {
            return &t;
        }
    }
    return nullptr;
}

const BoneTrack* AnimationClip::findBoneTrack(NameId id) const noexcept {
    for (const BoneTrack& t : m_boneTracks) {
        if (t.boneId == id) {
            return &t;
        }
    }
    return nullptr;
}

usize AnimationClip::keyCount() const noexcept {
    usize n = 0;
    for (const BoneTrack& t : m_boneTracks) {
        n += t.translation.size() + t.rotation.size() + t.scale.size();
    }
    for (const FloatTrack& f : m_floatTracks) {
        n += f.keys.size();
    }
    return n;
}

usize AnimationClip::memoryBytes() const noexcept {
    usize b = sizeof(AnimationClip);
    for (const BoneTrack& t : m_boneTracks) {
        b += t.translation.times.capacity() * 4 + t.translation.values.capacity() * sizeof(Vec3);
        b += t.rotation.times.capacity() * 4 + t.rotation.values.capacity() * sizeof(Quat);
        b += t.scale.times.capacity() * 4 + t.scale.values.capacity() * sizeof(Vec3);
        b += t.bone.capacity();
    }
    for (const FloatTrack& f : m_floatTracks) {
        b += f.keys.times.capacity() * 8 + f.name.capacity();
    }
    return b;
}

// ---- Builder ---------------------------------------------------------------------------------------------------
ClipBuilder& ClipBuilder::setMetadata(std::string key, std::string value) {
    for (auto& [k, v] : m_metadata) {
        if (k == key) {
            v = std::move(value);
            return *this;
        }
    }
    m_metadata.emplace_back(std::move(key), std::move(value));
    return *this;
}

BoneTrack& ClipBuilder::track(std::string_view bone) {
    for (BoneTrack& t : m_tracks) {
        if (t.bone == bone) {
            return t;
        }
    }
    BoneTrack t;
    t.bone = std::string(bone);
    t.boneId = NameId::of(bone);
    m_tracks.push_back(std::move(t));
    return m_tracks.back();
}

FloatTrack& ClipBuilder::floatTrack(std::string_view name) {
    for (FloatTrack& t : m_floats) {
        if (t.name == name) {
            return t;
        }
    }
    FloatTrack t;
    t.name = std::string(name);
    t.id = NameId::of(name);
    m_floats.push_back(std::move(t));
    return m_floats.back();
}

ClipBuilder& ClipBuilder::addTranslationKey(std::string_view bone, f32 time, Vec3 v) {
    auto& k = track(bone).translation;
    k.times.push_back(time);
    k.values.push_back(v);
    return *this;
}
ClipBuilder& ClipBuilder::addRotationKey(std::string_view bone, f32 time, Quat q) {
    auto& k = track(bone).rotation;
    k.times.push_back(time);
    k.values.push_back(q);
    return *this;
}
ClipBuilder& ClipBuilder::addScaleKey(std::string_view bone, f32 time, Vec3 s) {
    auto& k = track(bone).scale;
    k.times.push_back(time);
    k.values.push_back(s);
    return *this;
}
ClipBuilder& ClipBuilder::addFloatKey(std::string_view channel, f32 time, f32 v) {
    auto& k = floatTrack(channel).keys;
    k.times.push_back(time);
    k.values.push_back(v);
    return *this;
}
ClipBuilder& ClipBuilder::addEvent(const AnimationEvent& e) {
    m_events.push_back(e);
    return *this;
}
ClipBuilder& ClipBuilder::addMarker(std::string name, f32 time) {
    ClipMarker m;
    m.id = NameId::of(name);
    m.name = std::move(name);
    m.time = time;
    m_markers.push_back(std::move(m));
    return *this;
}
ClipBuilder& ClipBuilder::addBoneTrack(BoneTrack t) {
    t.boneId = NameId::of(t.bone);
    BoneTrack& dst = track(t.bone);
    dst = std::move(t);
    return *this;
}
ClipBuilder& ClipBuilder::addFloatTrack(FloatTrack t) {
    t.id = NameId::of(t.name);
    FloatTrack& dst = floatTrack(t.name);
    dst = std::move(t);
    return *this;
}

namespace {

template <class T>
Status normalizeKeys(TrackKeys<T>& k, const std::string& where, f32& maxTime) {
    if (k.times.size() != k.values.size()) {
        return makeError(ErrorCode::ValidationFailed, "key time/value count mismatch", where);
    }
    std::vector<usize> order(k.times.size());
    std::iota(order.begin(), order.end(), usize{0});
    for (f32 t : k.times) {
        if (!std::isfinite(t) || t < 0.f) {
            return makeError(ErrorCode::ValidationFailed, "key time is negative or not finite", where);
        }
    }
    std::stable_sort(order.begin(), order.end(), [&](usize a, usize b) { return k.times[a] < k.times[b]; });
    TrackKeys<T> out;
    for (usize i : order) {
        if (!out.times.empty() && out.times.back() == k.times[i]) {
            out.values.back() = k.values[i]; // 같은 시각: 나중 값
            continue;
        }
        out.times.push_back(k.times[i]);
        out.values.push_back(k.values[i]);
    }
    if (!out.times.empty()) {
        maxTime = std::max(maxTime, out.times.back());
    }
    k = std::move(out);
    return {};
}

} // namespace

Result<std::shared_ptr<const AnimationClip>> ClipBuilder::build() const {
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = m_name;
    clip->m_nameId = NameId::of(m_name);
    clip->m_sampleRate = m_sampleRate > 0.f && std::isfinite(m_sampleRate) ? m_sampleRate : 30.f;
    clip->m_looping = m_looping;
    clip->m_additive = m_additive;
    clip->m_version = m_version;
    clip->m_rotationSampling = m_rotationSampling;
    clip->m_rootMotion = m_rootMotion;
    clip->m_metadata = m_metadata;
    f32 maxTime = 0.f;
    clip->m_boneTracks = m_tracks;
    for (BoneTrack& t : clip->m_boneTracks) {
        if (t.bone.empty()) {
            return makeError(ErrorCode::ValidationFailed, "bone track with empty bone name", m_name);
        }
        if (auto s = normalizeKeys(t.translation, t.bone, maxTime); !s) {
            return std::unexpected(s.error());
        }
        if (auto s = normalizeKeys(t.rotation, t.bone, maxTime); !s) {
            return std::unexpected(s.error());
        }
        if (auto s = normalizeKeys(t.scale, t.bone, maxTime); !s) {
            return std::unexpected(s.error());
        }
        for (const Vec3& v : t.translation.values) {
            if (!isFinite(v)) {
                return makeError(ErrorCode::ValidationFailed, "translation key not finite", t.bone);
            }
        }
        for (const Vec3& v : t.scale.values) {
            if (!isFinite(v)) {
                return makeError(ErrorCode::ValidationFailed, "scale key not finite", t.bone);
            }
        }
        for (usize i = 0; i < t.rotation.values.size(); ++i) {
            Quat q = t.rotation.values[i];
            if (!isFinite(q) || dot(q, q) < 1e-12f) {
                return makeError(ErrorCode::ValidationFailed, "rotation key not finite or zero", t.bone);
            }
            q = normalize(q);
            if (i > 0) {
                q = alignHemisphere(t.rotation.values[i - 1], q);
            }
            t.rotation.values[i] = q;
        }
    }
    // 같은 뼈 이름 두 트랙은 track() 이 막는다
    clip->m_floatTracks = m_floats;
    for (FloatTrack& f : clip->m_floatTracks) {
        if (auto s = normalizeKeys(f.keys, f.name, maxTime); !s) {
            return std::unexpected(s.error());
        }
        for (f32 v : f.keys.values) {
            if (!std::isfinite(v)) {
                return makeError(ErrorCode::ValidationFailed, "float key not finite", f.name);
            }
        }
    }
    for (const AnimationEvent& e : m_events) {
        if (!std::isfinite(e.time) || e.time < 0.f || !std::isfinite(e.duration) || e.duration < 0.f) {
            return makeError(ErrorCode::ValidationFailed, "event time/duration invalid", m_name);
        }
    }
    if (m_duration >= 0.f) {
        if (!std::isfinite(m_duration)) {
            return makeError(ErrorCode::ValidationFailed, "duration not finite", m_name);
        }
        clip->m_duration = m_duration;
    } else {
        clip->m_duration = maxTime;
    }
    clip->m_events = EventTrack(m_events);
    clip->m_markers = m_markers;
    std::stable_sort(clip->m_markers.begin(), clip->m_markers.end(),
                     [](const ClipMarker& a, const ClipMarker& b) { return a.time < b.time; });
    return std::shared_ptr<const AnimationClip>(std::move(clip));
}

// ---- Binding ---------------------------------------------------------------------------------------------------
Result<std::shared_ptr<const ClipBinding>> ClipBinding::create(const Skeleton& skeleton, const AnimationClip& clip) {
    auto b = std::make_shared<ClipBinding>();
    b->m_skeletonId = skeleton.id();
    b->m_boneCount = skeleton.boneCount();
    for (const BoneTrack& t : clip.boneTracks()) {
        const auto bone = skeleton.findBone(t.bone);
        b->m_trackBones.push_back(bone ? *bone : kInvalidIndex);
        if (!bone) {
            ++b->m_unbound;
        }
    }
    if (!clip.rootMotion().rootBone.empty()) {
        const auto r = skeleton.findBone(clip.rootMotion().rootBone);
        if (!r) {
            return makeError(ErrorCode::NotFound, "root motion bone not in skeleton", clip.rootMotion().rootBone);
        }
        b->m_rootBone = *r;
    }
    return std::shared_ptr<const ClipBinding>(std::move(b));
}

// ---- Sampling --------------------------------------------------------------------------------------------------
u32 findKey(std::span<const f32> times, f32 t, u32 cursor) noexcept {
    const u32 n = static_cast<u32>(times.size());
    if (n < 2) {
        return 0;
    }
    if (cursor + 1 < n && times[cursor] <= t && t < times[cursor + 1]) {
        return cursor;
    }
    if (cursor + 2 < n && times[cursor + 1] <= t && t < times[cursor + 2]) {
        return cursor + 1;
    }
    auto it = std::upper_bound(times.begin(), times.end(), t);
    u32 i = it == times.begin() ? 0u : static_cast<u32>(it - times.begin()) - 1u;
    return std::min(i, n - 2);
}

namespace {

template <class T, class Lerp>
T sampleKeys(const TrackKeys<T>& k, f32 t, u32* cursor, Lerp lerpFn) noexcept {
    const usize n = k.times.size();
    if (n == 1 || t <= k.times[0]) {
        return k.values[0];
    }
    if (t >= k.times[n - 1]) {
        if (cursor) {
            *cursor = static_cast<u32>(n - 2);
        }
        return k.values[n - 1];
    }
    const u32 i = findKey(k.times, t, cursor ? *cursor : 0u);
    if (cursor) {
        *cursor = i;
    }
    const f32 t0 = k.times[i], t1 = k.times[i + 1];
    const f32 u = t1 > t0 ? (t - t0) / (t1 - t0) : 0.f;
    return lerpFn(k.values[i], k.values[i + 1], u);
}

inline Vec3 lerpV3(Vec3 a, Vec3 b, f32 u) noexcept {
    return a + (b - a) * u;
}

} // namespace

f32 sampleFloatTrack(const FloatTrack& track, f32 time, u32* cursor) noexcept {
    if (track.keys.empty()) {
        return 0.f;
    }
    return sampleKeys(track.keys, time, cursor, [](f32 a, f32 b, f32 u) { return a + (b - a) * u; });
}

Transform sampleBone(const BoneTrack& t, f32 time, const Transform& fb, RotationSampling rs) noexcept {
    Transform r = fb;
    if (!t.translation.empty()) {
        r.translation = sampleKeys(t.translation, time, nullptr, lerpV3);
    }
    if (!t.rotation.empty()) {
        r.rotation = rs == RotationSampling::Slerp ? sampleKeys(t.rotation, time, nullptr, [](Quat a, Quat b, f32 u) { return slerp(a, b, u); })
                                                   : sampleKeys(t.rotation, time, nullptr, [](Quat a, Quat b, f32 u) { return nlerp(a, b, u); });
    }
    if (!t.scale.empty()) {
        r.scale = sampleKeys(t.scale, time, nullptr, lerpV3);
    }
    return r;
}

void sampleClip(const AnimationClip& clip, const ClipBinding& binding, f32 time, Pose& out, SamplingCache* cache,
                const BoneMask* lodMask) noexcept {
    const auto tracks = clip.boneTracks();
    const auto bones = binding.trackBones();
    const usize n = std::min(tracks.size(), bones.size());
    if (cache && cache->cursors.size() != n * 3) {
        cache->cursors.assign(n * 3, 0u);
    }
    auto ts = out.translations();
    auto rs = out.rotations();
    auto ss = out.scales();
    const bool slerpRot = clip.rotationSampling() == RotationSampling::Slerp;
    for (usize i = 0; i < n; ++i) {
        const BoneIndex b = bones[i];
        if (b == kInvalidIndex || b >= out.boneCount()) {
            continue;
        }
        if (lodMask && b < lodMask->boneCount() && (*lodMask)[b] <= 0.f) {
            continue;
        }
        const BoneTrack& t = tracks[i];
        u32* cur = cache ? &cache->cursors[i * 3] : nullptr;
        if (!t.translation.empty()) {
            ts[b] = sampleKeys(t.translation, time, cur, lerpV3);
        }
        if (!t.rotation.empty()) {
            rs[b] = slerpRot ? sampleKeys(t.rotation, time, cur ? cur + 1 : nullptr,
                                          [](Quat a, Quat c, f32 u) { return slerp(a, c, u); })
                             : sampleKeys(t.rotation, time, cur ? cur + 1 : nullptr,
                                          [](Quat a, Quat c, f32 u) { return nlerp(a, c, u); });
        }
        if (!t.scale.empty()) {
            ss[b] = sampleKeys(t.scale, time, cur ? cur + 2 : nullptr, lerpV3);
        }
    }
}

} // namespace kinetoryta
