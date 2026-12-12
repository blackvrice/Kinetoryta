#include <kinetoryta/skeletal/RootMotion.hpp>

#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

namespace {
const Vec3 kUp{0.f, 1.f, 0.f};

Quat yawQuat(f32 yaw) noexcept {
    return fromAxisAngle(kUp, yaw);
}
} // namespace

RootMotionDelta compose(const RootMotionDelta& a, const RootMotionDelta& b) noexcept {
    return {a.translation + rotate(a.rotation, b.translation), normalize(a.rotation * b.rotation)};
}

RootMotionDelta blend(const RootMotionDelta& a, const RootMotionDelta& b, f32 w) noexcept {
    return {lerp(a.translation, b.translation, w), nlerp(a.rotation, b.rotation, w)};
}

RootMotionDelta scaled(const RootMotionDelta& d, f32 s) noexcept {
    return {d.translation * s, d.rotation};
}

f32 yawOf(Quat q) noexcept {
    const Vec3 f = rotate(q, Vec3{0.f, 0.f, -1.f});
    if (f.x * f.x + f.z * f.z < 1e-10f) {
        // 앞 방향이 수직: 오른쪽 축으로 판단
        const Vec3 r = rotate(q, Vec3{1.f, 0.f, 0.f});
        return std::atan2(-r.z, r.x);
    }
    return std::atan2(-f.x, -f.z);
}

RootMotionExtractor::RootMotionExtractor(const AnimationClip& clip, const ClipBinding& binding,
                                         const Skeleton& skeleton) {
    const BoneIndex bone = binding.rootMotionBone();
    if (bone == kInvalidIndex || bone >= skeleton.boneCount()) {
        return;
    }
    m_clip = &clip;
    m_bone = bone;
    m_rest = skeleton.restPose()[bone];
    m_track = clip.findBoneTrack(skeleton.boneId(bone));
    if (m_track == nullptr) {
        m_track = nullptr;
        m_bone = kInvalidIndex;
        return;
    }
    m_start = sampleRoot(0.f);
    m_startYaw = yawOf(m_start.rotation);
}

Transform RootMotionExtractor::sampleRoot(f32 time) const noexcept {
    if (m_track == nullptr) {
        return m_rest;
    }
    return sampleBone(*m_track, time, m_rest, m_clip->rotationSampling());
}

RootMotionDelta RootMotionExtractor::delta(f32 from, f32 to) const noexcept {
    if (m_track == nullptr || from == to) {
        return {};
    }
    const RootMotionSettings& s = m_clip->rootMotion();
    const Transform a = sampleRoot(from);
    const Transform b = sampleRoot(to);
    const f32 ya = s.extractYaw ? yawOf(a.rotation) : 0.f;
    const f32 yb = s.extractYaw ? yawOf(b.rotation) : 0.f;
    Vec3 d = b.translation - a.translation;
    if (!s.extractTranslationXZ) {
        d.x = 0.f;
        d.z = 0.f;
    }
    if (!s.extractTranslationY) {
        d.y = 0.f;
    }
    RootMotionDelta out;
    out.translation = rotate(yawQuat(-ya), d);
    out.rotation = yawQuat(wrapAngle(yb - ya));
    return out;
}

RootMotionDelta RootMotionExtractor::delta(const PlayheadStep& step) const noexcept {
    RootMotionDelta total;
    for (const TimeSegment& seg : step.segments()) {
        total = compose(total, delta(static_cast<f32>(seg.from), static_cast<f32>(seg.to)));
    }
    return total;
}

RootMotionDelta RootMotionExtractor::cycleDelta() const noexcept {
    return m_clip != nullptr ? delta(0.f, m_clip->duration()) : RootMotionDelta{};
}

void RootMotionExtractor::makeInPlace(f32 time, Pose& pose) const noexcept {
    if (m_track == nullptr || m_bone >= pose.boneCount()) {
        return;
    }
    const RootMotionSettings& s = m_clip->rootMotion();
    Vec3& t = pose.translations()[m_bone];
    Quat& r = pose.rotations()[m_bone];
    if (s.extractYaw) {
        const f32 yaw = yawOf(sampleRoot(time).rotation);
        const Quat undo = yawQuat(wrapAngle(m_startYaw - yaw));
        r = normalize(undo * r);
        // 이동도 같은 회전으로 되돌린다 (시작 위치 기준)
        t = m_start.translation + rotate(undo, t - m_start.translation);
    }
    if (s.extractTranslationXZ) {
        t.x = m_start.translation.x;
        t.z = m_start.translation.z;
    }
    if (s.extractTranslationY) {
        t.y = m_start.translation.y;
    }
    (void)time;
}

} // namespace kinetoryta
