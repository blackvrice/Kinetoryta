#include <kinetoryta/serialization/Document.hpp>

#include <algorithm>
#include <fstream>
#include <unordered_map>

#include <kinetoryta/core/Version.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// ---- 리타깃 사상 정의 --------------------------------------------------------------------------------------------
RetargetMapDef toRetargetMapDef(const RetargetMap& map, const Skeleton& src, const Skeleton& dst, std::string name) {
    RetargetMapDef d;
    d.name = std::move(name);
    for (BoneIndex t = 0; t < dst.boneCount(); ++t) {
        const BoneIndex s = map.sourceOf(t);
        const Quat off = map.rotationOffset(t);
        const TranslationMode mode = map.translationMode(t);
        if (s == kInvalidIndex && mode == TranslationMode::Skeleton && sameRotation(off, Quat{}, 0.f)) {
            continue;
        }
        RetargetMapDef::Entry e;
        e.target = std::string(dst.boneName(t));
        e.source = s < src.boneCount() ? std::string(src.boneName(s)) : std::string();
        e.rotationOffset = off;
        e.mode = mode;
        d.entries.push_back(std::move(e));
    }
    if (map.translationBone() < dst.boneCount()) {
        d.translationBone = std::string(dst.boneName(map.translationBone()));
    }
    return d;
}

Result<RetargetMap> fromRetargetMapDef(const RetargetMapDef& d, const Skeleton& src, const Skeleton& dst) {
    RetargetMap m;
    for (const auto& e : d.entries) {
        const auto t = dst.findBone(e.target);
        if (!t) {
            return makeError(ErrorCode::NotFound, "retarget target bone not found", e.target);
        }
        BoneIndex s = kInvalidIndex;
        if (!e.source.empty()) {
            const auto sb = src.findBone(e.source);
            if (!sb) {
                return makeError(ErrorCode::NotFound, "retarget source bone not found", e.source);
            }
            s = *sb;
        }
        m.map(s, *t);
        m.setRotationOffset(*t, e.rotationOffset);
        m.setTranslationMode(*t, e.mode);
    }
    if (!d.translationBone.empty()) {
        const auto t = dst.findBone(d.translationBone);
        if (!t) {
            return makeError(ErrorCode::NotFound, "retarget translation bone not found", d.translationBone);
        }
        m.setTranslationBone(*t);
    }
    return m;
}

