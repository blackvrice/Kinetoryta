#include <kinetoryta/recording/Recorder.hpp>

#include <algorithm>
#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

PoseRecorder::PoseRecorder(std::shared_ptr<const Skeleton> skeleton, usize reserveFrames)
    : m_skeleton(std::move(skeleton)) {
    if (m_skeleton && reserveFrames > 0) {
        const usize n = reserveFrames * m_skeleton->boneCount();
        m_times.reserve(reserveFrames);
        m_t.reserve(n);
        m_r.reserve(n);
        m_s.reserve(n);
    }
}

void PoseRecorder::reset() {
    m_times.clear();
    m_t.clear();
    m_r.clear();
    m_s.clear();
    m_floats.clear();
    m_events.clear();
}

Status PoseRecorder::record(f32 time, const Pose& pose) {
    if (!m_skeleton) {
        return makeError(ErrorCode::InvalidArgument, "recorder has no skeleton");
    }
    if (pose.boneCount() != m_skeleton->boneCount()) {
        return makeError(ErrorCode::InvalidArgument, "pose bone count does not match recorder skeleton");
    }
    if (!std::isfinite(time) || (!m_times.empty() && time <= m_times.back())) {
        return makeError(ErrorCode::InvalidArgument, "record time must increase");
    }
    m_times.push_back(time);
    const u32 n = pose.boneCount();
    // 앞 프레임과 같은 반구로 (보간 불연속 방지)
    const usize prev = m_r.size() >= n ? m_r.size() - n : 0;
    const bool hasPrev = m_r.size() >= n;
    m_t.insert(m_t.end(), pose.translations().begin(), pose.translations().end());
    for (u32 i = 0; i < n; ++i) {
        const Quat q = pose.rotations()[i];
        m_r.push_back(hasPrev ? alignHemisphere(m_r[prev + i], q) : q);
    }
    m_s.insert(m_s.end(), pose.scales().begin(), pose.scales().end());
    return ok();
}

Status PoseRecorder::recordFloat(std::string_view channel, f32 time, f32 value) {
    if (!std::isfinite(time) || !std::isfinite(value)) {
        return makeError(ErrorCode::InvalidArgument, "float channel value not finite");
    }
    const NameId id = NameId::of(channel);
    auto it = std::find_if(m_floats.begin(), m_floats.end(), [&](const FloatTrack& f) { return f.id == id; });
    if (it == m_floats.end()) {
        FloatTrack f;
        f.name = std::string(channel);
        f.id = id;
        m_floats.push_back(std::move(f));
        it = m_floats.end() - 1;
    }
    if (!it->keys.times.empty() && time <= it->keys.times.back()) {
        return makeError(ErrorCode::InvalidArgument, "record time must increase", std::string(channel));
    }
    it->keys.times.push_back(time);
    it->keys.values.push_back(value);
    return ok();
}

Result<std::shared_ptr<const AnimationClip>> PoseRecorder::build(std::string name, f32 sampleRate, bool looping,
                                                                const RecorderOptions& o) const {
    if (!m_skeleton || m_times.empty()) {
        return makeError(ErrorCode::InvalidArgument, "nothing recorded");
    }
    const Skeleton& skel = *m_skeleton;
    const u32 n = skel.boneCount();
    const usize frames = m_times.size();
    const f32 t0 = m_times.front();
    ClipBuilder b(std::move(name));
    b.setSampleRate(sampleRate).setLooping(looping).setDuration(m_times.back() - t0);
    for (u32 bone = 0; bone < n; ++bone) {
        const Transform rest = skel.restPose()[bone];
        BoneTrack t;
        t.bone = std::string(skel.boneName(bone));
        t.boneId = skel.boneId(bone);
        bool constT = true, constR = true, constS = true;
        const Vec3 ft = m_t[bone];
        const Quat fr = m_r[bone];
        const Vec3 fs = m_s[bone];
        for (usize f = 1; f < frames; ++f) {
            const usize i = f * n + bone;
            constT = constT && distance(m_t[i], ft) <= o.positionTolerance;
            constR = constR && angleBetween(m_r[i], fr) <= o.rotationTolerance;
            constS = constS && distance(m_s[i], fs) <= o.scaleTolerance;
        }
        auto fill = [&](auto& keys, const auto& src, bool constant) {
            if (constant) {
                keys.times.push_back(0.f);
                keys.values.push_back(src[bone]);
                return;
            }
            keys.times.reserve(frames);
            keys.values.reserve(frames);
            for (usize f = 0; f < frames; ++f) {
                keys.times.push_back(m_times[f] - t0);
                keys.values.push_back(src[f * n + bone]);
            }
        };
        const bool dropT = o.dropRestChannels && constT && distance(ft, rest.translation) <= o.positionTolerance;
        const bool dropR = o.dropRestChannels && constR && angleBetween(fr, rest.rotation) <= o.rotationTolerance;
        const bool dropS = o.dropRestChannels && constS && distance(fs, rest.scale) <= o.scaleTolerance;
        if (!dropT) {
            fill(t.translation, m_t, constT);
        }
        if (!dropR) {
            fill(t.rotation, m_r, constR);
        }
        if (!dropS) {
            fill(t.scale, m_s, constS);
        }
        if (!t.translation.empty() || !t.rotation.empty() || !t.scale.empty()) {
            b.addBoneTrack(std::move(t));
        }
    }
    for (FloatTrack f : m_floats) {
        for (f32& t : f.keys.times) {
            t -= t0;
        }
        b.addFloatTrack(std::move(f));
    }
    for (AnimationEvent e : m_events) {
        e.time = std::max(0.f, e.time - t0);
        b.addEvent(e);
    }
    return b.build();
}

} // namespace kinetoryta
