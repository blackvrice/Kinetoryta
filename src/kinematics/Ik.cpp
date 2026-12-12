#include <kinetoryta/kinematics/Ik.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

Result<IkChain> makeIkChain(const Skeleton& s, BoneIndex root, BoneIndex tip) {
    if (root >= s.boneCount() || tip >= s.boneCount()) {
        return makeError(ErrorCode::InvalidArgument, "IK chain bone out of range");
    }
    if (!s.isAncestorOf(root, tip)) {
        return makeError(ErrorCode::InvalidArgument, "IK chain root is not an ancestor of the tip");
    }
    IkChain c;
    for (BoneIndex b = tip; b != kNoParent; b = s.parent(b)) {
        c.bones.push_back(b);
        if (b == root) {
            break;
        }
    }
    std::reverse(c.bones.begin(), c.bones.end());
    if (c.bones.size() < 2) {
        return makeError(ErrorCode::InvalidArgument, "IK chain needs at least two bones");
    }
    return c;
}

Result<IkChain> makeIkChain(const Skeleton& s, std::string_view root, std::string_view tip) {
    const auto r = s.findBone(root);
    const auto t = s.findBone(tip);
    if (!r || !t) {
        return makeError(ErrorCode::NotFound, "IK chain bone name not found");
    }
    return makeIkChain(s, *r, *t);
}

Quat applyJointLimit(const JointLimit& limit, Quat local, Quat rest) noexcept {
    if (limit.type == JointLimitType::None) {
        return local;
    }
    const Vec3 axis = safeNormalize(limit.axis, {1, 0, 0});
    Quat rel = normalize(inverse(rest) * local);
    Quat swing, twist;
    swingTwist(rel, axis, swing, twist);
    // 비틀림 각 (axis 둘레, 부호 포함)
    f32 twistAngle = 2.f * std::atan2(dot(Vec3{twist.x, twist.y, twist.z}, axis), twist.w);
    twistAngle = wrapAngle(twistAngle);
    twistAngle = std::clamp(twistAngle, limit.minAngle, limit.maxAngle);
    if (limit.type == JointLimitType::Hinge) {
        rel = fromAxisAngle(axis, twistAngle); // 흔들림 제거
    } else {
        const AxisAngle sa = toAxisAngle(swing);
        const f32 swingAngle = std::min(sa.angle, limit.maxSwing);
        rel = fromAxisAngle(sa.axis, swingAngle) * fromAxisAngle(axis, twistAngle);
    }
    return normalize(rest * rel);
}

void chainModelTransforms(const Skeleton& s, const Pose& pose, const IkChain& chain, std::span<Transform> out) noexcept {
    if (chain.bones.empty() || out.size() < chain.bones.size()) {
        return;
    }
    const BoneIndex root = chain.bones[0];
    const BoneIndex parent = s.parent(root);
    const Transform base = parent == kNoParent ? Transform{} : modelTransformOf(s, pose, parent);
    out[0] = combine(base, pose.local(root));
    for (usize i = 1; i < chain.bones.size(); ++i) {
        out[i] = combine(out[i - 1], pose.local(chain.bones[i]));
    }
}

Transform endEffector(const Skeleton& s, const Pose& pose, const IkChain& chain) noexcept {
    std::array<Transform, 64> small{};
    std::vector<Transform> big;
    std::span<Transform> out = small;
    if (chain.size() > small.size()) {
        big.resize(chain.size());
        out = big;
    }
    chainModelTransforms(s, pose, chain, out);
    return chain.bones.empty() ? Transform{} : out[chain.size() - 1];
}