namespace {

constexpr u32 fourcc(char a, char b, char c, char d) {
    return static_cast<u32>(static_cast<u8>(a)) | (static_cast<u32>(static_cast<u8>(b)) << 8) |
           (static_cast<u32>(static_cast<u8>(c)) << 16) | (static_cast<u32>(static_cast<u8>(d)) << 24);
}
constexpr u32 kMagic = fourcc('K', 'N', 'T', 'A');
constexpr u32 kEndianTag = 0x01020304u;
constexpr u32 kHeaderSize = 64;
constexpr u32 kEntrySize = 32;
constexpr u32 kMETA = fourcc('M', 'E', 'T', 'A');
constexpr u32 kSKEL = fourcc('S', 'K', 'E', 'L');
constexpr u32 kCLIP = fourcc('C', 'L', 'I', 'P');
constexpr u32 kCCLP = fourcc('C', 'C', 'L', 'P');
constexpr u32 kSMDF = fourcc('S', 'M', 'D', 'F');
constexpr u32 kGRPH = fourcc('G', 'R', 'P', 'H');
constexpr u32 kTMLN = fourcc('T', 'M', 'L', 'N');
constexpr u32 kRMAP = fourcc('R', 'M', 'A', 'P');
constexpr u32 kCURV = fourcc('C', 'U', 'R', 'V');
constexpr u16 kChunkVersion = 1;
constexpr u16 kCompressionNone = 0;
constexpr u16 kCompressionAnimation = 1; // CCLP: 양자화 비트열 + 델타 키 번호

auto parseError(const char* what) {
    return makeError(ErrorCode::ParseError, std::string("corrupted or truncated data: ") + what);
}

// ---- 공통 조각 --------------------------------------------------------------------------------------------------
void writeMeta(ByteWriter& w, std::span<const std::pair<std::string, std::string>> m) {
    w.varint(m.size());
    for (const auto& [k, v] : m) {
        w.str(k);
        w.str(v);
    }
}
std::vector<std::pair<std::string, std::string>> readMeta(ByteReader& r) {
    std::vector<std::pair<std::string, std::string>> m;
    const u64 n = r.count(2);
    for (u64 i = 0; i < n && r.ok(); ++i) {
        std::string k = r.str();
        m.emplace_back(std::move(k), r.str());
    }
    return m;
}

void writeEvent(ByteWriter& w, const AnimationEvent& e) {
    w.u32v(e.name.value);
    w.f32v(e.time);
    w.f32v(e.duration);
    w.u32v(e.category);
    w.u32v(e.payload.tag.value);
    w.i32v(e.payload.intValue);
    w.f32v(e.payload.floatValue);
    w.u64v(e.payload.user);
}
AnimationEvent readEvent(ByteReader& r) {
    AnimationEvent e;
    e.name.value = r.u32v();
    e.time = r.f32v();
    e.duration = r.f32v();
    e.category = r.u32v();
    e.payload.tag.value = r.u32v();
    e.payload.intValue = r.i32v();
    e.payload.floatValue = r.f32v();
    e.payload.user = r.u64v();
    if (e.duration < 0.f) {
        r.fail();
    }
    return e;
}
void writeEvents(ByteWriter& w, const EventTrack& t) {
    w.varint(t.size());
    for (const AnimationEvent& e : t.events()) {
        writeEvent(w, e);
    }
}
EventTrack readEvents(ByteReader& r) {
    std::vector<AnimationEvent> ev;
    const u64 n = r.count(36);
    for (u64 i = 0; i < n && r.ok(); ++i) {
        ev.push_back(readEvent(r));
    }
    return EventTrack(std::move(ev));
}

template <class T>
void writeKeysTimes(ByteWriter& w, const TrackKeys<T>& k) {
    w.varint(k.size());
    for (f32 t : k.times) {
        w.f32v(t);
    }
}
bool timesAscending(const std::vector<f32>& t) {
    return std::is_sorted(t.begin(), t.end()) && std::adjacent_find(t.begin(), t.end()) == t.end();
}

// ---- 클립 -------------------------------------------------------------------------------------------------------
void writeClip(ByteWriter& w, const AnimationClip& c) {
    w.str(c.name());
    w.f32v(c.duration());
    w.f32v(c.sampleRate());
    w.boolv(c.looping());
    w.boolv(c.additive());
    w.u32v(c.version());
    w.u8v(static_cast<u8>(c.rotationSampling()));
    const RootMotionSettings& rm = c.rootMotion();
    w.str(rm.rootBone);
    w.boolv(rm.extractTranslationXZ);
    w.boolv(rm.extractTranslationY);
    w.boolv(rm.extractYaw);
    w.boolv(rm.inPlace);
    writeMeta(w, c.metadata());
    w.varint(c.boneTracks().size());
    for (const BoneTrack& t : c.boneTracks()) {
        w.str(t.bone);
        writeKeysTimes(w, t.translation);
        for (const Vec3& v : t.translation.values) {
            w.vec3(v);
        }
        writeKeysTimes(w, t.rotation);
        for (const Quat& q : t.rotation.values) {
            w.quat(q);
        }
        writeKeysTimes(w, t.scale);
        for (const Vec3& v : t.scale.values) {
            w.vec3(v);
        }
    }
    w.varint(c.floatTracks().size());
    for (const FloatTrack& f : c.floatTracks()) {
        w.str(f.name);
        writeKeysTimes(w, f.keys);
        for (f32 v : f.keys.values) {
            w.f32v(v);
        }
    }
    writeEvents(w, c.events());
    w.varint(c.markers().size());
    for (const ClipMarker& m : c.markers()) {
        w.str(m.name);
        w.f32v(m.time);
    }
}

template <class T, class ReadV>
bool readKeys(ByteReader& r, TrackKeys<T>& k, usize valueBytes, ReadV readV) {
    const u64 n = r.count(4 + valueBytes);
    k.times.resize(static_cast<usize>(n));
    for (auto& t : k.times) {
        t = r.f32v();
    }
    k.values.resize(static_cast<usize>(n));
    for (auto& v : k.values) {
        v = readV();
    }
    return r.ok() && timesAscending(k.times);
}

Result<std::shared_ptr<const AnimationClip>> readClip(ByteReader& r) {
    ClipBuilder b(r.str());
    b.setDuration(r.f32v());
    b.setSampleRate(r.f32v());
    b.setLooping(r.boolv());
    b.setAdditive(r.boolv());
    b.setVersion(r.u32v());
    b.setRotationSampling(r.enumv<RotationSampling>(2));
    RootMotionSettings rm;
    rm.rootBone = r.str();
    rm.extractTranslationXZ = r.boolv();
    rm.extractTranslationY = r.boolv();
    rm.extractYaw = r.boolv();
    rm.inPlace = r.boolv();
    b.setRootMotion(rm);
    for (auto& [k, v] : readMeta(r)) {
        b.setMetadata(std::move(k), std::move(v));
    }
    const u64 nt = r.count(4);
    for (u64 i = 0; i < nt && r.ok(); ++i) {
        BoneTrack t;
        t.bone = r.str();
        t.boneId = NameId::of(t.bone);
        if (!readKeys(r, t.translation, 12, [&] { return r.vec3(); }) ||
            !readKeys(r, t.rotation, 16, [&] { return r.quat(); }) ||
            !readKeys(r, t.scale, 12, [&] { return r.vec3(); })) {
            return parseError("clip bone track");
        }
        b.addBoneTrack(std::move(t));
    }
    const u64 nf = r.count(2);
    for (u64 i = 0; i < nf && r.ok(); ++i) {
        FloatTrack f;
        f.name = r.str();
        f.id = NameId::of(f.name);
        if (!readKeys(r, f.keys, 4, [&] { return r.f32v(); })) {
            return parseError("clip float track");
        }
        b.addFloatTrack(std::move(f));
    }
    const EventTrack events = readEvents(r); // 임시 객체의 events() 를 바로 순회하면 순회 전에 해제된다
    for (const AnimationEvent& e : events.events()) {
        b.addEvent(e);
    }
    const u64 nm = r.count(5);
    for (u64 i = 0; i < nm && r.ok(); ++i) {
        std::string name = r.str();
        b.addMarker(std::move(name), r.f32v());
    }
    if (!r.ok()) {
        return parseError("clip");
    }
    return b.build();
}

// ---- 골격 -------------------------------------------------------------------------------------------------------
void writeSkeleton(ByteWriter& w, const Skeleton& s) {
    w.varint(s.boneCount());
    for (u32 i = 0; i < s.boneCount(); ++i) {
        w.str(s.boneName(i));
        w.u32v(s.parent(i));
        w.transform(s.restPose()[i]);
        for (const Vec4& c : s.inverseBindMatrices()[i].columns) {
            w.vec4(c);
        }
    }
    w.varint(s.sockets().size());
    for (const Socket& so : s.sockets()) {
        w.str(so.name);
        w.str(s.boneName(so.bone));
        w.transform(so.offset);
    }
    writeMeta(w, s.metadata());
}

Result<std::shared_ptr<const Skeleton>> readSkeleton(ByteReader& r) {
    SkeletonBuilder b;
    const u64 n = r.count(1 + 4 + 40 + 64);
    for (u64 i = 0; i < n && r.ok(); ++i) {
        std::string name = r.str();
        const u32 parent = r.u32v();
        if (parent != kNoParent && parent >= i) {
            return parseError("skeleton parent must precede child");
        }
        const Transform rest = r.transform();
        Mat4 ib;
        for (Vec4& c : ib.columns) {
            c = r.vec4();
        }
        b.addBone(std::move(name), parent, rest);
        b.setInverseBind(static_cast<u32>(i), ib);
    }
    const u64 ns = r.count(2 + 40);
    for (u64 i = 0; i < ns && r.ok(); ++i) {
        std::string name = r.str();
        std::string bone = r.str();
        b.addSocket(std::move(name), std::move(bone), r.transform());
    }
    for (auto& [k, v] : readMeta(r)) {
        b.setMetadata(std::move(k), std::move(v));
    }
    if (!r.ok()) {
        return parseError("skeleton");
    }
    return b.build();
}

// ---- 압축 클립 ---------------------------------------------------------------------------------------------------
void writeCompressed(ByteWriter& w, const CompressedClip& c) {
    const CompressedClipData& d = c.data();
    w.u32v(d.frameCount);
    w.f32v(d.sampleRate);
    writeClip(w, *d.shell);
    w.varint(d.tracks.size());
    for (const CompressedTrack& t : d.tracks) {
        w.str(t.bone);
        for (const CompressedChannel& ch : t.channels) {
            w.u8v(static_cast<u8>(ch.kind));
            w.u8v(ch.bits);
            w.u32v(ch.firstKey);
            w.u32v(ch.keyCount);
            w.u64v(ch.bitOffset);
            w.vec4(ch.constant);
            w.vec3(ch.rangeMin);
            w.vec3(ch.rangeExtent);
        }
    }
    // 키 프레임 번호: 앞 원소와의 차 (zigzag varint) — 채널마다 0 부터 오름차순이라 대부분 1 바이트
    w.varint(d.keyFrames.size());
    i64 prev = 0;
    for (u16 f : d.keyFrames) {
        w.zigzag(static_cast<i64>(f) - prev);
        prev = f;
    }
    w.varint(d.bitstream.size());
    w.bytes(d.bitstream);
}

Result<std::shared_ptr<const CompressedClip>> readCompressed(ByteReader& r) {
    CompressedClipData d;
    d.frameCount = r.u32v();
    d.sampleRate = r.f32v();
    auto shell = readClip(r);
    if (!shell) {
        return std::unexpected(shell.error());
    }
    d.shell = *shell;
    const u64 nt = r.count(1 + 3 * 62);
    for (u64 i = 0; i < nt && r.ok(); ++i) {
        CompressedTrack t;
        t.bone = r.str();
        t.boneId = NameId::of(t.bone);
        for (CompressedChannel& ch : t.channels) {
            ch.kind = r.enumv<ChannelKind>(3);
            ch.bits = r.u8v();
            ch.firstKey = r.u32v();
            ch.keyCount = r.u32v();
            ch.bitOffset = r.u64v();
            ch.constant = r.vec4();
            ch.rangeMin = r.vec3();
            ch.rangeExtent = r.vec3();
        }
        d.tracks.push_back(std::move(t));
    }
    const u64 nk = r.count(1);
    d.keyFrames.resize(static_cast<usize>(nk));
    i64 prev = 0;
    for (u16& f : d.keyFrames) {
        prev += r.zigzag();
        if (prev < 0 || prev > 65535) {
            return parseError("compressed key frame");
        }
        f = static_cast<u16>(prev);
    }
    const u64 nb = r.count(1);
    const auto bytes = r.bytes(static_cast<usize>(nb));
    d.bitstream.assign(bytes.begin(), bytes.end());
    if (!r.ok()) {
        return parseError("compressed clip");
    }
    return CompressedClip::fromData(std::move(d)); // 전체 구조 검증
}

// ---- 이징 · 상태 머신 ----------------------------------------------------------------------------------------------
void writeEase(ByteWriter& w, const Ease& e) {
    if (e.isBezier()) {
        w.u8v(1);
        const CubicBezierEase& b = e.bezier();
        w.f32v(b.x1);
        w.f32v(b.y1);
        w.f32v(b.x2);
        w.f32v(b.y2);
    } else if (e.isSteps()) {
        w.u8v(2);
        w.u32v(e.stepsDescription().steps);
        w.u8v(static_cast<u8>(e.stepsDescription().position));
    } else {
        w.u8v(0); // 사용자 함수는 저장할 수 없어 Linear 로 쓴다 (docs/FORMAT.md)
        w.u8v(static_cast<u8>(e.isPreset() ? e.preset() : Easing::Linear));
    }
}
Ease readEase(ByteReader& r) {
    switch (r.u8v()) {
    case 0:
        return r.enumv<Easing>(static_cast<u32>(Easing::Count));
    case 1: {
        const f32 x1 = r.f32v(), y1 = r.f32v(), x2 = r.f32v(), y2 = r.f32v();
        return Ease::cubicBezier(x1, y1, x2, y2);
    }
    case 2: {
        const u32 n = r.u32v();
        return Ease::steps(std::max(1u, n), r.enumv<StepPosition>(4));
    }
    default:
        r.fail();
        return {};
    }
}

void writeStateMachine(ByteWriter& w, const StateMachineDef& d) {
    w.str(d.name);
    w.varint(d.states.size());
    for (const StateDef& s : d.states) {
        w.str(s.name);
        w.u32v(s.motion);
        w.f32v(s.duration);
        w.f32v(s.speed);
        w.str(s.speedParameter);
        w.boolv(s.loop);
        w.u32v(s.subMachine);
        w.str(s.tag);
    }
    w.varint(d.transitions.size());
    for (const TransitionDef& t : d.transitions) {
        w.str(t.from);
        w.str(t.to);
        w.varint(t.conditions.size());
        for (const TransitionConditionDef& c : t.conditions) {
            w.str(c.parameter);
            w.u8v(static_cast<u8>(c.op));
            w.f32v(c.value);
        }
        w.f32v(t.duration);
        w.boolv(t.normalizedDuration);
        w.boolv(t.hasExitTime);
        w.f32v(t.exitTime);
        w.i32v(t.priority);
        w.boolv(t.interruptible);
        w.boolv(t.canTransitionToSelf);
        w.f32v(t.targetOffset);
        writeEase(w, t.ease);
    }
    w.str(d.entry);
    w.varint(d.subMachines.size());
    for (const StateMachineDef& s : d.subMachines) {
        writeStateMachine(w, s);
    }
}

bool readStateMachine(ByteReader& r, StateMachineDef& d) {
    if (!r.enter()) {
        return false;
    }
    d.name = r.str();
    const u64 ns = r.count(16);
    for (u64 i = 0; i < ns && r.ok(); ++i) {
        StateDef s;
        s.name = r.str();
        s.motion = r.u32v();
        s.duration = r.f32v();
        s.speed = r.f32v();
        s.speedParameter = r.str();
        s.loop = r.boolv();
        s.subMachine = r.u32v();
        s.tag = r.str();
        d.states.push_back(std::move(s));
    }
    const u64 nt = r.count(24);
    for (u64 i = 0; i < nt && r.ok(); ++i) {
        TransitionDef t;
        t.from = r.str();
        t.to = r.str();
        const u64 nc = r.count(6);
        for (u64 k = 0; k < nc && r.ok(); ++k) {
            TransitionConditionDef c;
            c.parameter = r.str();
            c.op = r.enumv<ConditionOp>(9);
            c.value = r.f32v();
            t.conditions.push_back(std::move(c));
        }
        t.duration = r.f32v();
        t.normalizedDuration = r.boolv();
        t.hasExitTime = r.boolv();
        t.exitTime = r.f32v();
        t.priority = r.i32v();
        t.interruptible = r.boolv();
        t.canTransitionToSelf = r.boolv();
        t.targetOffset = r.f32v();
        t.ease = readEase(r);
        d.transitions.push_back(std::move(t));
    }
    d.entry = r.str();
    const u64 nsub = r.count(4);
    for (u64 i = 0; i < nsub && r.ok(); ++i) {
        StateMachineDef sub;
        if (!readStateMachine(r, sub)) {
            break;
        }
        d.subMachines.push_back(std::move(sub));
    }
    r.leave();
    return r.ok();
}

// ---- 제약 --------------------------------------------------------------------------------------------------------
void writeConstraint(ByteWriter& w, const ConstraintDef& c) {
    w.u8v(static_cast<u8>(c.type));
    w.u32v(c.bone);
    w.varint(c.targets.size());
    for (const ConstraintTarget& t : c.targets) {
        w.u32v(t.bone);
        w.transform(t.fixed);
        w.f32v(t.weight);
    }
    w.f32v(c.weight);
    w.vec3(c.aimAxis);
    w.vec3(c.upAxis);
    w.vec3(c.worldUp);
    w.transform(c.offset);
    w.vec3(c.axisMask);
    w.f32v(c.minDistance);
    w.f32v(c.maxDistance);
    w.u8v(static_cast<u8>(c.limit.type));
    w.vec3(c.limit.axis);
    w.f32v(c.limit.minAngle);
    w.f32v(c.limit.maxAngle);
    w.f32v(c.limit.maxSwing);
}
ConstraintDef readConstraint(ByteReader& r) {
    ConstraintDef c;
    c.type = r.enumv<ConstraintType>(11);
    c.bone = r.u32v();
    const u64 n = r.count(48);
    for (u64 i = 0; i < n && r.ok(); ++i) {
        ConstraintTarget t;
        t.bone = r.u32v();
        t.fixed = r.transform();
        t.weight = r.f32v();
        c.targets.push_back(t);
    }
    c.weight = r.f32v();
    c.aimAxis = r.vec3();
    c.upAxis = r.vec3();
    c.worldUp = r.vec3();
    c.offset = r.transform();
    c.axisMask = r.vec3();
    c.minDistance = r.f32v();
    c.maxDistance = r.f32v();
    c.limit.type = r.enumv<JointLimitType>(3);
    c.limit.axis = r.vec3();
    c.limit.minAngle = r.f32v();
    c.limit.maxAngle = r.f32v();
    c.limit.maxSwing = r.f32v();
    return c;
}

// ---- 그래프 ------------------------------------------------------------------------------------------------------
Status writeGraph(ByteWriter& w, const GraphDef& g, const AnimationDocument& doc) {
    w.str(g.name);
    w.u32v(g.version);
    w.varint(g.parameters.size());
    for (const ParameterDef& p : g.parameters) {
        w.str(p.name);
        w.u8v(static_cast<u8>(p.type));
        w.f32v(p.defaultFloat);
        w.i32v(p.defaultInt);
        w.boolv(p.defaultBool);
        w.vec3(p.defaultVector);
    }
    w.varint(g.nodes.size());
    for (const NodeDef& n : g.nodes) {
        w.u8v(static_cast<u8>(n.type));
        w.str(n.name);
        w.varint(n.inputs.size());
        for (u32 in : n.inputs) {
            w.u32v(in);
        }
        w.varint(n.properties.size());
        for (const NodeProperty& p : n.properties) {
            w.str(p.name);
            w.u8v(static_cast<u8>(p.value.index()));
            std::visit(
                [&](const auto& v) {
                    using V = std::decay_t<decltype(v)>;
                    if constexpr (std::is_same_v<V, f32>) {
                        w.f32v(v);
                    } else if constexpr (std::is_same_v<V, i32>) {
                        w.i32v(v);
                    } else if constexpr (std::is_same_v<V, bool>) {
                        w.boolv(v);
                    } else if constexpr (std::is_same_v<V, std::string>) {
                        w.str(v);
                    } else if constexpr (std::is_same_v<V, Vec2>) {
                        w.vec2(v);
                    } else {
                        w.vec3(v);
                    }
                },
                p.value);
        }
        w.vec2(n.editorPosition);
    }
    w.u32v(g.output);
    const GraphResources& res = g.resources;
    w.varint(res.clips.size());
    for (const auto& c : res.clips) {
        const auto it = std::find(doc.clips.begin(), doc.clips.end(), c);
        if (it == doc.clips.end()) {
            return makeError(ErrorCode::InvalidArgument, "graph clip is not part of the document clips", g.name);
        }
        w.u32v(static_cast<u32>(it - doc.clips.begin()));
    }
    w.varint(res.masks.size());
    for (const BoneMask& m : res.masks) {
        w.varint(m.boneCount());
        for (f32 v : m.weights()) {
            w.f32v(v);
        }
    }
    w.varint(res.stateMachines.size());
    for (const StateMachineDef& s : res.stateMachines) {
        writeStateMachine(w, s);
    }
    w.varint(res.constraints.size());
    for (const auto& cs : res.constraints) {
        w.boolv(cs != nullptr);
        if (cs) {
            w.varint(cs->constraints().size());
            for (const ConstraintDef& c : cs->constraints()) {
                writeConstraint(w, c);
            }
        }
    }
    w.varint(res.retargeters.size());
    w.varint(res.procedurals.size());
    w.varint(res.customNodes.size());
    return ok();
}

Result<GraphDef> readGraph(ByteReader& r, const AnimationDocument& doc) {
    GraphDef g;
    g.name = r.str();
    g.version = r.u32v();
    const u64 np = r.count(28);
    for (u64 i = 0; i < np && r.ok(); ++i) {
        ParameterDef p;
        p.name = r.str();
        p.type = r.enumv<ParameterType>(5);
        p.defaultFloat = r.f32v();
        p.defaultInt = r.i32v();
        p.defaultBool = r.boolv();
        p.defaultVector = r.vec3();
        g.parameters.push_back(std::move(p));
    }
    const u64 nn = r.count(12);
    for (u64 i = 0; i < nn && r.ok(); ++i) {
        NodeDef n;
        n.type = r.enumv<NodeType>(static_cast<u32>(NodeType::Count));
        n.name = r.str();
        const u64 ni = r.count(4);
        for (u64 k = 0; k < ni && r.ok(); ++k) {
            n.inputs.push_back(r.u32v());
        }
        const u64 nprop = r.count(3);
        for (u64 k = 0; k < nprop && r.ok(); ++k) {
            std::string name = r.str();
            PropertyValue v;
            switch (r.u8v()) {
            case 0: v = r.f32v(); break;
            case 1: v = r.i32v(); break;
            case 2: v = r.boolv(); break;
            case 3: v = r.str(); break;
            case 4: v = r.vec2(); break;
            case 5: v = r.vec3(); break;
            default: r.fail(); break;
            }
            n.properties.push_back({std::move(name), std::move(v)});
        }
        n.editorPosition = r.vec2();
        g.nodes.push_back(std::move(n));
    }
    g.output = r.u32v();
    const u64 nc = r.count(4);
    for (u64 i = 0; i < nc && r.ok(); ++i) {
        const u32 ci = r.u32v();
        if (ci >= doc.clips.size()) {
            return parseError("graph clip reference");
        }
        g.resources.clips.push_back(doc.clips[ci]);
    }
    const u64 nm = r.count(1);
    for (u64 i = 0; i < nm && r.ok(); ++i) {
        const u64 nb = r.count(4);
        BoneMask m(static_cast<u32>(nb), 0.f);
        for (u32 b = 0; b < nb && r.ok(); ++b) {
            const f32 v = r.f32v();
            m.set(b, v);
        }
        g.resources.masks.push_back(std::move(m));
    }
    const u64 nsm = r.count(4);
    for (u64 i = 0; i < nsm && r.ok(); ++i) {
        StateMachineDef s;
        if (!readStateMachine(r, s)) {
            return parseError("graph state machine");
        }
        g.resources.stateMachines.push_back(std::move(s));
    }
    const u64 ncs = r.count(1);
    for (u64 i = 0; i < ncs && r.ok(); ++i) {
        if (!r.boolv()) {
            g.resources.constraints.push_back(nullptr);
            continue;
        }
        auto stack = std::make_shared<ConstraintStack>();
        const u64 ncd = r.count(100);
        for (u64 k = 0; k < ncd && r.ok(); ++k) {
            stack->add(readConstraint(r));
        }
        if (!doc.skeletons.empty() && r.ok()) {
            if (auto st = stack->compile(*doc.skeletons.front()); !st) {
                return std::unexpected(st.error());
            }
        }
        g.resources.constraints.push_back(std::move(stack));
    }
    const u64 nr = r.varint(), nproc = r.varint(), ncust = r.varint();
    if (nr > r.limits().maxElements || nproc > r.limits().maxElements || ncust > r.limits().maxElements) {
        r.fail();
    }
    if (!r.ok()) {
        return parseError("graph");
    }
    g.resources.retargeters.resize(static_cast<usize>(nr));
    g.resources.procedurals.resize(static_cast<usize>(nproc));
    g.resources.customNodes.resize(static_cast<usize>(ncust));
    return g;
}

// ---- 곡선 · 타임라인 ------------------------------------------------------------------------------------------------
void writeValue(ByteWriter& w, f32 v) {
    w.f32v(v);
}
void writeValue(ByteWriter& w, Vec3 v) {
    w.vec3(v);
}
void readValue(ByteReader& r, f32& v) {
    v = r.f32v();
}
void readValue(ByteReader& r, Vec3& v) {
    v = r.vec3();
}

template <class T>
void writeCurve(ByteWriter& w, const Curve<T>& c) {
    w.u8v(static_cast<u8>(c.preExtrapolation));
    w.u8v(static_cast<u8>(c.postExtrapolation));
    w.varint(c.keyCount());
    for (const Keyframe<T>& k : c.keys()) {
        w.f32v(k.time);
        writeValue(w, k.value);
        writeValue(w, k.inTangent);
        writeValue(w, k.outTangent);
        w.f32v(k.inWeight);
        w.f32v(k.outWeight);
        w.u8v(static_cast<u8>(k.interpolation));
        w.u8v(static_cast<u8>(k.tangentMode));
        w.boolv(k.weighted);
    }
}

template <class T>
Curve<T> readCurve(ByteReader& r) {
    const auto pre = r.enumv<Extrapolation>(5);
    const auto post = r.enumv<Extrapolation>(5);
    const u64 n = r.count(4 + 3 * sizeof(T) + 11);
    std::vector<Keyframe<T>> keys;
    keys.reserve(static_cast<usize>(n));
    for (u64 i = 0; i < n && r.ok(); ++i) {
        Keyframe<T> k;
        k.time = r.f32v();
        readValue(r, k.value);
        readValue(r, k.inTangent);
        readValue(r, k.outTangent);
        k.inWeight = r.f32v();
        k.outWeight = r.f32v();
        k.interpolation = r.enumv<KeyInterpolation>(3);
        k.tangentMode = r.enumv<TangentMode>(4);
        k.weighted = r.boolv();
        if (!keys.empty() && !(k.time > keys.back().time)) {
            r.fail();
        }
        keys.push_back(k);
    }
    Curve<T> c(std::move(keys));
    c.preExtrapolation = pre;
    c.postExtrapolation = post;
    return c;
}

void writeQuatCurve(ByteWriter& w, const QuatCurve& c) {
    w.u8v(static_cast<u8>(c.interpolation()));
    w.u8v(static_cast<u8>(c.preExtrapolation));
    w.u8v(static_cast<u8>(c.postExtrapolation));
    w.varint(c.keyCount());
    for (const QuatKey& k : c.keys()) {
        w.f32v(k.time);
        w.quat(k.value);
    }
}
QuatCurve readQuatCurve(ByteReader& r) {
    QuatCurve c(r.enumv<QuatInterpolation>(4));
    c.preExtrapolation = r.enumv<Extrapolation>(5);
    c.postExtrapolation = r.enumv<Extrapolation>(5);
    const u64 n = r.count(20);
    f32 last = -1e30f;
    for (u64 i = 0; i < n && r.ok(); ++i) {
        const f32 t = r.f32v();
        const Quat q = r.quat();
        if (!(t > last)) {
            r.fail();
        }
        last = t;
        if (r.ok()) {
            c.addKey(t, q);
        }
    }
    return c;
}

void writeTimeline(ByteWriter& w, const TimelineDef& d) {
    w.str(d.name);
    w.f32v(d.duration);
    w.f32v(d.frameRate);
    w.f32v(d.playbackRange.start);
    w.f32v(d.playbackRange.end);
    w.f32v(d.loopRange.start);
    w.f32v(d.loopRange.end);
    w.varint(d.tracks.size());
    for (const TimelineTrackDef& t : d.tracks) {
        w.str(t.name);
        w.u8v(static_cast<u8>(t.kind));
        w.u32v(t.group);
        w.boolv(t.enabled);
        w.boolv(t.muted);
        w.boolv(t.solo);
        w.f32v(t.weight);
        w.u64v(t.target);
        writeCurve(w, t.floatCurve);
        writeCurve(w, t.vec3Curve);
        writeCurve(w, t.scaleCurve);
        writeQuatCurve(w, t.rotationCurve);
        writeEvents(w, t.events);
        w.varint(t.segments.size());
        for (const TimelineSegment& s : t.segments) {
            w.f32v(s.start);
            w.f32v(s.duration);
            w.f32v(s.clipStart);
            w.f32v(s.speed);
            w.f32v(s.sourceDuration);
            w.f32v(s.blendIn);
            w.f32v(s.blendOut);
            w.u64v(s.refId);
            w.str(s.label);
        }
    }
    w.varint(d.groups.size());
    for (const TimelineGroupDef& g : d.groups) {
        w.str(g.name);
        w.u32v(g.parent);
        w.boolv(g.enabled);
        w.boolv(g.muted);
        w.f32v(g.weight);
    }
    w.varint(d.markers.size());
    for (const TimelineMarker& m : d.markers) {
        w.str(m.name);
        w.f32v(m.time);
    }
    w.varint(d.children.size());
    for (const TimelineDef& c : d.children) {
        writeTimeline(w, c);
    }
}

bool readTimeline(ByteReader& r, TimelineDef& d) {
    if (!r.enter()) {
        return false;
    }
    d.name = r.str();
    d.duration = r.f32v();
    d.frameRate = r.f32v();
    d.playbackRange = {r.f32v(), r.f32v()};
    d.loopRange = {r.f32v(), r.f32v()};
    const u64 nt = r.count(40);
    for (u64 i = 0; i < nt && r.ok(); ++i) {
        TimelineTrackDef t;
        t.name = r.str();
        t.kind = r.enumv<TrackKind>(13);
        t.group = r.u32v();
        t.enabled = r.boolv();
        t.muted = r.boolv();
        t.solo = r.boolv();
        t.weight = r.f32v();
        t.target = r.u64v();
        t.floatCurve = readCurve<f32>(r);
        t.vec3Curve = readCurve<Vec3>(r);
        t.scaleCurve = readCurve<Vec3>(r);
        t.rotationCurve = readQuatCurve(r);
        t.events = readEvents(r);
        const u64 ns = r.count(37);
        for (u64 k = 0; k < ns && r.ok(); ++k) {
            TimelineSegment s;
            s.start = r.f32v();
            s.duration = r.f32v();
            s.clipStart = r.f32v();
            s.speed = r.f32v();
            s.sourceDuration = r.f32v();
            s.blendIn = r.f32v();
            s.blendOut = r.f32v();
            s.refId = r.u64v();
            s.label = r.str();
            t.segments.push_back(std::move(s));
        }
        d.tracks.push_back(std::move(t));
    }
    const u64 ng = r.count(12);
    for (u64 i = 0; i < ng && r.ok(); ++i) {
        TimelineGroupDef g;
        g.name = r.str();
        g.parent = r.u32v();
        g.enabled = r.boolv();
        g.muted = r.boolv();
        g.weight = r.f32v();
        d.groups.push_back(std::move(g));
    }
    const u64 nm = r.count(5);
    for (u64 i = 0; i < nm && r.ok(); ++i) {
        std::string name = r.str();
        d.addMarker(std::move(name), r.f32v());
    }
    const u64 nc = r.count(30);
    for (u64 i = 0; i < nc && r.ok(); ++i) {
        TimelineDef c;
        if (!readTimeline(r, c)) {
            break;
        }
        d.children.push_back(std::move(c));
    }
    r.leave();
    return r.ok();
}

void writeRetarget(ByteWriter& w, const RetargetMapDef& d) {
    w.str(d.name);
    w.varint(d.entries.size());
    for (const auto& e : d.entries) {
        w.str(e.target);
        w.str(e.source);
        w.quat(e.rotationOffset);
        w.u8v(static_cast<u8>(e.mode));
    }
    w.str(d.translationBone);
}
RetargetMapDef readRetarget(ByteReader& r) {
    RetargetMapDef d;
    d.name = r.str();
    const u64 n = r.count(19);
    for (u64 i = 0; i < n && r.ok(); ++i) {
        RetargetMapDef::Entry e;
        e.target = r.str();
        e.source = r.str();
        e.rotationOffset = r.quat();
        e.mode = r.enumv<TranslationMode>(3);
        d.entries.push_back(std::move(e));
    }
    d.translationBone = r.str();
    return d;
}

struct Chunk {
    u32 type;
    u16 compression;
    std::vector<u8> payload;
};

} // namespace

