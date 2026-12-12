#include <kinetoryta/compression/Compression.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

namespace {

constexpr f32 kInvSqrt2 = 0.70710678118654752f;
constexpr u32 kMinVecBits = 1, kMaxVecBits = 24;
constexpr u32 kMinRotBits = 4, kMaxRotBits = 20;
constexpr usize kPadding = 8;

// ---- 비트열 (LSB 먼저, 바이트 순서와 무관) -----------------------------------------------------------------------------
struct BitWriter {
    std::vector<u8>& buf;
    u64 bit = 0;
    void write(u32 value, u32 count) {
        for (u32 i = 0; i < count; ++i, ++bit) {
            const u64 byte = bit >> 3;
            if (byte >= buf.size()) {
                buf.push_back(0);
            }
            if ((value >> i) & 1u) {
                buf[byte] = static_cast<u8>(buf[byte] | (1u << (bit & 7)));
            }
        }
    }
};

inline u32 readBits(const u8* data, u64 bitOffset, u32 count) noexcept {
    const u8* p = data + (bitOffset >> 3);
    const u64 w = static_cast<u64>(p[0]) | (static_cast<u64>(p[1]) << 8) | (static_cast<u64>(p[2]) << 16) |
                  (static_cast<u64>(p[3]) << 24) | (static_cast<u64>(p[4]) << 32);
    return static_cast<u32>((w >> (bitOffset & 7)) & ((u64{1} << count) - 1));
}

inline u32 quantize(f32 v, f32 lo, f32 extent, u32 bits) noexcept {
    const u32 maxQ = (1u << bits) - 1u;
    const f32 t = extent > 0.f ? std::clamp((v - lo) / extent, 0.f, 1.f) : 0.f;
    return static_cast<u32>(std::lround(t * static_cast<f32>(maxQ)));
}

inline f32 dequantize(u32 q, f32 lo, f32 extent, u32 bits) noexcept {
    const u32 maxQ = (1u << bits) - 1u;
    return lo + extent * (static_cast<f32>(q) / static_cast<f32>(maxQ));
}

u32 keyBits(ChannelType t, u32 bits) noexcept {
    return t == ChannelType::Rotation ? 2u + 3u * bits : 3u * bits;
}

// smallest-three
void writeQuat(BitWriter& w, Quat q, u32 bits) {
    const f32 c[4] = {q.x, q.y, q.z, q.w};
    u32 largest = 0;
    for (u32 i = 1; i < 4; ++i) {
        if (std::abs(c[i]) > std::abs(c[largest])) {
            largest = i;
        }
    }
    const f32 sign = c[largest] < 0.f ? -1.f : 1.f;
    w.write(largest, 2);
    for (u32 i = 0; i < 4; ++i) {
        if (i != largest) {
            w.write(quantize(c[i] * sign, -kInvSqrt2, 2.f * kInvSqrt2, bits), bits);
        }
    }
}

Quat readQuat(const u8* data, u64 off, u32 bits) noexcept {
    const u32 largest = readBits(data, off, 2);
    off += 2;
    f32 c[4];
    f32 sum = 0.f;
    for (u32 i = 0; i < 4; ++i) {
        if (i == largest) {
            continue;
        }
        c[i] = dequantize(readBits(data, off, bits), -kInvSqrt2, 2.f * kInvSqrt2, bits);
        off += bits;
        sum += c[i] * c[i];
    }
    c[largest] = std::sqrt(std::max(0.f, 1.f - sum));
    return normalize(Quat{c[0], c[1], c[2], c[3]});
}

// 두 회전 사이 각 (라디안). acos(|dot|) 는 작은 각에서 부동소수 잡음을 크게 키워 (1e-7 → 5e-4 rad) atan2 형을 쓴다
f32 quatAngle(Quat a, Quat b) noexcept {
    const Quat r = Quat{-a.x, -a.y, -a.z, a.w} * b; // a⁻¹ b (단위 사원수)
    const f32 v = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
    return 2.f * std::atan2(v, std::abs(r.w));
}

Vec3 decodeVec(const CompressedChannel& c, const u8* data, u32 key) noexcept {
    const u64 off = c.bitOffset + u64{key} * 3u * c.bits;
    return {dequantize(readBits(data, off, c.bits), c.rangeMin.x, c.rangeExtent.x, c.bits),
            dequantize(readBits(data, off + c.bits, c.bits), c.rangeMin.y, c.rangeExtent.y, c.bits),
            dequantize(readBits(data, off + 2u * c.bits, c.bits), c.rangeMin.z, c.rangeExtent.z, c.bits)};
}

Quat decodeQuat(const CompressedChannel& c, const u8* data, u32 key) noexcept {
    return readQuat(data, c.bitOffset + u64{key} * (2u + 3u * c.bits), c.bits);
}

// 채널의 프레임 f (실수) 를 둘러싼 키 쌍
struct KeyPair {
    u32 a = 0, b = 0;
    f32 alpha = 0.f;
};

KeyPair findKeys(const CompressedChannel& c, std::span<const u16> frames, f32 f, u32* cursor) noexcept {
    const u16* kf = frames.data() + c.firstKey;
    const u32 n = c.keyCount;
    if (n <= 1) {
        return {};
    }
    u32 i = cursor != nullptr ? std::min(*cursor, n - 2) : 0;
    if (!(kf[i] <= f && f <= kf[i + 1])) {
        if (i + 2 < n && kf[i + 1] <= f && f <= kf[i + 2]) {
            ++i; // 순차 재생
        } else {
            // 이진 탐색: f 이하인 마지막 키
            u32 lo = 0, hi = n - 1;
            while (hi - lo > 1) {
                const u32 mid = (lo + hi) / 2;
                if (static_cast<f32>(kf[mid]) <= f) {
                    lo = mid;
                } else {
                    hi = mid;
                }
            }
            i = std::min(lo, n - 2);
        }
    }
    if (cursor != nullptr) {
        *cursor = i;
    }
    const f32 span = static_cast<f32>(kf[i + 1] - kf[i]);
    return {i, i + 1, span > 0.f ? std::clamp((f - kf[i]) / span, 0.f, 1.f) : 0.f};
}

Vec3 sampleVec(const CompressedChannel& c, const CompressedClipData& d, f32 f, u32* cursor) noexcept {
    if (c.kind == ChannelKind::Constant) {
        return {c.constant.x, c.constant.y, c.constant.z};
    }
    const KeyPair k = findKeys(c, d.keyFrames, f, cursor);
    const Vec3 a = decodeVec(c, d.bitstream.data(), k.a);
    if (c.keyCount <= 1) {
        return a;
    }
    return lerp(a, decodeVec(c, d.bitstream.data(), k.b), k.alpha);
}

Quat sampleQuat(const CompressedChannel& c, const CompressedClipData& d, f32 f, u32* cursor) noexcept {
    if (c.kind == ChannelKind::Constant) {
        return {c.constant.x, c.constant.y, c.constant.z, c.constant.w};
    }
    const KeyPair k = findKeys(c, d.keyFrames, f, cursor);
    const Quat a = decodeQuat(c, d.bitstream.data(), k.a);
    if (c.keyCount <= 1) {
        return a;
    }
    return nlerp(a, decodeQuat(c, d.bitstream.data(), k.b), k.alpha); // nlerp 는 반구를 맞춘다
}

// ---- 채널 압축 (오프라인) -----------------------------------------------------------------------------------------
struct RawChannel {
    std::vector<Vec3> v;
    std::vector<Quat> q;
};

f32 errVec(Vec3 a, Vec3 b) noexcept {
    return length(a - b);
}

// 축소: 키 목록 (프레임 번호)
template <class T, class Interp, class Err>
std::vector<u32> reduceKeys(const std::vector<T>& v, f32 tol, bool enabled, Interp interp, Err err) {
    const u32 n = static_cast<u32>(v.size());
    std::vector<u32> keys;
    if (n == 0) {
        return keys;
    }
    keys.push_back(0);
    if (n == 1) {
        return keys;
    }
    if (!enabled) {
        for (u32 i = 1; i < n; ++i) {
            keys.push_back(i);
        }
        return keys;
    }
    u32 anchor = 0;
    u32 j = 2;
    while (j < n) {
        bool ok = true;
        for (u32 m = anchor + 1; m < j && ok; ++m) {
            const f32 t = static_cast<f32>(m - anchor) / static_cast<f32>(j - anchor);
            ok = err(interp(v[anchor], v[j], t), v[m]) <= tol;
        }
        if (!ok) {
            anchor = j - 1;
            keys.push_back(anchor);
        }
        ++j;
    }
    keys.push_back(n - 1);
    return keys;
}

struct ChannelPlan {
    ChannelKind kind = ChannelKind::Rest;
    Vec4 constant{};
    std::vector<u32> keys;
    u32 bits = 0;
    Vec3 lo{}, ext{};
    f32 error = 0.f;
};

ChannelPlan planVec(const std::vector<Vec3>& v, Vec3 rest, bool canRest, f32 tol, bool reduce) {
    ChannelPlan p;
    f32 restErr = 0.f, constErr = 0.f;
    for (const Vec3& x : v) {
        restErr = std::max(restErr, errVec(x, rest));
        constErr = std::max(constErr, errVec(x, v[0]));
    }
    if (canRest && restErr <= tol) {
        p.kind = ChannelKind::Rest;
        p.error = restErr;
        return p;
    }
    if (constErr <= tol || v.size() == 1) {
        p.kind = ChannelKind::Constant;
        p.constant = {v[0].x, v[0].y, v[0].z, 0.f};
        p.error = constErr;
        return p;
    }
    p.kind = ChannelKind::Animated;
    p.keys = reduceKeys(v, tol * 0.5f, reduce, [](Vec3 a, Vec3 b, f32 t) { return lerp(a, b, t); }, errVec);
    Vec3 lo = v[p.keys[0]], hi = lo;
    for (u32 k : p.keys) {
        lo = minv(lo, v[k]);
        hi = maxv(hi, v[k]);
    }
    p.lo = lo;
    p.ext = hi - lo;
    // 가장 작은 비트 수
    for (u32 bits = kMinVecBits; bits <= kMaxVecBits; ++bits) {
        f32 worst = 0.f;
        std::vector<Vec3> qk(p.keys.size());
        for (usize i = 0; i < p.keys.size(); ++i) {
            const Vec3 x = v[p.keys[i]];
            qk[i] = {dequantize(quantize(x.x, lo.x, p.ext.x, bits), lo.x, p.ext.x, bits),
                     dequantize(quantize(x.y, lo.y, p.ext.y, bits), lo.y, p.ext.y, bits),
                     dequantize(quantize(x.z, lo.z, p.ext.z, bits), lo.z, p.ext.z, bits)};
        }
        for (usize i = 0; i + 1 < p.keys.size() && worst <= tol; ++i) {
            for (u32 m = p.keys[i]; m <= p.keys[i + 1]; ++m) {
                const f32 t = static_cast<f32>(m - p.keys[i]) / static_cast<f32>(p.keys[i + 1] - p.keys[i]);
                worst = std::max(worst, errVec(lerp(qk[i], qk[i + 1], t), v[m]));
            }
        }
        p.bits = bits;
        p.error = worst;
        if (worst <= tol) {
            break;
        }
    }
    return p;
}

ChannelPlan planQuat(const std::vector<Quat>& v, Quat rest, bool canRest, f32 tol, bool reduce) {
    ChannelPlan p;
    f32 restErr = 0.f, constErr = 0.f;
    for (const Quat& x : v) {
        restErr = std::max(restErr, quatAngle(x, rest));
        constErr = std::max(constErr, quatAngle(x, v[0]));
    }
    if (canRest && restErr <= tol) {
        p.kind = ChannelKind::Rest;
        p.error = restErr;
        return p;
    }
    if (constErr <= tol || v.size() == 1) {
        p.kind = ChannelKind::Constant;
        p.constant = {v[0].x, v[0].y, v[0].z, v[0].w};
        p.error = constErr;
        return p;
    }
    p.kind = ChannelKind::Animated;
    p.keys = reduceKeys(v, tol * 0.5f, reduce, [](Quat a, Quat b, f32 t) { return nlerp(a, b, t); }, quatAngle);
    for (u32 bits = kMinRotBits; bits <= kMaxRotBits; ++bits) {
        f32 worst = 0.f;
        std::vector<Quat> qk(p.keys.size());
        for (usize i = 0; i < p.keys.size(); ++i) {
            std::vector<u8> tmp;
            BitWriter w{tmp};
            writeQuat(w, v[p.keys[i]], bits);
            tmp.resize(tmp.size() + kPadding, 0);
            qk[i] = readQuat(tmp.data(), 0, bits);
        }
        for (usize i = 0; i + 1 < p.keys.size() && worst <= tol; ++i) {
            for (u32 m = p.keys[i]; m <= p.keys[i + 1]; ++m) {
                const f32 t = static_cast<f32>(m - p.keys[i]) / static_cast<f32>(p.keys[i + 1] - p.keys[i]);
                worst = std::max(worst, quatAngle(nlerp(qk[i], qk[i + 1], t), v[m]));
            }
        }
        p.bits = bits;
        p.error = worst;
        if (worst <= tol) {
            break;
        }
    }
    return p;
}

std::shared_ptr<const AnimationClip> makeShell(const AnimationClip& c) {
    ClipBuilder b(c.name());
    b.setDuration(c.duration())
        .setSampleRate(c.sampleRate())
        .setLooping(c.looping())
        .setAdditive(c.additive())
        .setVersion(c.version())
        .setRotationSampling(c.rotationSampling())
        .setRootMotion(c.rootMotion());
    for (const auto& [k, v] : c.metadata()) {
        b.setMetadata(k, v);
    }
    for (const AnimationEvent& e : c.events().events()) {
        b.addEvent(e);
    }
    for (const ClipMarker& m : c.markers()) {
        b.addMarker(m.name, m.time);
    }
    for (const FloatTrack& f : c.floatTracks()) {
        b.addFloatTrack(f);
    }
    auto r = b.build();
    return r ? *r : nullptr;
}

} // namespace