namespace {

// 작은 사슬은 스택 (재생 중 힙 할당 없음), 큰 사슬만 힙
template <class T, usize N>
struct SmallBuffer {
    std::array<T, N> small{};
    std::vector<T> big;
    std::span<T> data;
    explicit SmallBuffer(usize n, const T& init = T{}) {
        if (n > N) {
            big.assign(n, init);
            data = big;
        } else {
            std::fill_n(small.begin(), n, init);
            data = std::span<T>(small.data(), n);
        }
    }
};

Transform parentModel(const Skeleton& s, const Pose& pose, BoneIndex b) noexcept {
    const BoneIndex p = s.parent(b);
    return p == kNoParent ? Transform{} : modelTransformOf(s, pose, p);
}

// 모델 회전 → 로컬 회전 (부모 모델 회전 기준)
void setModelRotation(Pose& pose, BoneIndex b, Quat parentModelRot, Quat modelRot) noexcept {
    pose.rotations()[b] = normalize(inverse(parentModelRot) * modelRot);
}

f32 clampCos(f32 v) noexcept {
    return std::clamp(v, -1.f, 1.f);
}

// 가중치 적용: 원래 회전 저장본과 섞는다
struct RotationBackup {
    std::array<Quat, 64> small{};
    std::vector<Quat> big;
    std::span<Quat> data;
    void save(const Pose& p, std::span<const BoneIndex> bones) {
        if (bones.size() > small.size()) {
            big.resize(bones.size());
            data = big;
        } else {
            data = std::span<Quat>(small.data(), bones.size());
        }
        for (usize i = 0; i < bones.size(); ++i) {
            data[i] = p.rotations()[bones[i]];
        }
    }
    void blend(Pose& p, std::span<const BoneIndex> bones, f32 w) const {
        if (w >= 1.f) {
            return;
        }
        for (usize i = 0; i < bones.size(); ++i) {
            p.rotations()[bones[i]] = nlerp(data[i], p.rotations()[bones[i]], std::max(w, 0.f));
        }
    }
};

Vec3 limitTarget(const IkSettings& st, Vec3 t) noexcept {
    return st.targetLimit != nullptr ? st.targetLimit->clamp(t) : t;
}

void applyLimits(const Skeleton& s, Pose& pose, const IkChain& chain, const IkSettings& st, usize i) noexcept {
    if (i < st.limits.size()) {
        const BoneIndex b = chain.bones[i];
        pose.rotations()[b] = applyJointLimit(st.limits[i], pose.rotations()[b], s.restPose()[b].rotation);
    }
}

} // namespace

IkResult solveTwoBone(const Skeleton& s, Pose& pose, BoneIndex upper, BoneIndex mid, BoneIndex end, Vec3 target,
                      Vec3 pole, bool usePole, f32 weight, f32 tolerance) {
    IkResult res;
    if (upper >= s.boneCount() || mid >= s.boneCount() || end >= s.boneCount() || s.parent(mid) != upper ||
        s.parent(end) != mid || !isFinite(target)) {
        res.reachable = false;
        return res;
    }
    const std::array<BoneIndex, 2> bones{upper, mid};
    RotationBackup backup;
    backup.save(pose, bones);

    const Transform pm = parentModel(s, pose, upper);
    Transform ag = combine(pm, pose.local(upper));
    Transform bg = combine(ag, pose.local(mid));
    Transform cg = combine(bg, pose.local(end));
    const Vec3 a = ag.translation, b = bg.translation, c = cg.translation;
    const f32 lab = length(b - a);
    const f32 lcb = length(c - b);
    const f32 dist = length(target - a);
    constexpr f32 eps = 1e-5f;
    res.reachable = dist <= lab + lcb + tolerance && dist >= std::abs(lab - lcb) - tolerance;
    const f32 lat = std::clamp(dist, std::abs(lab - lcb) + eps, lab + lcb - eps);

    const Vec3 ca = safeNormalize(c - a, {0, -1, 0});
    const Vec3 ba = safeNormalize(b - a, {0, -1, 0});
    const Vec3 ab = safeNormalize(a - b, {0, 1, 0});
    const Vec3 cb = safeNormalize(c - b, {0, -1, 0});
    const Vec3 ta = safeNormalize(target - a, ca);

    const f32 acab0 = std::acos(clampCos(dot(ca, ba)));
    const f32 babc0 = std::acos(clampCos(dot(ab, cb)));
    const f32 acat0 = std::acos(clampCos(dot(ca, ta)));
    const f32 acab1 = std::acos(clampCos((lcb * lcb - lab * lab - lat * lat) / (-2.f * lab * lat)));
    const f32 babc1 = std::acos(clampCos((lat * lat - lab * lab - lcb * lcb) / (-2.f * lab * lcb)));

    // 굽힘 축: 현재 굽은 평면 (곧으면 극 벡터 · 대체 축)
    // 굽힘 축: 현재 굽은 평면의 법선. 팔이 곧으면 극 벡터 평면, 그것도 없으면 임의의 수직 축
    Vec3 axis0 = cross(ca, b - a);
    if (lengthSquared(axis0) < 1e-10f) {
        axis0 = usePole ? cross(ca, pole - a) : Vec3{};
        if (lengthSquared(axis0) < 1e-10f) {
            axis0 = anyPerpendicular(ca);
        }
    }
    axis0 = normalize(axis0);
    Vec3 axis1 = cross(ca, ta);
    axis1 = lengthSquared(axis1) < 1e-10f ? axis0 : normalize(axis1);

    const Quat r0 = fromAxisAngle(axis0, acab1 - acab0);
    const Quat r2 = fromAxisAngle(axis1, acat0);
    // 모델 공간에서: 윗뼈 = r2 * r0 * a, 가운데 = (윗뼈 회전 변화) 다음 r1
    const Quat aNew = normalize(r2 * r0 * ag.rotation);
    setModelRotation(pose, upper, pm.rotation, aNew);
    const Quat bModelBefore = normalize(aNew * pose.rotations()[mid]);
    // 가운데 관절의 굽힘: 모델 공간 축 axis0 를 r2*r0 로 옮긴 축 둘레
    const Vec3 axisMid = rotate(r2 * r0, axis0);
    const Quat bNew = normalize(fromAxisAngle(axisMid, babc1 - babc0) * bModelBefore);
    setModelRotation(pose, mid, aNew, bNew);

    if (usePole) {
        // 무릎이 극 벡터 쪽 평면에 오도록 a→목표 축 둘레로 돌린다
        ag = combine(pm, pose.local(upper));
        bg = combine(ag, pose.local(mid));
        const Vec3 axis = safeNormalize(target - a, ca);
        Vec3 kb = bg.translation - a;
        Vec3 kp = pole - a;
        kb = kb - axis * dot(kb, axis);
        kp = kp - axis * dot(kp, axis);
        if (lengthSquared(kb) > 1e-10f && lengthSquared(kp) > 1e-10f) {
            const Quat twist = fromToRotation(normalize(kb), normalize(kp));
            setModelRotation(pose, upper, pm.rotation, normalize(twist * ag.rotation));
        }
    }
    backup.blend(pose, bones, weight);
    ag = combine(pm, pose.local(upper));
    bg = combine(ag, pose.local(mid));
    cg = combine(bg, pose.local(end));
    res.error = length(cg.translation - target);
    res.converged = res.error <= tolerance;
    res.iterations = 1;
    return res;
}

