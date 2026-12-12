#include <kinetoryta/retargeting/Retarget.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

#include <kinetoryta/recording/Recorder.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

std::string normalizeBoneName(std::string_view name) {
    // 접두사 (네임스페이스) 제거: 마지막 ':' 또는 '|' 뒤
    const usize colon = name.find_last_of(":|");
    if (colon != std::string_view::npos) {
        name = name.substr(colon + 1);
    }
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if (c == '_' || c == '-' || c == '.' || c == ' ') {
            continue;
        }
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    // 흔한 DCC 접두사
    for (std::string_view p : {"bip001", "bip01"}) {
        if (out.size() > p.size() + 2 && out.starts_with(p)) {
            out.erase(0, p.size());
            break;
        }
    }
    return out;
}

namespace {
using namespace std::string_view_literals;
// 정규화된 형태로 적는다
constexpr std::array kHips{"pelvis"sv, "hip"sv};
constexpr std::array kSpine{"spine1"sv, "spine01"sv, "lowerspine"sv};
constexpr std::array kChest{"spine2"sv, "spine02"sv, "upperchest"sv, "spine3"sv};
constexpr std::array kNeck{"neck1"sv, "neck01"sv};
constexpr std::array kHead{"head1"sv};
constexpr std::array kLShoulder{"lclavicle"sv, "leftclavicle"sv, "claviclel"sv, "shoulderl"sv};
constexpr std::array kLUpperArm{"leftarm"sv, "lupperarm"sv, "upperarml"sv, "arml"sv};
constexpr std::array kLLowerArm{"leftforearm"sv, "lforearm"sv, "forearml"sv, "lowerarml"sv};
constexpr std::array kLHand{"lhand"sv, "handl"sv};
constexpr std::array kRShoulder{"rclavicle"sv, "rightclavicle"sv, "clavicler"sv, "shoulderr"sv};
constexpr std::array kRUpperArm{"rightarm"sv, "rupperarm"sv, "upperarmr"sv, "armr"sv};
constexpr std::array kRLowerArm{"rightforearm"sv, "rforearm"sv, "forearmr"sv, "lowerarmr"sv};
constexpr std::array kRHand{"rhand"sv, "handr"sv};
constexpr std::array kLUpperLeg{"leftupleg"sv, "lthigh"sv, "thighl"sv, "upperlegl"sv};
constexpr std::array kLLowerLeg{"leftleg"sv, "lcalf"sv, "calfl"sv, "lowerlegl"sv, "shinl"sv};
constexpr std::array kLFoot{"lfoot"sv, "footl"sv};
constexpr std::array kLToes{"lefttoebase"sv, "ltoe"sv, "toel"sv, "balll"sv};
constexpr std::array kRUpperLeg{"rightupleg"sv, "rthigh"sv, "thighr"sv, "upperlegr"sv};
constexpr std::array kRLowerLeg{"rightleg"sv, "rcalf"sv, "calfr"sv, "lowerlegr"sv, "shinr"sv};
constexpr std::array kRFoot{"rfoot"sv, "footr"sv};
constexpr std::array kRToes{"righttoebase"sv, "rtoe"sv, "toer"sv, "ballr"sv};

const std::array<HumanoidBone, 21> kHumanoid{{
    {"hips", kHips},
    {"spine", kSpine},
    {"chest", kChest},
    {"neck", kNeck},
    {"head", kHead},
    {"leftshoulder", kLShoulder},
    {"leftupperarm", kLUpperArm},
    {"leftlowerarm", kLLowerArm},
    {"lefthand", kLHand},
    {"rightshoulder", kRShoulder},
    {"rightupperarm", kRUpperArm},
    {"rightlowerarm", kRLowerArm},
    {"righthand", kRHand},
    {"leftupperleg", kLUpperLeg},
    {"leftlowerleg", kLLowerLeg},
    {"leftfoot", kLFoot},
    {"lefttoes", kLToes},
    {"rightupperleg", kRUpperLeg},
    {"rightlowerleg", kRLowerLeg},
    {"rightfoot", kRFoot},
    {"righttoes", kRToes},
}};

// 정규화 이름 → 사람형 표준 이름 (없으면 그대로)
std::string canonicalize(std::string n) {
    for (const HumanoidBone& h : kHumanoid) {
        if (n == h.canonical) {
            return n;
        }
        for (std::string_view a : h.aliases) {
            if (n == a) {
                return std::string(h.canonical);
            }
        }
    }
    return n;
}

} // namespace