usize clipKeyBytes(const AnimationClip& clip) noexcept {
    usize b = 0;
    for (const BoneTrack& t : clip.boneTracks()) {
        b += t.translation.size() * (sizeof(f32) + sizeof(Vec3));
        b += t.rotation.size() * (sizeof(f32) + sizeof(Quat));
        b += t.scale.size() * (sizeof(f32) + sizeof(Vec3));
    }
    return b;
}

// ---- 압축 -------------------------------------------------------------------------------------------------------
Result<std::shared_ptr<const CompressedClip>> CompressedClip::compress(const AnimationClip& clip, const Skeleton& sk,
                                                                     const CompressionSettings& st,
                                                                     CompressionStats* stats) {
    const auto start = std::chrono::steady_clock::now();
    if (!(st.translationTolerance > 0.f) || !(st.rotationTolerance > 0.f) || !(st.scaleTolerance > 0.f) ||
        !(st.maxPoseError > 0.f) || !std::isfinite(st.shellDistance)) {
        return makeError(ErrorCode::InvalidArgument, "compression tolerances must be positive");
    }
    const f32 duration = clip.duration();
    if (!(clip.sampleRate() > 0.f) || !std::isfinite(duration) || duration < 0.f) {
        return makeError(ErrorCode::InvalidArgument, "clip sample rate/duration invalid", clip.name());
    }
    const f64 frames = std::ceil(static_cast<f64>(duration) * clip.sampleRate()) + 1.0;
    if (frames > 65535.0) {
        return makeError(ErrorCode::Unsupported, "clip has too many frames for compression (max 65535)", clip.name());
    }
    const u32 frameCount = duration > 0.f ? std::max(2u, static_cast<u32>(frames)) : 1u;
    const f32 rate = frameCount > 1 ? static_cast<f32>(frameCount - 1) / duration : clip.sampleRate();
    auto shell = makeShell(clip);
    if (!shell) {
        return makeError(ErrorCode::InvalidArgument, "could not rebuild clip shell", clip.name());
    }
    // 1) 재샘플링
    const auto tracks = clip.boneTracks();
    std::vector<std::array<RawChannel, 3>> raw(tracks.size());
    std::vector<BoneIndex> bones(tracks.size(), kInvalidIndex);
    for (usize t = 0; t < tracks.size(); ++t) {
        const auto b = sk.findBone(tracks[t].bone);
        bones[t] = b ? *b : kInvalidIndex;
        const Transform rest = clip.additive() || bones[t] == kInvalidIndex ? Transform{} : sk.restPose()[bones[t]];
        for (u32 f = 0; f < frameCount; ++f) {
            const f32 time = std::min(duration, static_cast<f32>(f) / rate);
            const Transform x = sampleBone(tracks[t], time, rest);
            raw[t][0].v.push_back(x.translation);
            Quat q = x.rotation;
            if (!raw[t][1].q.empty() && dot(raw[t][1].q.back(), q) < 0.f) {
                q = Quat{-q.x, -q.y, -q.z, -q.w};
            }
            raw[t][1].q.push_back(q);
            raw[t][2].v.push_back(x.scale);
        }
    }
    std::vector<f32> mult(sk.boneCount() + 1, 1.f); // 뼈별 허용 오차 배율 (마지막 칸: 골격에 없는 뼈)
    std::shared_ptr<CompressedClip> best;
    CompressionStats s;
    s.originalBytes = clipKeyBytes(clip);
    for (u32 iter = 0; iter < std::max(1u, st.maxIterations); ++iter) {
        s.iterations = iter + 1;
        auto out = std::make_shared<CompressedClip>();
        CompressedClipData& d = out->m_data;
        d.frameCount = frameCount;
        d.sampleRate = rate;
        d.shell = shell;
        BitWriter w{d.bitstream};
        s.restChannels = s.constantChannels = s.animatedChannels = 0;
        s.keptKeys = s.totalFrames = 0;
        s.maxTranslationError = s.maxRotationError = 0.f;
        for (usize t = 0; t < tracks.size(); ++t) {
            CompressedTrack ct;
            ct.bone = tracks[t].bone;
            ct.boneId = tracks[t].boneId;
            const BoneIndex b = bones[t];
            const f32 m = mult[b == kInvalidIndex ? sk.boneCount() : b];
            const bool canRest = st.removeRestChannels && b != kInvalidIndex;
            const Transform rest = clip.additive() || b == kInvalidIndex ? Transform{} : sk.restPose()[b];
            const bool hasTrack[3] = {!tracks[t].translation.empty(), !tracks[t].rotation.empty(),
                                      !tracks[t].scale.empty()};
            for (u32 c = 0; c < 3; ++c) {
                CompressedChannel& ch = ct.channels[c];
                if (!hasTrack[c]) {
                    ch.kind = ChannelKind::Rest; // 원래도 트랙이 없다 → out 의 값 유지
                    ++s.restChannels;
                    continue;
                }
                const ChannelType type = static_cast<ChannelType>(c);
                ChannelPlan p = type == ChannelType::Rotation
                                    ? planQuat(raw[t][1].q, rest.rotation, canRest, st.rotationTolerance * m,
                                               st.keyReduction)
                                    : planVec(raw[t][c].v, c == 0 ? rest.translation : rest.scale, canRest,
                                              (c == 0 ? st.translationTolerance : st.scaleTolerance) * m,
                                              st.keyReduction);
                ch.kind = p.kind;
                if (type == ChannelType::Rotation) {
                    s.maxRotationError = std::max(s.maxRotationError, p.error);
                } else if (type == ChannelType::Translation) {
                    s.maxTranslationError = std::max(s.maxTranslationError, p.error);
                }
                if (p.kind == ChannelKind::Rest) {
                    ++s.restChannels;
                    continue;
                }
                if (p.kind == ChannelKind::Constant) {
                    ++s.constantChannels;
                    ch.constant = p.constant;
                    continue;
                }
                ++s.animatedChannels;
                ch.bits = static_cast<u8>(p.bits);
                ch.firstKey = static_cast<u32>(d.keyFrames.size());
                ch.keyCount = static_cast<u32>(p.keys.size());
                ch.bitOffset = w.bit;
                ch.rangeMin = p.lo;
                ch.rangeExtent = p.ext;
                s.keptKeys += p.keys.size();
                s.totalFrames += frameCount;
                for (u32 k : p.keys) {
                    d.keyFrames.push_back(static_cast<u16>(k));
                    if (type == ChannelType::Rotation) {
                        writeQuat(w, raw[t][1].q[k], p.bits);
                    } else {
                        const Vec3 x = raw[t][c].v[k];
                        w.write(quantize(x.x, p.lo.x, p.ext.x, p.bits), p.bits);
                        w.write(quantize(x.y, p.lo.y, p.ext.y, p.bits), p.bits);
                        w.write(quantize(x.z, p.lo.z, p.ext.z, p.bits), p.bits);
                    }
                }
            }
            d.tracks.push_back(std::move(ct));
        }
        d.bitstream.resize((w.bit + 7) / 8 + kPadding, 0);
        best = out;
        // 5) 모델 공간 오차
        std::vector<f32> perBone;
        const CompressionError e = measureCompressionErrorPerBone(clip, *out, sk, st.shellDistance, rate, &perBone);
        s.maxPoseError = e.maxPose;
        if (e.maxPose <= st.maxPoseError || e.worstBone == kInvalidIndex) {
            s.thresholdMet = true;
            break;
        }
        s.thresholdMet = false;
        // 넘는 뼈와 그 조상의 허용 오차를 반으로 (한 반복에 한 번씩)
        std::vector<u8> shrink(sk.boneCount(), 0);
        for (u32 bi = 0; bi < sk.boneCount(); ++bi) {
            if (perBone[bi] > st.maxPoseError) {
                for (BoneIndex x = bi; x != kNoParent && !shrink[x]; x = sk.parent(x)) {
                    shrink[x] = 1;
                }
            }
        }
        for (u32 bi = 0; bi < sk.boneCount(); ++bi) {
            if (shrink[bi]) {
                mult[bi] *= 0.5f;
            }
        }
    }
    const auto end = std::chrono::steady_clock::now();
    s.compressSeconds = std::chrono::duration<f64>(end - start).count();
    s.compressedBytes = best->memoryBytes();
    s.ratio = s.compressedBytes > 0 ? static_cast<f64>(s.originalBytes) / static_cast<f64>(s.compressedBytes) : 0.0;
    if (stats != nullptr) {
        *stats = s;
    }
    return std::shared_ptr<const CompressedClip>(std::move(best));
}