IkResult solveCcd(const Skeleton& s, Pose& pose, const IkChain& chain, Vec3 target, const IkSettings& st) {
    IkResult res;
    const u32 n = chain.size();
    if (n < 2 || !isFinite(target)) {
        res.reachable = false;
        return res;
    }
    target = limitTarget(st, target);
    RotationBackup backup;
    backup.save(pose, chain.bones);
    SmallBuffer<Transform, 32> mBuf(n);
    const std::span<Transform> m = mBuf.data;
    chainModelTransforms(s, pose, chain, m);
    f32 reach = 0.f;
    for (u32 i = 1; i < n; ++i) {
        reach += length(m[i].translation - m[i - 1].translation);
    }
    res.reachable = length(target - m[0].translation) <= reach + st.tolerance;
    const Transform pm = parentModel(s, pose, chain.bones[0]);
    for (u32 it = 0; it < st.maxIterations; ++it) {
        res.iterations = it + 1;
        for (u32 j = n - 1; j-- > 0;) {
            chainModelTransforms(s, pose, chain, m);
            const Vec3 e = m[n - 1].translation - m[j].translation;
            const Vec3 t = target - m[j].translation;
            if (lengthSquared(e) < 1e-12f || lengthSquared(t) < 1e-12f) {
                continue;
            }
            const Quat dq = fromToRotation(normalize(e), normalize(t));
            const Quat parentRot = j == 0 ? pm.rotation : m[j - 1].rotation;
            setModelRotation(pose, chain.bones[j], parentRot, normalize(dq * m[j].rotation));
            applyLimits(s, pose, chain, st, j);
        }
        chainModelTransforms(s, pose, chain, m);
        res.error = length(m[n - 1].translation - target);
        if (res.error <= st.tolerance) {
            res.converged = true;
            break;
        }
    }
    backup.blend(pose, chain.bones, st.weight);
    return res;
}

