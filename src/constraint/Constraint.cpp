#include <kinetoryta/constraint/Constraint.hpp>

#include <algorithm>
#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

const char* constraintTypeName(ConstraintType t) noexcept {
    switch (t) {
    case ConstraintType::LookAt: return "LookAt";
    case ConstraintType::Aim: return "Aim";
    case ConstraintType::Parent: return "Parent";
    case ConstraintType::Position: return "Position";
    case ConstraintType::Rotation: return "Rotation";
    case ConstraintType::Scale: return "Scale";
    case ConstraintType::Distance: return "Distance";
    case ConstraintType::JointLimit: return "JointLimit";
    case ConstraintType::CopyTransform: return "CopyTransform";
    case ConstraintType::CopyRotation: return "CopyRotation";
    case ConstraintType::CopyPosition: return "CopyPosition";
    }
    return "?";
}

u32 ConstraintStack::add(ConstraintDef def) {
    m_defs.push_back(std::move(def));
    m_compiled = false;
    return static_cast<u32>(m_defs.size() - 1);
}

Status ConstraintStack::compile(const Skeleton& s) {
    m_order.clear();
    m_compiled = false;
    const u32 n = static_cast<u32>(m_defs.size());
    for (u32 i = 0; i < n; ++i) {
        const ConstraintDef& c = m_defs[i];
        if (c.bone >= s.boneCount()) {
            return makeError(ErrorCode::ValidationFailed, "constraint bone out of range", constraintTypeName(c.type));
        }
        if (!std::isfinite(c.weight)) {
            return makeError(ErrorCode::ValidationFailed, "constraint weight not finite");
        }
        if (c.type != ConstraintType::JointLimit && c.targets.empty()) {
            return makeError(ErrorCode::ValidationFailed, "constraint has no target", constraintTypeName(c.type));
        }
        for (const ConstraintTarget& t : c.targets) {
            if (t.bone == kInvalidIndex) {
                continue;
            }
            if (t.bone >= s.boneCount()) {
                return makeError(ErrorCode::ValidationFailed, "constraint target bone out of range");
            }
            if (s.isAncestorOf(c.bone, t.bone)) {
                return makeError(ErrorCode::ValidationFailed,
                                 "constraint target is the constrained bone or its descendant (cycle)",
                                 std::string(s.boneName(t.bone)));
            }
        }
    }
    // 의존: j → i (j 를 먼저) 이면 i 의 대상이 j 의 뼈 또는 그 자손
    std::vector<std::vector<u32>> before(n);
    std::vector<u32> indeg(n, 0);
    for (u32 i = 0; i < n; ++i) {
        for (u32 j = 0; j < n; ++j) {
            if (i == j) {
                continue;
            }
            bool dep = false;
            for (const ConstraintTarget& t : m_defs[i].targets) {
                dep = dep || (t.bone != kInvalidIndex && s.isAncestorOf(m_defs[j].bone, t.bone));
            }
            // 조상 뼈의 제약이 먼저 (뒤에 조상이 움직이면 자손 제약의 결과가 깨진다)
            dep = dep || (m_defs[j].bone != m_defs[i].bone && s.isAncestorOf(m_defs[j].bone, m_defs[i].bone));
            // 같은 뼈를 두 제약이 움직이면 추가 순서
            dep = dep || (m_defs[j].bone == m_defs[i].bone && j < i);
            if (dep) {
                before[j].push_back(i);
                ++indeg[i];
            }
        }
    }
    // Kahn (안정 — 작은 번호 먼저)
    std::vector<u32> ready;
    for (u32 i = 0; i < n; ++i) {
        if (indeg[i] == 0) {
            ready.push_back(i);
        }
    }
    while (!ready.empty()) {
        const auto it = std::min_element(ready.begin(), ready.end());
        const u32 v = *it;
        ready.erase(it);
        m_order.push_back(v);
        for (u32 w : before[v]) {
            if (--indeg[w] == 0) {
                ready.push_back(w);
            }
        }
    }
    if (m_order.size() != n) {
        m_order.clear();
        return makeError(ErrorCode::ValidationFailed, "constraints form a dependency cycle");
    }
    m_compiled = true;
    return ok();
}

namespace {

// 대상들의 가중 평균 모델 변환
bool blendTargets(const ConstraintDef& c, std::span<const Transform> model, Transform& out) noexcept {
    f32 total = 0.f;
    Vec3 t{}, sc{};
    Quat r{0, 0, 0, 0};
    Quat ref{};
    bool first = true;
    for (const ConstraintTarget& tg : c.targets) {
        if (!(tg.weight > 0.f)) {
            continue;
        }
        const Transform x = tg.bone == kInvalidIndex ? tg.fixed : model[tg.bone];
        if (first) {
            ref = x.rotation;
            first = false;
        }
        t += x.translation * tg.weight;
        sc += x.scale * tg.weight;
        r = add(r, alignHemisphere(ref, x.rotation) * tg.weight);
        total += tg.weight;
    }
    if (total <= 0.f) {
        return false;
    }
    out.translation = t * (1.f / total);
    out.scale = sc * (1.f / total);
    out.rotation = normalize(r);
    return true;
}

// 제약된 뼈의 새 모델 변환을 로컬로 쓰고 자손의 모델 변환을 갱신한다
void commit(const Skeleton& s, Pose& pose, std::span<Transform> model, BoneIndex bone, const Transform& desired,
            f32 w) noexcept {
    const Transform cur = model[bone];
    const Transform blended = w >= 1.f ? desired : lerp(cur, desired, std::max(w, 0.f));
    const BoneIndex p = s.parent(bone);
    const Transform parent = p == kNoParent ? Transform{} : model[p];
    pose.setLocal(bone, relative(parent, blended));
    model[bone] = combine(parent, pose.local(bone));
    // 자손: 위상 순서라 bone 뒤에 있다
    for (u32 i = bone + 1; i < s.boneCount(); ++i) {
        if (s.isAncestorOf(bone, i)) {
            model[i] = combine(model[s.parent(i)], pose.local(i));
        }
    }
}

Quat aimRotation(Quat current, Vec3 aimLocal, Vec3 from, Vec3 to) noexcept {
    const Vec3 aimWorld = rotate(current, safeNormalize(aimLocal, {0, 0, -1}));
    const Vec3 dir = to - from;
    if (lengthSquared(dir) < 1e-12f) {
        return current;
    }
    return normalize(fromToRotation(aimWorld, normalize(dir)) * current);
}

} // namespace