// ---- 검증 · 생성 --------------------------------------------------------------------------------------------------
Result<std::shared_ptr<const CompressedClip>> CompressedClip::fromData(CompressedClipData d) {
    auto bad = [](const char* m) { return makeError(ErrorCode::ValidationFailed, m, "compressed clip"); };
    if (!d.shell) {
        return bad("missing clip shell");
    }
    if (d.frameCount == 0 || d.frameCount > 65535) {
        return bad("frame count out of range");
    }
    if (!(d.sampleRate > 0.f) || !std::isfinite(d.sampleRate)) {
        return bad("sample rate invalid");
    }
    if (d.bitstream.size() < kPadding) {
        return bad("bitstream padding missing");
    }
    const u64 usableBits = static_cast<u64>(d.bitstream.size() - kPadding) * 8u;
    for (const CompressedTrack& t : d.tracks) {
        for (u32 c = 0; c < 3; ++c) {
            const CompressedChannel& ch = t.channels[c];
            const ChannelType type = static_cast<ChannelType>(c);
            switch (ch.kind) {
            case ChannelKind::Rest:
                break;
            case ChannelKind::Constant:
                if (!std::isfinite(ch.constant.x) || !std::isfinite(ch.constant.y) || !std::isfinite(ch.constant.z) ||
                    !std::isfinite(ch.constant.w)) {
                    return bad("constant value not finite");
                }
                break;
            case ChannelKind::Animated: {
                const u32 lo = type == ChannelType::Rotation ? kMinRotBits : kMinVecBits;
                const u32 hi = type == ChannelType::Rotation ? kMaxRotBits : kMaxVecBits;
                if (ch.bits < lo || ch.bits > hi) {
                    return bad("channel bit width out of range");
                }
                if (ch.keyCount < std::min(2u, d.frameCount) ||
                    u64{ch.firstKey} + ch.keyCount > d.keyFrames.size()) {
                    return bad("channel key range invalid");
                }
                const u16* kf = d.keyFrames.data() + ch.firstKey;
                if (kf[0] != 0 || kf[ch.keyCount - 1] != d.frameCount - 1) {
                    return bad("channel keys must span the clip");
                }
                for (u32 k = 1; k < ch.keyCount; ++k) {
                    if (kf[k] <= kf[k - 1]) {
                        return bad("channel keys not strictly increasing");
                    }
                }
                if (ch.bitOffset > usableBits ||
                    u64{ch.keyCount} * keyBits(type, ch.bits) > usableBits - ch.bitOffset) {
                    return bad("channel bits exceed the bitstream");
                }
                if (!isFinite(ch.rangeMin) || !isFinite(ch.rangeExtent) || ch.rangeExtent.x < 0.f ||
                    ch.rangeExtent.y < 0.f || ch.rangeExtent.z < 0.f) {
                    return bad("channel range invalid");
                }
                break;
            }
            default:
                return bad("unknown channel kind");
            }
        }
    }
    auto c = std::make_shared<CompressedClip>();
    c->m_data = std::move(d);
    return std::shared_ptr<const CompressedClip>(std::move(c));
}