// ---- 쓰기 -------------------------------------------------------------------------------------------------------
Result<std::vector<u8>> writeDocument(const AnimationDocument& doc, const WriteOptions& opt) {
    std::vector<Chunk> chunks;
    auto add = [&](u32 type, ByteWriter&& w, u16 comp = kCompressionNone) {
        chunks.push_back({type, comp, std::move(w.buffer())});
    };
    {
        ByteWriter w;
        writeMeta(w, doc.metadata);
        add(kMETA, std::move(w));
    }
    for (const auto& s : doc.skeletons) {
        if (!s) {
            return makeError(ErrorCode::InvalidArgument, "document skeleton is null");
        }
        ByteWriter w;
        writeSkeleton(w, *s);
        add(kSKEL, std::move(w));
    }
    for (const auto& c : doc.clips) {
        if (!c) {
            return makeError(ErrorCode::InvalidArgument, "document clip is null");
        }
        ByteWriter w;
        writeClip(w, *c);
        add(kCLIP, std::move(w));
    }
    for (const auto& c : doc.compressedClips) {
        if (!c) {
            return makeError(ErrorCode::InvalidArgument, "document compressed clip is null");
        }
        ByteWriter w;
        writeCompressed(w, *c);
        add(kCCLP, std::move(w), kCompressionAnimation);
    }
    for (const auto& s : doc.stateMachines) {
        ByteWriter w;
        writeStateMachine(w, s);
        add(kSMDF, std::move(w));
    }
    for (const auto& g : doc.graphs) {
        ByteWriter w;
        if (auto st = writeGraph(w, g, doc); !st) {
            return std::unexpected(st.error());
        }
        add(kGRPH, std::move(w));
    }
    for (const auto& t : doc.timelines) {
        ByteWriter w;
        writeTimeline(w, t);
        add(kTMLN, std::move(w));
    }
    for (const auto& m : doc.retargetMaps) {
        ByteWriter w;
        writeRetarget(w, m);
        add(kRMAP, std::move(w));
    }
    for (const auto& c : doc.curves) {
        ByteWriter w;
        w.str(c.name);
        writeCurve(w, c.curve);
        add(kCURV, std::move(w));
    }

    ByteWriter out;
    out.u32v(kMagic);
    out.u16v(kFormatVersionMajor);
    out.u16v(kFormatVersionMinor);
    out.u32v(kEndianTag);
    out.u32v(kHeaderSize);
    out.u32v(static_cast<u32>(chunks.size()));
    out.u32v(0); // flags
    out.u64v(0); // 파일 크기 (나중에)
    out.u32v((u32{KINETORYTA_VERSION_MAJOR} << 16) | (u32{KINETORYTA_VERSION_MINOR} << 8) | KINETORYTA_VERSION_PATCH);
    out.u32v((u32{KINETORYTA_VERSION_MAJOR} << 8) | KINETORYTA_VERSION_MINOR); // C++ ABI 세대 (정보)
    out.u32v(0); // 청크 표 CRC (나중에)
    for (int i = 0; i < 4; ++i) {
        out.u32v(0);
    }
    out.u32v(0); // 머리 CRC
    const usize tableAt = out.size();
    for (usize i = 0; i < chunks.size() * kEntrySize; ++i) {
        out.u8v(0);
    }
    for (usize i = 0; i < chunks.size(); ++i) {
        out.align(8);
        const usize at = out.size();
        out.bytes(chunks[i].payload);
        const usize e = tableAt + i * kEntrySize;
        out.patchU32(e, chunks[i].type);
        out.buffer()[e + 4] = static_cast<u8>(kChunkVersion);
        out.buffer()[e + 5] = static_cast<u8>(kChunkVersion >> 8);
        out.buffer()[e + 6] = static_cast<u8>(chunks[i].compression);
        out.buffer()[e + 7] = static_cast<u8>(chunks[i].compression >> 8);
        out.patchU64(e + 8, at);
        out.patchU64(e + 16, chunks[i].payload.size());
        out.patchU32(e + 24, opt.includeCrc ? crc32(chunks[i].payload) : 0u);
        out.patchU32(e + 28, 1); // 원소 수 (청크당 객체 하나)
    }
    out.patchU64(24, out.size());
    if (opt.includeCrc) {
        out.patchU32(40, crc32(out.view().subspan(tableAt, chunks.size() * kEntrySize)));
        out.patchU32(60, crc32(out.view().subspan(0, 60)));
    }
    return std::move(out.buffer());
}