std::span<const HumanoidBone> humanoidBones() noexcept {
    return kHumanoid;
}

RetargetMap RetargetMap::byName(const Skeleton& source, const Skeleton& target, bool humanoid) {
    RetargetMap m;
    const u32 nt = target.boneCount();
    m.m_sourceOf.assign(nt, kInvalidIndex);
    m.m_offsets.assign(nt, Quat{});
    m.m_modes.assign(nt, TranslationMode::Skeleton);
    std::vector<std::string> srcNames(source.boneCount());
    for (u32 i = 0; i < source.boneCount(); ++i) {
        srcNames[i] = normalizeBoneName(source.boneName(i));
        if (humanoid) {
            srcNames[i] = canonicalize(srcNames[i]);
        }
    }
    for (u32 t = 0; t < nt; ++t) {
        // 정확한 이름 먼저
        if (auto s = source.findBone(target.boneName(t))) {
            m.m_sourceOf[t] = *s;
            continue;
        }
        std::string n = normalizeBoneName(target.boneName(t));
        if (humanoid) {
            n = canonicalize(n);
        }
        for (u32 s = 0; s < srcNames.size(); ++s) {
            if (srcNames[s] == n) {
                m.m_sourceOf[t] = s;
                break;
            }
        }
    }
    return m;
}

void RetargetMap::map(BoneIndex source, BoneIndex target) {
    if (target >= m_sourceOf.size()) {
        m_sourceOf.resize(target + 1, kInvalidIndex);
        m_offsets.resize(target + 1, Quat{});
        m_modes.resize(target + 1, TranslationMode::Skeleton);
    }
    m_sourceOf[target] = source;
}

void RetargetMap::unmap(BoneIndex target) {
    if (target < m_sourceOf.size()) {
        m_sourceOf[target] = kInvalidIndex;
    }
}

void RetargetMap::setRotationOffset(BoneIndex target, Quat offset) {
    if (target >= m_offsets.size()) {
        map(kInvalidIndex, target);
    }
    m_offsets[target] = normalize(offset);
}

void RetargetMap::setTranslationMode(BoneIndex target, TranslationMode mode) {
    if (target >= m_modes.size()) {
        map(kInvalidIndex, target);
    }
    m_modes[target] = mode;
}

u32 RetargetMap::mappedCount() const noexcept {
    return static_cast<u32>(std::count_if(m_sourceOf.begin(), m_sourceOf.end(), [](BoneIndex b) { return b != kInvalidIndex; }));
}

Result<Retargeter> Retargeter::create(std::shared_ptr<const Skeleton> source, std::shared_ptr<const Skeleton> target,
                                      RetargetMap map) {
    if (!source || !target) {
        return makeError(ErrorCode::InvalidArgument, "retargeter needs two skeletons");
    }
    const u32 nt = target->boneCount();
    map.m_sourceOf.resize(nt, kInvalidIndex);
    map.m_offsets.resize(nt, Quat{});
    map.m_modes.resize(nt, TranslationMode::Skeleton);
    for (BoneIndex s : map.m_sourceOf) {
        if (s != kInvalidIndex && s >= source->boneCount()) {
            return makeError(ErrorCode::InvalidArgument, "retarget map references a missing source bone");
        }
    }
    if (map.mappedCount() == 0) {
        return makeError(ErrorCode::NotFound, "retarget map has no mapped bones");
    }
    if (map.m_translationBone == kInvalidIndex) {
        // 1) 사람형 "hips" 로 정규화되는 뼈  2) 없으면 모델 공간 위치가 원점이 아닌 가장 얕은 사상된 뼈
        for (u32 t = 0; t < nt && map.m_translationBone == kInvalidIndex; ++t) {
            if (map.m_sourceOf[t] != kInvalidIndex && canonicalize(normalizeBoneName(target->boneName(t))) == "hips") {
                map.m_translationBone = t;
            }
        }
        u32 best = 0xFFFF'FFFFu;
        if (map.m_translationBone == kInvalidIndex) {
            for (u32 t = 0; t < nt; ++t) {
                const Vec3 p{target->restModelMatrices()[t].columns[3].x, target->restModelMatrices()[t].columns[3].y,
                             target->restModelMatrices()[t].columns[3].z};
                if (map.m_sourceOf[t] != kInvalidIndex && target->depth(t) < best && lengthSquared(p) > 1e-10f) {
                    best = target->depth(t);
                    map.m_translationBone = t;
                }
            }
        }
    }
    if (map.m_translationBone < nt && map.m_modes[map.m_translationBone] == TranslationMode::Skeleton) {
        map.m_modes[map.m_translationBone] = TranslationMode::AnimationScaled;
    }
    Retargeter r;
    r.m_source = std::move(source);
    r.m_target = std::move(target);
    r.m_map = std::move(map);
    r.m_srcRef.setRest(*r.m_source);
    r.m_dstRef.setRest(*r.m_target);
    r.recompute();
    return r;
}