usize CompressedClip::memoryBytes() const noexcept {
    usize b = m_data.bitstream.size() + m_data.keyFrames.size() * sizeof(u16);
    b += m_data.tracks.size() * (3 * sizeof(CompressedChannel) + sizeof(NameId));
    return b;
}

std::vector<BoneIndex> CompressedClip::bind(const Skeleton& s) const {
    std::vector<BoneIndex> out;
    out.reserve(m_data.tracks.size());
    for (const CompressedTrack& t : m_data.tracks) {
        const auto b = s.findBone(t.bone);
        out.push_back(b ? *b : kInvalidIndex);
    }
    return out;
}

void CompressedClip::sample(std::span<const BoneIndex> binding, f32 time, Pose& out, CompressedSamplingCache* cache,
                            const BoneMask* lodMask) const noexcept {
    const CompressedClipData& d = m_data;
    const f32 f = std::clamp((std::isfinite(time) ? time : 0.f) * d.sampleRate, 0.f,
                             static_cast<f32>(d.frameCount - 1));
    if (cache != nullptr && cache->cursors.size() != d.tracks.size() * 3) {
        cache->cursors.assign(d.tracks.size() * 3, 0); // 첫 호출만 할당
    }
    const usize n = std::min(binding.size(), d.tracks.size());
    for (usize t = 0; t < n; ++t) {
        const BoneIndex b = binding[t];
        if (b >= out.boneCount() || (lodMask != nullptr && b < lodMask->boneCount() && (*lodMask)[b] <= 0.f)) {
            continue;
        }
        const CompressedTrack& tr = d.tracks[t];
        u32* cur = cache != nullptr ? cache->cursors.data() + t * 3 : nullptr;
        if (tr.channels[0].kind != ChannelKind::Rest) {
            out.translations()[b] = sampleVec(tr.channels[0], d, f, cur);
        }
        if (tr.channels[1].kind != ChannelKind::Rest) {
            out.rotations()[b] = sampleQuat(tr.channels[1], d, f, cur ? cur + 1 : nullptr);
        }
        if (tr.channels[2].kind != ChannelKind::Rest) {
            out.scales()[b] = sampleVec(tr.channels[2], d, f, cur ? cur + 2 : nullptr);
        }
    }
}