// ---- 읽기 -------------------------------------------------------------------------------------------------------
Result<AnimationDocument> readDocument(std::span<const u8> bytes, const ReadOptions& opt, ReadReport* report) {
    ReadReport rep;
    if (bytes.size() > opt.limits.maxFileBytes) {
        return makeError(ErrorCode::OutOfRange, "document exceeds the size limit");
    }
    if (bytes.size() < kHeaderSize) {
        return parseError("header too small");
    }
    ByteReader h(bytes.subspan(0, kHeaderSize), opt.limits);
    if (h.u32v() != kMagic) {
        return makeError(ErrorCode::ParseError, "not a Kinetoryta document (magic)");
    }
    rep.formatMajor = h.u16v();
    rep.formatMinor = h.u16v();
    const u32 endian = h.u32v();
    if (endian != kEndianTag) {
        return makeError(ErrorCode::ParseError, "unexpected endianness tag");
    }
    if (rep.formatMajor != kFormatVersionMajor) {
        return makeError(ErrorCode::VersionMismatch,
                         "unsupported format major version " + std::to_string(rep.formatMajor));
    }
    if (rep.formatMinor > kFormatVersionMinor) {
        rep.warnings.push_back("document written by a newer minor format version; unknown chunks are skipped");
    }
    const u32 headerSize = h.u32v();
    const u32 chunkCount = h.u32v();
    h.u32v(); // flags
    const u64 fileSize = h.u64v();
    rep.writerSdkVersion = h.u32v();
    h.u32v(); // ABI (정보)
    const u32 tableCrc = h.u32v();
    if (headerSize != kHeaderSize || fileSize != bytes.size()) {
        return parseError("header size or file size mismatch");
    }
    const u32 headerCrc = static_cast<u32>(bytes[60]) | (static_cast<u32>(bytes[61]) << 8) |
                          (static_cast<u32>(bytes[62]) << 16) | (static_cast<u32>(bytes[63]) << 24);
    if (opt.verifyCrc && headerCrc != 0 && crc32(bytes.subspan(0, 60)) != headerCrc) {
        return makeError(ErrorCode::ValidationFailed, "header CRC mismatch");
    }
    if (chunkCount > (bytes.size() - kHeaderSize) / kEntrySize) {
        return parseError("chunk count");
    }
    const auto table = bytes.subspan(kHeaderSize, usize{chunkCount} * kEntrySize);
    if (opt.verifyCrc && tableCrc != 0 && crc32(table) != tableCrc) {
        return makeError(ErrorCode::ValidationFailed, "chunk table CRC mismatch");
    }
    struct Entry {
        u32 type;
        u16 version, compression;
        u64 offset, size;
        u32 crc;
    };
    std::vector<Entry> entries;
    ByteReader t(table, opt.limits);
    const u64 dataStart = kHeaderSize + u64{chunkCount} * kEntrySize;
    for (u32 i = 0; i < chunkCount; ++i) {
        Entry e{};
        e.type = t.u32v();
        e.version = t.u16v();
        e.compression = t.u16v();
        e.offset = t.u64v();
        e.size = t.u64v();
        e.crc = t.u32v();
        t.u32v();
        if (e.offset < dataStart || e.offset > bytes.size() || e.size > bytes.size() - e.offset) {
            return parseError("chunk offset/size out of range");
        }
        if (opt.verifyCrc && e.crc != 0 && crc32(bytes.subspan(e.offset, e.size)) != e.crc) {
            return makeError(ErrorCode::ValidationFailed, "chunk CRC mismatch");
        }
        const bool known = e.type == kMETA || e.type == kSKEL || e.type == kCLIP || e.type == kCCLP ||
                           e.type == kSMDF || e.type == kGRPH || e.type == kTMLN || e.type == kRMAP || e.type == kCURV;
        if (!known) {
            rep.warnings.push_back("unknown chunk skipped");
            continue;
        }
        if (e.version > kChunkVersion) {
            return makeError(ErrorCode::Unsupported, "chunk version is newer than this SDK supports");
        }
        const u16 wantComp = e.type == kCCLP ? kCompressionAnimation : kCompressionNone;
        if (e.compression != wantComp) {
            return makeError(ErrorCode::Unsupported, "unsupported chunk compression");
        }
        entries.push_back(e);
    }
    // 참조 순서대로 해독: META · SKEL · CLIP · CCLP · SMDF · GRPH · TMLN · RMAP · CURV
    AnimationDocument doc;
    const u32 order[] = {kMETA, kSKEL, kCLIP, kCCLP, kSMDF, kGRPH, kTMLN, kRMAP, kCURV};
    for (u32 type : order) {
        for (const Entry& e : entries) {
            if (e.type != type) {
                continue;
            }
            ByteReader r(bytes.subspan(e.offset, e.size), opt.limits);
            Status st = ok();
            switch (type) {
            case kMETA: {
                auto m = readMeta(r);
                doc.metadata.insert(doc.metadata.end(), m.begin(), m.end());
                break;
            }
            case kSKEL: {
                auto s = readSkeleton(r);
                if (!s) {
                    return std::unexpected(s.error());
                }
                doc.skeletons.push_back(*s);
                break;
            }
            case kCLIP: {
                auto c = readClip(r);
                if (!c) {
                    return std::unexpected(c.error());
                }
                doc.clips.push_back(*c);
                break;
            }
            case kCCLP: {
                auto c = readCompressed(r);
                if (!c) {
                    return std::unexpected(c.error());
                }
                doc.compressedClips.push_back(*c);
                break;
            }
            case kSMDF: {
                StateMachineDef s;
                if (!readStateMachine(r, s)) {
                    return parseError("state machine");
                }
                doc.stateMachines.push_back(std::move(s));
                break;
            }
            case kGRPH: {
                auto g = readGraph(r, doc);
                if (!g) {
                    return std::unexpected(g.error());
                }
                doc.graphs.push_back(std::move(*g));
                break;
            }
            case kTMLN: {
                TimelineDef tl;
                if (!readTimeline(r, tl)) {
                    return parseError("timeline");
                }
                doc.timelines.push_back(std::move(tl));
                break;
            }
            case kRMAP:
                doc.retargetMaps.push_back(readRetarget(r));
                break;
            case kCURV: {
                NamedCurve c;
                c.name = r.str();
                c.curve = readCurve<f32>(r);
                doc.curves.push_back(std::move(c));
                break;
            }
            default:
                break;
            }
            if (!r.ok()) {
                return parseError("chunk payload");
            }
            if (r.remaining() != 0) {
                return parseError("trailing bytes in chunk");
            }
            (void)st;
        }
    }
    if (report != nullptr) {
        *report = std::move(rep);
    }
    return doc;
}

Status saveDocument(const std::filesystem::path& path, const AnimationDocument& doc, const WriteOptions& opt) {
    auto bytes = writeDocument(doc, opt);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) {
        return makeError(ErrorCode::IoError, "cannot open file for writing", path.string());
    }
    f.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
    if (!f) {
        return makeError(ErrorCode::IoError, "write failed", path.string());
    }
    return ok();
}

Result<AnimationDocument> loadDocument(const std::filesystem::path& path, const ReadOptions& opt, ReadReport* report) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) {
        return makeError(ErrorCode::IoError, "cannot stat file", path.string());
    }
    if (size > opt.limits.maxFileBytes) {
        return makeError(ErrorCode::OutOfRange, "document exceeds the size limit", path.string());
    }
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return makeError(ErrorCode::IoError, "cannot open file", path.string());
    }
    std::vector<u8> bytes(static_cast<usize>(size));
    f.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    if (!f) {
        return makeError(ErrorCode::IoError, "read failed", path.string());
    }
    return readDocument(bytes, opt, report);
}

} // namespace kinetoryta
