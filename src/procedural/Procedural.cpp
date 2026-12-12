#include <kinetoryta/procedural/Procedural.hpp>

#include <algorithm>
#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

u64 Random::next() noexcept {
    u64 z = (m_state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

f32 Random::uniform() noexcept {
    return static_cast<f32>(next() >> 40) * (1.f / 16777216.f);
}

namespace {

f32 hashToUnit(i32 x, u32 seed) noexcept {
    u32 h = static_cast<u32>(x) * 0x27d4eb2du ^ (seed * 0x165667b1u);
    h ^= h >> 15;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return static_cast<f32>(h & 0xFFFFFFu) / 8388607.5f - 1.f;
}

} // namespace

f32 valueNoise1D(f32 x, u32 seed) noexcept {
    const f32 fl = std::floor(x);
    const i32 i = static_cast<i32>(fl);
    const f32 f = x - fl;
    const f32 u = f * f * (3.f - 2.f * f);
    return lerpf(hashToUnit(i, seed), hashToUnit(i + 1, seed), u);
}

f32 fractalNoise1D(f32 x, u32 seed, u32 octaves, f32 lacunarity, f32 gain) noexcept {
    f32 sum = 0.f, amp = 1.f, norm = 0.f, freq = 1.f;
    for (u32 o = 0; o < std::max(octaves, 1u); ++o) {
        sum += valueNoise1D(x * freq, seed + o * 1013u) * amp;
        norm += amp;
        amp *= gain;
        freq *= lacunarity;
    }
    return sum / norm;
}

Vec3 noise3(f32 t, u32 seed, f32 frequency) noexcept {
    return {fractalNoise1D(t * frequency, seed), fractalNoise1D(t * frequency, seed + 7919u),
            fractalNoise1D(t * frequency, seed + 15485u)};
}

f32 SineWave::evaluate(f32 t) const noexcept {
    return offset + amplitude * std::sin(kTwoPi * frequency * t + phase);
}

f32 DampedOscillation::evaluate(f32 t) const noexcept {
    if (t < 0.f) {
        return 0.f;
    }
    return amplitude * std::exp(-decay * t) * std::sin(kTwoPi * frequency * t);
}

SpringDamper SpringDamper::critical(f32 hz) noexcept {
    const f32 w = kTwoPi * std::max(hz, 1e-3f);
    return {w * w, 2.f * w};
}

namespace {
constexpr f32 kMaxSubstep = 1.f / 120.f;
}

void stepSpring(const SpringDamper& p, Vec3& x, Vec3& v, Vec3 target, f32 dt) noexcept {
    if (!(dt > 0.f)) {
        return;
    }
    const u32 steps = std::min(64u, static_cast<u32>(std::ceil(dt / kMaxSubstep)));
    const f32 h = dt / static_cast<f32>(steps);
    for (u32 i = 0; i < steps; ++i) {
        const Vec3 a = (target - x) * p.stiffness - v * p.damping;
        v += a * h;
        x += v * h;
    }
}

void stepSpring(const SpringDamper& p, f32& x, f32& v, f32 target, f32 dt) noexcept {
    if (!(dt > 0.f)) {
        return;
    }
    const u32 steps = std::min(64u, static_cast<u32>(std::ceil(dt / kMaxSubstep)));
    const f32 h = dt / static_cast<f32>(steps);
    for (u32 i = 0; i < steps; ++i) {
        const f32 a = (target - x) * p.stiffness - v * p.damping;
        v += a * h;
        x += v * h;
    }
}

// ---- SecondaryMotion ------------------------------------------------------------------------------------------
Status SecondaryMotion::initialize(const Skeleton& s, const IkChain& chain, const SecondaryMotionSettings& settings) {
    if (chain.size() < 2) {
        return makeError(ErrorCode::InvalidArgument, "secondary motion chain needs at least two bones");
    }
    for (BoneIndex b : chain.bones) {
        if (b >= s.boneCount()) {
            return makeError(ErrorCode::InvalidArgument, "secondary motion bone out of range");
        }
    }
    m_chain = chain;
    m_settings = settings;
    m_pos.assign(chain.size(), Vec3{});
    m_vel.assign(chain.size(), Vec3{});
    m_initialized = true;
    m_hasState = false;
    return ok();
}

void SecondaryMotion::reset(const Skeleton& s, const Pose& pose) {
    if (!m_initialized) {
        return;
    }
    std::vector<Transform> m(m_chain.size());
    chainModelTransforms(s, pose, m_chain, m);
    for (usize i = 0; i < m.size(); ++i) {
        m_pos[i] = m[i].translation;
        m_vel[i] = {};
    }
    m_hasState = true;
}

void SecondaryMotion::update(const Skeleton& s, Pose& pose, f32 dt, const Transform& root) {
    if (!m_initialized) {
        return;
    }
    const u32 n = m_chain.size();
    std::vector<Transform> m(n);
    chainModelTransforms(s, pose, m_chain, m);
    if (!m_hasState) {
        for (u32 i = 0; i < n; ++i) {
            m_pos[i] = transformPoint(root, m[i].translation);
        }
        m_hasState = true;
    }
    // 입자 i (i ≥ 1) 는 뼈 i 의 위치 (= 뼈 i-1 의 끝). 목표 = 애니메이션 위치
    const Transform invRoot = inverse(root);
    m_pos[0] = transformPoint(root, m[0].translation);
    for (u32 i = 1; i < n; ++i) {
        const Vec3 animated = transformPoint(root, m[i].translation);
        const Vec3 g = m_settings.gravity * m_settings.gravityScale;
        Vec3 target = animated + g * (1.f / std::max(m_settings.spring.stiffness, 1e-3f));
        stepSpring(m_settings.spring, m_pos[i], m_vel[i], target, dt);
    }
    // 뼈를 입자 쪽으로 (뿌리부터, 길이 유지)
    const BoneIndex rootParent = s.parent(m_chain.bones[0]);
    for (u32 i = 0; i + 1 < n; ++i) {
        chainModelTransforms(s, pose, m_chain, m);
        const Vec3 animDir = m[i + 1].translation - m[i].translation;
        Vec3 simDir = transformPoint(invRoot, m_pos[i + 1]) - m[i].translation;
        if (lengthSquared(animDir) < 1e-12f || lengthSquared(simDir) < 1e-12f) {
            continue;
        }
        const Vec3 a = normalize(animDir);
        Vec3 b = normalize(simDir);
        const f32 ang = std::acos(std::clamp(dot(a, b), -1.f, 1.f));
        if (ang > m_settings.maxAngle) {
            const Vec3 axis = safeNormalize(cross(a, b), anyPerpendicular(a));
            b = rotate(fromAxisAngle(axis, m_settings.maxAngle), a);
        }
        const Quat dq = fromToRotation(a, b);
        const Quat parentRot = i == 0 ? (rootParent == kNoParent ? Quat{} : modelTransformOf(s, pose, rootParent).rotation)
                                      : m[i - 1].rotation;
        pose.rotations()[m_chain.bones[i]] = normalize(inverse(parentRot) * (dq * m[i].rotation));
        // 입자를 길이 제약에 맞춘다
        const f32 len = length(animDir);
        m_pos[i + 1] = transformPoint(root, m[i].translation + b * len);
    }
}

// ---- Follow · LookAt -----------------------------------------------------------------------------------------
Vec3 followSmooth(Vec3 v, Vec3 t, f32 tc, f32 dt) noexcept {
    if (tc <= 0.f) {
        return t;
    }
    return lerp(v, t, 1.f - std::exp(-dt / tc));
}

Quat followSmooth(Quat v, Quat t, f32 tc, f32 dt) noexcept {
    if (tc <= 0.f) {
        return t;
    }
    return nlerp(v, t, 1.f - std::exp(-dt / tc));
}

void LookAtController::update(const Skeleton& s, Pose& pose, Vec3 target, bool enabled, f32 dt) {
    const auto& bones = m_settings.bones;
    if (bones.empty()) {
        return;
    }
    for (BoneIndex b : bones) {
        if (b >= s.boneCount()) {
            return;
        }
    }
    m_weight = followSmooth(Vec3{m_weight, 0, 0}, Vec3{enabled ? 1.f : 0.f, 0, 0}, m_settings.timeConstant, dt).x;
    const BoneIndex head = bones.back();
    const Transform hm = modelTransformOf(s, pose, head);
    const Vec3 fwd = rotate(hm.rotation, safeNormalize(m_settings.forwardAxis, {0, 0, -1}));
    Quat desired{};
    const Vec3 dir = target - hm.translation;
    if (enabled && lengthSquared(dir) > 1e-10f) {
        const Vec3 d = normalize(dir);
        const f32 ang = std::acos(std::clamp(dot(fwd, d), -1.f, 1.f));
        const Vec3 axis = safeNormalize(cross(fwd, d), {0, 1, 0});
        desired = fromAxisAngle(axis, std::min(ang, m_settings.maxAngle));
    }
    m_applied = followSmooth(m_applied, desired, m_settings.timeConstant, dt);
    const AxisAngle aa = toAxisAngle(m_applied);
    const usize n = bones.size();
    for (usize i = 0; i < n; ++i) {
        const f32 share = m_settings.distribution.size() == n ? m_settings.distribution[i] : 1.f / static_cast<f32>(n);
        const Quat part = fromAxisAngle(aa.axis, aa.angle * share * m_weight);
        // 모델 공간 회전을 뼈에: local' = parent⁻¹ · part · model
        const BoneIndex b = bones[i];
        const BoneIndex p = s.parent(b);
        const Transform pm = p == kNoParent ? Transform{} : modelTransformOf(s, pose, p);
        const Quat model = normalize(pm.rotation * pose.rotations()[b]);
        pose.rotations()[b] = normalize(inverse(pm.rotation) * (part * model));
    }
}

// ---- 숨쉬기 · 대기 --------------------------------------------------------------------------------------------
void applyBreathing(const BreathingSettings& b, Pose& pose, f32 time, f32 weight) noexcept {
    const f32 s = std::sin(kTwoPi * b.rate * time) * weight;
    if (b.chest < pose.boneCount()) {
        pose.scales()[b.chest] = mul(pose.scales()[b.chest], Vec3{1.f + b.chestScale * s, 1.f + b.chestScale * s, 1.f + b.chestScale * s});
        pose.rotations()[b.chest] = normalize(pose.rotations()[b.chest] * fromAxisAngle({1, 0, 0}, -b.chestPitch * s));
    }
    for (BoneIndex sh : b.shoulders) {
        if (sh < pose.boneCount()) {
            pose.translations()[sh].y += b.shoulderLift * s;
        }
    }
}

IdleVariation::IdleVariation(u32 variantCount, f32 minInterval, f32 maxInterval, u64 seed) noexcept
    : m_rng(seed), m_count(variantCount), m_min(minInterval), m_max(std::max(minInterval, maxInterval)) {
    m_timer = m_rng.range(m_min, m_max);
}

u32 IdleVariation::update(f32 dt) noexcept {
    if (m_playing || m_count <= 1) {
        return kInvalidIndex;
    }
    m_timer -= dt;
    if (m_timer > 0.f) {
        return kInvalidIndex;
    }
    m_timer = m_rng.range(m_min, m_max);
    // 1..count-1 중 직전과 다른 것
    u32 pick = 1 + static_cast<u32>(m_rng.next() % (m_count - 1));
    if (pick == m_last && m_count > 2) {
        pick = 1 + (pick % (m_count - 1));
    }
    m_last = pick;
    m_playing = true;
    return pick;
}

// ---- 카메라 · 무기 --------------------------------------------------------------------------------------------
Transform CameraShake::update(f32 dt) noexcept {
    m_time += dt;
    m_trauma = std::max(0.f, m_trauma - m_settings.traumaDecay * dt);
    const f32 shake = m_trauma * m_trauma;
    const Vec3 nt = noise3(m_time, m_seed, m_settings.frequency);
    const Vec3 nr = noise3(m_time, m_seed + 101u, m_settings.frequency);
    Transform t;
    t.translation = mul(nt, m_settings.maxTranslation) * shake;
    const Vec3 r = mul(nr, m_settings.maxRotation) * shake;
    t.rotation = fromEuler({r.x, r.y, r.z});
    return t;
}

Transform WeaponSway::update(Vec2 look, Vec3 vel, f32 dt) noexcept {
    const f32 mr = m_settings.maxRotation;
    const Vec3 rotTarget{std::clamp(-look.y * m_settings.rotationPerInput, -mr, mr),
                         std::clamp(-look.x * m_settings.rotationPerInput, -mr, mr), 0.f};
    const f32 mo = m_settings.maxOffset;
    const Vec3 posTarget{std::clamp(-vel.x * m_settings.positionPerVelocity, -mo, mo),
                         std::clamp(-vel.y * m_settings.positionPerVelocity, -mo, mo),
                         std::clamp(-vel.z * m_settings.positionPerVelocity, -mo, mo)};
    stepSpring(m_settings.spring, m_rot, m_rotVel, rotTarget, dt);
    stepSpring(m_settings.spring, m_pos, m_posVel, posTarget, dt);
    return {m_pos, fromEuler(m_rot), {1, 1, 1}};
}

void WeaponRecoil::fire() noexcept {
    m_pos += m_settings.kickTranslation;
    m_rot += m_settings.kickRotation + Vec3{0.f, m_rng.range(-m_settings.randomYaw, m_settings.randomYaw), 0.f};
}

Transform WeaponRecoil::update(f32 dt) noexcept {
    stepSpring(m_settings.recovery, m_pos, m_posVel, Vec3{}, dt);
    stepSpring(m_settings.recovery, m_rot, m_rotVel, Vec3{}, dt);
    return {m_pos, fromEuler(m_rot), {1, 1, 1}};
}

} // namespace kinetoryta