Status Retargeter::setSourceReference(const Pose& pose) {
    if (pose.boneCount() != m_source->boneCount()) {
        return makeError(ErrorCode::InvalidArgument, "source reference pose bone count mismatch");
    }
    m_srcRef.copyFrom(pose);
    recompute();
    return ok();
}

Status Retargeter::setTargetReference(const Pose& pose) {
    if (pose.boneCount() != m_target->boneCount()) {
        return makeError(ErrorCode::InvalidArgument, "target reference pose bone count mismatch");
    }
    m_dstRef.copyFrom(pose);
    recompute();
    return ok();
}

void Retargeter::recompute() {
    std::vector<Transform> sm(m_source->boneCount()), dm(m_target->boneCount());
    computeModelTransforms(*m_source, m_srcRef, sm);
    computeModelTransforms(*m_target, m_dstRef, dm);
    m_srcRefModelInv.resize(sm.size());
    for (usize i = 0; i < sm.size(); ++i) {
        m_srcRefModelInv[i] = inverse(sm[i].rotation);
    }
    m_dstRefModel.resize(dm.size());
    for (usize i = 0; i < dm.size(); ++i) {
        m_dstRefModel[i] = dm[i].rotation;
    }
    // 이동 크기 비율 = 골반 높이 (모델 공간 Y, 없으면 길이) 비율
    m_report = {};
    m_report.mappedBones = m_map.mappedCount();
    for (u32 t = 0; t < m_target->boneCount(); ++t) {
        if (m_map.m_sourceOf[t] == kInvalidIndex) {
            m_report.unmappedTargetBones.push_back(t);
        }
    }
    m_scale = 1.f;
    const BoneIndex tb = m_map.m_translationBone;
    if (tb < dm.size() && m_map.m_sourceOf[tb] != kInvalidIndex) {
        const Vec3 dp = dm[tb].translation;
        const Vec3 sp = sm[m_map.m_sourceOf[tb]].translation;
        const f32 dh = std::abs(dp.y) > 1e-5f ? std::abs(dp.y) : length(dp);
        const f32 sh = std::abs(sp.y) > 1e-5f ? std::abs(sp.y) : length(sp);
        if (sh > 1e-6f && dh > 1e-6f) {
            m_scale = dh / sh;
        }
    }
    m_report.translationScale = m_scale;
}

void Retargeter::retarget(const Pose& src, Pose& dst, Scratch& scratch) const {
    const Skeleton& S = *m_source;
    const Skeleton& D = *m_target;
    if (dst.boneCount() != D.boneCount()) {
        dst.resize(D.boneCount());
    }
    // 소스 모델 회전
    scratch.srcModel.resize(S.boneCount());
    for (u32 i = 0; i < S.boneCount(); ++i) {
        const BoneIndex p = S.parent(i);
        const Quat r = i < src.boneCount() ? src.rotations()[i] : S.restPose()[i].rotation;
        scratch.srcModel[i] = p == kNoParent ? r : normalize(scratch.srcModel[p] * r);
    }
    scratch.dstModel.resize(D.boneCount());
    for (u32 t = 0; t < D.boneCount(); ++t) {
        const BoneIndex p = D.parent(t);
        const Quat parentModel = p == kNoParent ? Quat{} : scratch.dstModel[p];
        const BoneIndex s = m_map.m_sourceOf[t];
        const Transform refLocal = m_dstRef.local(t);
        if (s == kInvalidIndex) {
            dst.setLocal(t, refLocal);
            scratch.dstModel[t] = normalize(parentModel * refLocal.rotation);
            continue;
        }
        const Quat delta = scratch.srcModel[s] * m_srcRefModelInv[s];
        const Quat model = normalize(delta * m_dstRefModel[t] * m_map.m_offsets[t]);
        scratch.dstModel[t] = model;
        dst.rotations()[t] = normalize(inverse(parentModel) * model);
        // 크기: 소스의 기준 대비 비율
        const Vec3 ss = src.scales()[s];
        const Vec3 rs = m_srcRef.scales()[s];
        dst.scales()[t] = mul(refLocal.scale, Vec3{std::abs(rs.x) > 1e-8f ? ss.x / rs.x : 1.f,
                                                   std::abs(rs.y) > 1e-8f ? ss.y / rs.y : 1.f,
                                                   std::abs(rs.z) > 1e-8f ? ss.z / rs.z : 1.f});
        switch (m_map.m_modes[t]) {
        case TranslationMode::Skeleton:
            dst.translations()[t] = refLocal.translation;
            break;
        case TranslationMode::Animation:
            dst.translations()[t] = src.translations()[s];
            break;
        case TranslationMode::AnimationScaled:
            dst.translations()[t] =
                refLocal.translation + (src.translations()[s] - m_srcRef.translations()[s]) * m_scale;
            break;
        }
    }
}

