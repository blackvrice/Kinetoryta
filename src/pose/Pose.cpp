#include <kinetoryta/pose/Pose.hpp>

#include <algorithm>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

void Pose::resize(u32 n) {
    m_translations.resize(n, Vec3{});
    m_rotations.resize(n, Quat{});
    m_scales.resize(n, Vec3{1.f, 1.f, 1.f});
}

void Pose::setRest(const Skeleton& s) {
    resize(s.boneCount());
    const auto rest = s.restPose();
    for (u32 i = 0; i < s.boneCount(); ++i) {
        setLocal(i, rest[i]);
    }
}

void Pose::setIdentity() noexcept {
    std::fill(m_translations.begin(), m_translations.end(), Vec3{});
    std::fill(m_rotations.begin(), m_rotations.end(), Quat{});
    std::fill(m_scales.begin(), m_scales.end(), Vec3{1.f, 1.f, 1.f});
}

void Pose::copyFrom(const Pose& o) {
    m_translations.assign(o.m_translations.begin(), o.m_translations.end());
    m_rotations.assign(o.m_rotations.begin(), o.m_rotations.end());
    m_scales.assign(o.m_scales.begin(), o.m_scales.end());
}

BoneMask BoneMask::fromBranch(const Skeleton& s, BoneIndex bone, f32 weight) {
    BoneMask m(s.boneCount(), 0.f);
    m.setBranch(s, bone, weight);
    return m;
}

BoneMask BoneMask::fromBranch(const Skeleton& s, std::string_view bone, f32 weight) {
    const auto b = s.findBone(bone);
    BoneMask m(s.boneCount(), 0.f);
    if (b) {
        m.setBranch(s, *b, weight);
    }
    return m;
}

BoneMask BoneMask::fromDepth(const Skeleton& s, u32 maxDepth) {
    BoneMask m(s.boneCount(), 0.f);
    for (u32 i = 0; i < s.boneCount(); ++i) {
        m.m_weights[i] = s.depth(i) <= maxDepth ? 1.f : 0.f;
    }
    return m;
}

void BoneMask::setBranch(const Skeleton& s, BoneIndex bone, f32 weight) {
    if (m_weights.size() != s.boneCount()) {
        m_weights.resize(s.boneCount(), 0.f);
    }
    if (bone >= s.boneCount()) {
        return;
    }
    // 위상 순서 (깊이 우선) 이므로 자손은 bone 뒤에 이어서 나온다 — 깊이로 범위를 찾는다
    const u32 d = s.depth(bone);
    m_weights[bone] = weight;
    for (u32 i = bone + 1; i < s.boneCount() && s.depth(i) > d; ++i) {
        m_weights[i] = weight;
    }
}

BoneMask BoneMask::inverted() const {
    BoneMask m = *this;
    for (f32& w : m.m_weights) {
        w = 1.f - w;
    }
    return m;
}

void computeModelMatrices(const Skeleton& s, const Pose& pose, std::span<Mat4> out) noexcept {
    const u32 n = std::min<u32>({s.boneCount(), pose.boneCount(), static_cast<u32>(out.size())});
    const auto parents = s.parents();
    const auto t = pose.translations();
    const auto r = pose.rotations();
    const auto sc = pose.scales();
    for (u32 i = 0; i < n; ++i) {
        const Mat4 local = composeTrs(t[i], r[i], sc[i]);
        out[i] = parents[i] == kNoParent ? local : out[parents[i]] * local;
    }
}

void computeModelTransforms(const Skeleton& s, const Pose& pose, std::span<Transform> out) noexcept {
    const u32 n = std::min<u32>({s.boneCount(), pose.boneCount(), static_cast<u32>(out.size())});
    const auto parents = s.parents();
    for (u32 i = 0; i < n; ++i) {
        const Transform local = pose.local(i);
        out[i] = parents[i] == kNoParent ? local : combine(out[parents[i]], local);
    }
}

Transform modelTransformOf(const Skeleton& s, const Pose& pose, BoneIndex bone) noexcept {
    Transform t = pose.local(bone);
    for (BoneIndex p = s.parent(bone); p != kNoParent; p = s.parent(p)) {
        t = combine(pose.local(p), t);
    }
    return t;
}

void modelToLocal(const Skeleton& s, std::span<const Transform> model, Pose& out) noexcept {
    const u32 n = std::min<u32>({s.boneCount(), out.boneCount(), static_cast<u32>(model.size())});
    for (u32 i = 0; i < n; ++i) {
        const BoneIndex p = s.parent(i);
        out.setLocal(i, p == kNoParent ? model[i] : relative(model[p], model[i]));
    }
}

Transform socketTransform(const Skeleton& s, std::span<const Transform> model, const Socket& socket) noexcept {
    if (socket.bone >= s.boneCount() || socket.bone >= model.size()) {
        return {};
    }
    return combine(model[socket.bone], socket.offset);
}

} // namespace kinetoryta
