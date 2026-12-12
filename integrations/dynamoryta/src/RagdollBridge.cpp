#include <kinetoryta_integration/dynamoryta/RagdollBridge.hpp>

#include <algorithm>
#include <cmath>

#include <kinetoryta/blend/Blend.hpp>

namespace kinetoryta::integration::dynamoryta {

::dynamoryta::Transform3 toTransform3(const Transform& t, bool* scaleDropped) noexcept {
    if (scaleDropped != nullptr) {
        constexpr f32 eps = 1e-4f;
        *scaleDropped = std::abs(t.scale.x - 1.f) > eps || std::abs(t.scale.y - 1.f) > eps || std::abs(t.scale.z - 1.f) > eps;
    }
    return ::dynamoryta::Transform3{t.translation, normalize(t.rotation)};
}

Transform fromTransform3(const ::dynamoryta::Transform3& t) noexcept {
    return Transform{t.position, t.rotation, {1.f, 1.f, 1.f}};
}

f32 RagdollDefinition::totalMass() const noexcept {
    f32 m = 0.f;
    for (const RagdollBody& b : bodies) {
        m += b.mass.mass;
    }
    return m;
}

Result<RagdollDefinition> buildRagdoll(const Skeleton& s, const RagdollSettings& st) {
    if (!(st.radiusRatio > 0.f) || !(st.density > 0.f) || !(st.minRadius > 0.f)) {
        return makeError(ErrorCode::InvalidArgument, "radiusRatio, minRadius and density must be positive", "buildRagdoll");
    }
    std::vector<BoneIndex> bones;
    if (st.bones.empty()) {
        for (BoneIndex i = 0; i < s.boneCount(); ++i) {
            if (s.parent(i) != kNoParent && !s.children(i).empty()) {
                bones.push_back(i);
            }
        }
    } else {
        for (const std::string& n : st.bones) {
            auto b = s.findBone(n);
            if (!b) {
                return makeError(ErrorCode::NotFound, "ragdoll bone '" + n + "' is not in the skeleton", "buildRagdoll");
            }
            bones.push_back(*b);
        }
        std::sort(bones.begin(), bones.end()); // 부모가 앞 (골격은 위상 순서)
        bones.erase(std::unique(bones.begin(), bones.end()), bones.end());
    }
    RagdollDefinition r;
    r.bodyOfBone.assign(s.boneCount(), -1);
    for (BoneIndex b : bones) {
        // 뼈 방향 = 자식들의 rest 이동 평균 (자식이 없으면 부모 방향으로 짧게)
        Vec3 dir{};
        for (BoneIndex c : s.children(b)) {
            dir += s.restPose()[c].translation;
        }
        if (!s.children(b).empty()) {
            dir = dir * (1.f / static_cast<f32>(s.children(b).size()));
        } else {
            dir = s.restPose()[b].translation * 0.5f;
        }
        const f32 len = length(dir);
        if (!(len > 1e-5f)) {
            return makeError(ErrorCode::ValidationFailed, "bone '" + std::string(s.boneName(b)) + "' has zero length",
                             "buildRagdoll");
        }
        const f32 radius = std::max(st.minRadius, len * st.radiusRatio);
        const f32 halfHeight = std::max(0.f, len * 0.5f - radius);
        RagdollBody body;
        body.bone = b;
        body.shape = ::dynamoryta::CapsuleShape(halfHeight, radius);
        if (!body.shape) {
            return makeError(ErrorCode::ValidationFailed, "Dynamoryta rejected the capsule for bone '" +
                                                              std::string(s.boneName(b)) + "'", "buildRagdoll");
        }
        body.mass = body.shape->massProperties(st.density);
        body.bodyFromBone = Transform{dir * 0.5f, fromToRotation({0, 1, 0}, dir * (1.f / len)), {1.f, 1.f, 1.f}};
        for (BoneIndex p = s.parent(b); p != kNoParent; p = s.parent(p)) {
            if (r.bodyOfBone[p] >= 0) {
                body.parentBody = static_cast<BoneIndex>(r.bodyOfBone[p]);
                break;
            }
        }
        r.bodyOfBone[b] = static_cast<i32>(r.bodies.size());
        r.bodies.push_back(std::move(body));
    }
    if (r.bodies.empty()) {
        return makeError(ErrorCode::ValidationFailed, "no ragdoll bodies", "buildRagdoll");
    }
    return r;
}

void poseToBodies(const RagdollDefinition& r, const Skeleton& s, const Pose& pose, const Transform& worldFromModel,
                  std::span<::dynamoryta::Transform3> out, std::vector<Transform>& model) {
    model.resize(s.boneCount());
    computeModelTransforms(s, pose, model);
    const usize n = std::min(out.size(), r.bodies.size());
    for (usize i = 0; i < n; ++i) {
        const RagdollBody& b = r.bodies[i];
        out[i] = toTransform3(combine(combine(worldFromModel, model[b.bone]), b.bodyFromBone));
    }
}

void bodiesToPose(const RagdollDefinition& r, const Skeleton& s, std::span<const ::dynamoryta::Transform3> bodies,
                  const Transform& worldFromModel, Pose& inOut, std::vector<Transform>& model) {
    model.resize(s.boneCount());
    const Transform modelFromWorld = inverse(worldFromModel);
    for (BoneIndex i = 0; i < s.boneCount(); ++i) {
        const Transform local{inOut.translations()[i], inOut.rotations()[i], inOut.scales()[i]};
        const BoneIndex p = s.parent(i);
        const Transform animated = p == kNoParent ? local : combine(model[p], local);
        const i32 bi = r.bodyOfBone[i];
        if (bi < 0 || static_cast<usize>(bi) >= bodies.size()) {
            model[i] = animated;
            continue;
        }
        const RagdollBody& b = r.bodies[static_cast<usize>(bi)];
        const Transform boneWorld = combine(fromTransform3(bodies[static_cast<usize>(bi)]), inverse(b.bodyFromBone));
        Transform m = combine(modelFromWorld, boneWorld);
        m.scale = animated.scale;
        if (b.parentBody != kInvalidIndex && p != kNoParent) {
            m.translation = animated.translation; // 사슬 안: 뼈 길이 유지, 회전만 물리에서
        }
        model[i] = m;
    }
    modelToLocal(s, model, inOut);
}

void PhysicsBlendController::update(f32 dt) noexcept {
    if (m_weight < m_target) {
        m_weight = std::min(m_target, m_weight + m_rate * dt);
    } else if (m_weight > m_target) {
        m_weight = std::max(m_target, m_weight - m_rate * dt);
    }
}

void PhysicsBlendController::blend(const Pose& animated, const Pose& physics, Pose& out, const BoneMask* mask) const {
    if (mask != nullptr) {
        blendPosesMasked(animated, physics, m_weight, *mask, out);
    } else {
        blendPoses(animated, physics, m_weight, out);
    }
}

} // namespace kinetoryta::integration::dynamoryta