IkResult solveFabrik(const Skeleton& s, Pose& pose, const IkChain& chain, Vec3 target, const IkSettings& st) {
    IkResult res;
    const u32 n = chain.size();
    if (n < 2 || !isFinite(target)) {
        res.reachable = false;
        return res;
    }
    target = limitTarget(st, target);
    RotationBackup backup;
    backup.save(pose, chain.bones);
    SmallBuffer<Transform, 32> mBuf(n);
    const std::span<Transform> m = mBuf.data;
    chainModelTransforms(s, pose, chain, m);
    SmallBuffer<Vec3, 32> pBuf(n);
    const std::span<Vec3> p = pBuf.data;
    SmallBuffer<f32, 32> lenBuf(n, 0.f);
    const std::span<f32> len = lenBuf.data;
    f32 reach = 0.f;
    for (u32 i = 0; i < n; ++i) {
        p[i] = m[i].translation;
        if (i > 0) {
            len[i] = length(p[i] - p[i - 1]);
            reach += len[i];
        }
    }
    const Vec3 root = p[0];
    const f32 dist = length(target - root);
    res.reachable = dist <= reach + st.tolerance;
    if (!res.reachable) {
        // 쭉 편다
        const Vec3 dir = safeNormalize(target - root, {0, 1, 0});
        for (u32 i = 1; i < n; ++i) {
            p[i] = p[i - 1] + dir * len[i];
        }
        res.iterations = 1;
    } else {
        for (u32 it = 0; it < st.maxIterations; ++it) {
            res.iterations = it + 1;
            // 뒤로
            p[n - 1] = target;
            for (u32 i = n - 1; i-- > 0;) {
                const Vec3 d = safeNormalize(p[i] - p[i + 1], {0, 1, 0});
                p[i] = p[i + 1] + d * len[i + 1];
            }
            // 앞으로
            p[0] = root;
            for (u32 i = 1; i < n; ++i) {
                const Vec3 d = safeNormalize(p[i] - p[i - 1], {0, 1, 0});
                p[i] = p[i - 1] + d * len[i];
            }
            if (length(p[n - 1] - target) <= st.tolerance) {
                break;
            }
        }
    }
    // 위치 → 회전: 각 관절의 (자식 방향) 을 새 방향으로
    const Transform pm = parentModel(s, pose, chain.bones[0]);
    for (u32 i = 0; i + 1 < n; ++i) {
        chainModelTransforms(s, pose, chain, m);
        const Vec3 oldDir = m[i + 1].translation - m[i].translation;
        const Vec3 newDir = p[i + 1] - m[i].translation;
        if (lengthSquared(oldDir) < 1e-12f || lengthSquared(newDir) < 1e-12f) {
            continue;
        }
        const Quat dq = fromToRotation(normalize(oldDir), normalize(newDir));
        const Quat parentRot = i == 0 ? pm.rotation : m[i - 1].rotation;
        setModelRotation(pose, chain.bones[i], parentRot, normalize(dq * m[i].rotation));
        applyLimits(s, pose, chain, st, i);
    }
    chainModelTransforms(s, pose, chain, m);
    res.error = length(m[n - 1].translation - target);
    res.converged = res.error <= st.tolerance;
    backup.blend(pose, chain.bones, st.weight);
    return res;
}