Result<std::shared_ptr<const AnimationClip>> retargetClip(const AnimationClip& clip, const Retargeter& rt,
                                                          f32 sampleRate) {
    const f32 rate = sampleRate > 0.f ? sampleRate : clip.sampleRate();
    if (!(rate > 0.f) || !std::isfinite(rate)) {
        return makeError(ErrorCode::InvalidArgument, "retarget sample rate must be positive");
    }
    auto binding = ClipBinding::create(rt.source(), clip);
    if (!binding) {
        return std::unexpected(binding.error());
    }
    // 비소유 별칭 (rt 가 대상 골격을 붙잡고 있다)
    PoseRecorder rec(std::shared_ptr<const Skeleton>(std::shared_ptr<const Skeleton>{}, &rt.target()));
    Pose src(rt.source());
    Pose dst(rt.target());
    Retargeter::Scratch scratch;
    SamplingCache cache;
    const u32 frames = std::max(1u, static_cast<u32>(std::ceil(clip.duration() * rate - 1e-4f))) + 1;
    for (u32 f = 0; f < frames; ++f) {
        const f32 t = std::min(clip.duration(), static_cast<f32>(f) / rate);
        if (f > 0 && t <= static_cast<f32>(f - 1) / rate) {
            break;
        }
        src.setRest(rt.source());
        sampleClip(clip, **binding, t, src, &cache);
        rt.retarget(src, dst, scratch);
        if (auto s = rec.record(t, dst); !s) {
            break; // 같은 시각 (마지막 프레임 고정) — 건너뛴다
        }
    }
    for (const AnimationEvent& e : clip.events().events()) {
        rec.recordEvent(e);
    }
    RecorderOptions o;
    auto out = rec.build(clip.name(), rate, clip.looping(), o);
    if (!out) {
        return out;
    }
    // 메타데이터 · 마커 · 루트 모션 설정 보존
    ClipBuilder b(clip.name());
    b.setDuration(clip.duration()).setSampleRate(rate).setLooping(clip.looping()).setVersion(clip.version());
    b.setRotationSampling(clip.rotationSampling());
    RootMotionSettings rm = clip.rootMotion();
    if (!rm.rootBone.empty()) {
        // 소스 루트 뼈에 사상된 대상 뼈 이름으로
        rm.rootBone.clear();
        if (auto sb = rt.source().findBone(clip.rootMotion().rootBone)) {
            for (u32 t = 0; t < rt.target().boneCount(); ++t) {
                if (rt.map().sourceOf(t) == *sb) {
                    rm.rootBone = std::string(rt.target().boneName(t));
                    break;
                }
            }
        }
    }
    b.setRootMotion(rm);
    for (const auto& [k, v] : clip.metadata()) {
        b.setMetadata(k, v);
    }
    b.setMetadata("kinetoryta.retargetedFrom", clip.name());
    for (const ClipMarker& m : clip.markers()) {
        b.addMarker(m.name, m.time);
    }
    for (const AnimationEvent& e : (*out)->events().events()) {
        b.addEvent(e);
    }
    for (const BoneTrack& t : (*out)->boneTracks()) {
        b.addBoneTrack(t);
    }
    for (const FloatTrack& f : clip.floatTracks()) {
        b.addFloatTrack(f);
    }
    return b.build();
}

} // namespace kinetoryta