Result<std::shared_ptr<const AnimationClip>> CompressedClip::decompress(const Skeleton& /*skeleton*/) const {
    const AnimationClip& sh = *m_data.shell;
    ClipBuilder b(sh.name());
    b.setDuration(sh.duration())
        .setSampleRate(sh.sampleRate())
        .setLooping(sh.looping())
        .setAdditive(sh.additive())
        .setVersion(sh.version())
        .setRotationSampling(sh.rotationSampling())
        .setRootMotion(sh.rootMotion());
    for (const auto& [k, v] : sh.metadata()) {
        b.setMetadata(k, v);
    }
    for (const AnimationEvent& e : sh.events().events()) {
        b.addEvent(e);
    }
    for (const ClipMarker& m : sh.markers()) {
        b.addMarker(m.name, m.time);
    }
    for (const FloatTrack& f : sh.floatTracks()) {
        b.addFloatTrack(f);
    }
    const f32 dur = sh.duration();
    auto timeOf = [&](u32 frame) { return std::min(dur, static_cast<f32>(frame) / m_data.sampleRate); };
    for (const CompressedTrack& t : m_data.tracks) {
        BoneTrack bt;
        bt.bone = t.bone;
        bt.boneId = t.boneId;
        for (u32 c = 0; c < 3; ++c) {
            const CompressedChannel& ch = t.channels[c];
            const ChannelType type = static_cast<ChannelType>(c);
            if (ch.kind == ChannelKind::Rest) {
                continue;
            }
            auto addVec = [&](f32 time, Vec3 v) {
                auto& keys = c == 0 ? bt.translation : bt.scale;
                keys.times.push_back(time);
                keys.values.push_back(v);
            };
            if (ch.kind == ChannelKind::Constant) {
                if (type == ChannelType::Rotation) {
                    bt.rotation.times.push_back(0.f);
                    bt.rotation.values.push_back({ch.constant.x, ch.constant.y, ch.constant.z, ch.constant.w});
                } else {
                    addVec(0.f, {ch.constant.x, ch.constant.y, ch.constant.z});
                }
                continue;
            }
            for (u32 k = 0; k < ch.keyCount; ++k) {
                const f32 time = timeOf(m_data.keyFrames[ch.firstKey + k]);
                if (type == ChannelType::Rotation) {
                    bt.rotation.times.push_back(time);
                    bt.rotation.values.push_back(decodeQuat(ch, m_data.bitstream.data(), k));
                } else {
                    addVec(time, decodeVec(ch, m_data.bitstream.data(), k));
                }
            }
        }
        b.addBoneTrack(std::move(bt));
    }
    return b.build();
}