IkResult solveJacobian(const Skeleton& s, Pose& pose, const IkChain& chain, Vec3 target, const IkSettings& st,
                       JacobianMethod method) {
    IkResult res;
    const u32 n = chain.size();
    if (n < 2 || !isFinite(target)) {
        res.reachable = false;
        return res;
    }
    target = limitTarget(st, target);
    RotationBackup backup;
    backup.save(pose, chain.bones);
    SmallBuffer<Transform, 32> mBuf(n);
    const std::span<Transform> m = mBuf.data;
    chainModelTransforms(s, pose, chain, m);
    f32 reach = 0.f;
    for (u32 i = 1; i < n; ++i) {
        reach += length(m[i].translation - m[i - 1].translation);
    }
    res.reachable = length(target - m[0].translation) <= reach + st.tolerance;
    const u32 joints = n - 1; // 끝 뼈는 위치에 영향 없음
    SmallBuffer<Vec3, 96> colsBuf(usize{joints} * 3);
    const std::span<Vec3> cols = colsBuf.data;
    const Transform pm = parentModel(s, pose, chain.bones[0]);
    const Vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (u32 it = 0; it < st.maxIterations * 4; ++it) {
        res.iterations = it + 1;
        chainModelTransforms(s, pose, chain, m);
        const Vec3 e = m[n - 1].translation;
        const Vec3 err = target - e;
        res.error = length(err);
        if (res.error <= st.tolerance) {
            res.converged = true;
            break;
        }
        for (u32 j = 0; j < joints; ++j) {
            for (u32 k = 0; k < 3; ++k) {
                cols[j * 3 + k] = cross(axes[k], e - m[j].translation);
            }
        }
        // Δθ = Jᵀ y,  DLS: y = (J Jᵀ + λ² I)⁻¹ err,  전치: y = α err
        Vec3 y = err;
        if (method == JacobianMethod::DampedLeastSquares) {
            Mat3 jjt = Mat3::scale({st.damping * st.damping, st.damping * st.damping, st.damping * st.damping});
            for (const Vec3& c : cols) {
                jjt.columns[0] += c * c.x;
                jjt.columns[1] += c * c.y;
                jjt.columns[2] += c * c.z;
            }
            const auto inv = inverse(jjt);
            if (!inv) {
                break;
            }
            y = *inv * err;
        } else {
            // 최적 보폭 α = <err, J Jᵀ err> / |J Jᵀ err|²
            Vec3 jjte{};
            for (const Vec3& c : cols) {
                jjte += c * dot(c, err);
            }
            const f32 d = dot(jjte, jjte);
            y = d > 1e-12f ? err * (dot(err, jjte) / d) : err;
        }
        for (u32 j = 0; j < joints; ++j) {
            const Vec3 w{dot(cols[j * 3 + 0], y), dot(cols[j * 3 + 1], y), dot(cols[j * 3 + 2], y)};
            const f32 angle = length(w);
            if (angle < 1e-9f) {
                continue;
            }
            const Quat dq = fromAxisAngle(w * (1.f / angle), std::min(angle, 0.5f));
            // 모델 회전에 dq 를 앞에서 곱한다 → 로컬로 변환 (부모의 최신 모델 회전 기준)
            chainModelTransforms(s, pose, chain, m);
            const Quat pr = j == 0 ? pm.rotation : m[j - 1].rotation;
            setModelRotation(pose, chain.bones[j], pr, normalize(dq * m[j].rotation));
            applyLimits(s, pose, chain, st, j);
        }
    }
    chainModelTransforms(s, pose, chain, m);
    res.error = length(m[n - 1].translation - target);
    res.converged = res.error <= st.tolerance;
    backup.blend(pose, chain.bones, st.weight);
    return res;
}

void alignEndRotation(const Skeleton& s, Pose& pose, BoneIndex bone, Quat target, f32 weight) noexcept {
    if (bone >= s.boneCount()) {
        return;
    }
    const Transform pm = parentModel(s, pose, bone);
    const Quat local = normalize(inverse(pm.rotation) * target);
    pose.rotations()[bone] = nlerp(pose.rotations()[bone], local, clamp01(weight));
}

IkResult solveIk(IkAlgorithm a, const Skeleton& s, Pose& pose, const IkChain& chain, Vec3 target, const IkSettings& st) {
    switch (a) {
    case IkAlgorithm::Ccd:
        return solveCcd(s, pose, chain, target, st);
    case IkAlgorithm::Fabrik:
        return solveFabrik(s, pose, chain, target, st);
    case IkAlgorithm::JacobianTranspose:
        return solveJacobian(s, pose, chain, target, st, JacobianMethod::Transpose);
    case IkAlgorithm::JacobianDls:
        return solveJacobian(s, pose, chain, target, st, JacobianMethod::DampedLeastSquares);
    }
    return {};
}

MultiChainResult solveMultiChain(const Skeleton& s, Pose& pose, std::span<IkTask> tasks, u32 rounds,
                                 const IkSettings& base) {
    MultiChainResult r;
    std::vector<u32> order(tasks.size());
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(), [&](u32 a, u32 b) { return tasks[a].priority < tasks[b].priority; });
    for (u32 round = 0; round < std::max(rounds, 1u); ++round) {
        r.rounds = round + 1;
        r.converged = 0;
        for (u32 i : order) {
            const IkTask& t = tasks[i];
            if (t.chain == nullptr) {
                continue;
            }
            IkSettings st = base;
            st.weight = t.weight;
            st.limits = t.limits;
            st.maxIterations = std::max(1u, base.maxIterations / std::max(rounds, 1u));
            const IkResult res = solveIk(t.algorithm, s, pose, *t.chain, t.target, st);
            r.converged += res.converged ? 1u : 0u;
        }
        if (r.converged == tasks.size()) {
            break;
        }
    }
    return r;
}

} // namespace kinetoryta