void applyConstraint(const Skeleton& s, const ConstraintDef& c, Pose& pose, std::span<Transform> model,
                     f32 weightScale) noexcept {
    const f32 w = c.weight * weightScale;
    if (c.bone >= s.boneCount() || w <= 0.f) {
        return;
    }
    const Transform cur = model[c.bone];
    Transform desired = cur;
    if (c.type == ConstraintType::JointLimit) {
        const Quat lim = applyJointLimit(c.limit, pose.rotations()[c.bone], s.restPose()[c.bone].rotation);
        pose.rotations()[c.bone] = nlerp(pose.rotations()[c.bone], lim, std::min(w, 1.f));
        const BoneIndex p = s.parent(c.bone);
        model[c.bone] = combine(p == kNoParent ? Transform{} : model[p], pose.local(c.bone));
        commit(s, pose, model, c.bone, model[c.bone], 1.f);
        return;
    }
    Transform tgt;
    if (!blendTargets(c, model, tgt)) {
        return;
    }
    const Vec3 mask = c.axisMask;
    switch (c.type) {
    case ConstraintType::Aim:
        desired.rotation = aimRotation(cur.rotation, c.aimAxis, cur.translation, tgt.translation);
        break;
    case ConstraintType::LookAt: {
        const Vec3 fwd = safeNormalize(tgt.translation - cur.translation, rotate(cur.rotation, c.aimAxis));
        // 뼈 로컬 (aim, up) 기저를 모델 (fwd, worldUp 직교화) 로 보내는 회전
        const Vec3 aimL = safeNormalize(c.aimAxis, {0, 0, -1});
        const Vec3 upL0 = safeNormalize(c.upAxis, {0, 1, 0});
        const Vec3 rightL = safeNormalize(cross(aimL, upL0), anyPerpendicular(aimL));
        const Vec3 upL = cross(rightL, aimL);
        Vec3 rightW = cross(fwd, c.worldUp);
        if (lengthSquared(rightW) < 1e-10f) {
            rightW = rotate(cur.rotation, rightL); // 위와 평행: 현재 오른쪽 유지
        }
        rightW = normalize(rightW);
        const Vec3 upW = cross(rightW, fwd);
        const Mat3 local = Mat3::fromColumns(rightL, upL, aimL);
        const Mat3 world = Mat3::fromColumns(rightW, upW, fwd);
        desired.rotation = toQuat(world * transpose(local));
        break;
    }
    case ConstraintType::Parent:
        desired = combine(tgt, c.offset);
        break;
    case ConstraintType::Position:
        desired.translation = transformPoint(tgt, c.offset.translation);
        break;
    case ConstraintType::Rotation:
        desired.rotation = normalize(tgt.rotation * c.offset.rotation);
        break;
    case ConstraintType::Scale:
        desired.scale = tgt.scale;
        break;
    case ConstraintType::Distance: {
        const Vec3 d = cur.translation - tgt.translation;
        const f32 len = length(d);
        const f32 clamped = std::clamp(len, c.minDistance, c.maxDistance);
        if (len > 1e-8f && clamped != len) {
            desired.translation = tgt.translation + d * (clamped / len);
        } else if (len <= 1e-8f && c.minDistance > 0.f) {
            desired.translation = tgt.translation + Vec3{0, c.minDistance, 0};
        }
        break;
    }
    case ConstraintType::CopyTransform:
        desired.translation = cur.translation + mul(tgt.translation - cur.translation, mask);
        desired.rotation = tgt.rotation;
        desired.scale = cur.scale + mul(tgt.scale - cur.scale, mask);
        break;
    case ConstraintType::CopyRotation: {
        // 축 마스크: 오일러 성분별
        const Vec3 ce = toEuler(cur.rotation);
        const Vec3 te = toEuler(tgt.rotation);
        desired.rotation = fromEuler(ce + mul(te - ce, mask));
        break;
    }
    case ConstraintType::CopyPosition:
        desired.translation = cur.translation + mul(tgt.translation - cur.translation, mask);
        break;
    case ConstraintType::JointLimit:
        break;
    }
    commit(s, pose, model, c.bone, desired, w);
}

void ConstraintStack::evaluate(const Skeleton& s, Pose& pose, Scratch& scratch, f32 weightScale) const {
    if (!m_compiled || weightScale <= 0.f) {
        return;
    }
    scratch.model.resize(s.boneCount());
    computeModelTransforms(s, pose, scratch.model);
    for (u32 i : m_order) {
        applyConstraint(s, m_defs[i], pose, scratch.model, weightScale);
    }
}

} // namespace kinetoryta