CompressionError measureCompressionError(const AnimationClip& original, const CompressedClip& compressed,
                                         const Skeleton& sk, f32 shell, f32 sps) {
    return measureCompressionErrorPerBone(original, compressed, sk, shell, sps, nullptr);
}

CompressionError measureCompressionErrorPerBone(const AnimationClip& original, const CompressedClip& compressed,
                                                const Skeleton& sk, f32 shell, f32 sps, std::vector<f32>* perBone) {
    CompressionError e;
    if (perBone != nullptr) {
        perBone->assign(sk.boneCount(), 0.f);
    }
    auto binding = ClipBinding::create(sk, original);
    if (!binding) {
        return e;
    }
    const auto cb = compressed.bind(sk);
    const f32 rate = sps > 0.f ? sps : original.sampleRate() * 2.f;
    const f32 dur = original.duration();
    const u32 n = dur > 0.f ? static_cast<u32>(std::ceil(dur * rate)) + 1 : 1;
    Pose a(sk), b(sk);
    std::vector<Transform> ma(sk.boneCount()), mb(sk.boneCount());
    f64 sum = 0.0;
    u64 count = 0;
    const Vec3 shellPts[3] = {{shell, 0, 0}, {0, shell, 0}, {0, 0, shell}};
    for (u32 i = 0; i < n; ++i) {
        const f32 t = n > 1 ? std::min(dur, static_cast<f32>(i) / rate) : 0.f;
        a.setRest(sk);
        b.setRest(sk);
        if (original.additive()) {
            a.setIdentity();
            b.setIdentity();
        }
        sampleClip(original, **binding, t, a);
        compressed.sample(cb, t, b);
        for (u32 bi = 0; bi < sk.boneCount(); ++bi) {
            e.maxTranslation = std::max(e.maxTranslation, length(a.translations()[bi] - b.translations()[bi]));
            e.maxRotation = std::max(e.maxRotation, quatAngle(a.rotations()[bi], b.rotations()[bi]));
        }
        computeModelTransforms(sk, a, ma);
        computeModelTransforms(sk, b, mb);
        for (u32 bi = 0; bi < sk.boneCount(); ++bi) {
            f32 err = length(ma[bi].translation - mb[bi].translation);
            for (const Vec3& sp : shellPts) {
                err = std::max(err, length(transformPoint(ma[bi], sp) - transformPoint(mb[bi], sp)));
            }
            sum += err;
            ++count;
            if (perBone != nullptr) {
                (*perBone)[bi] = std::max((*perBone)[bi], err);
            }
            if (err > e.maxPose) {
                e.maxPose = err;
                e.worstBone = bi;
                e.worstTime = t;
            }
        }
    }
    e.meanPose = count > 0 ? static_cast<f32>(sum / static_cast<f64>(count)) : 0.f;
    return e;
}

} // namespace kinetoryta
