#include <kinetoryta/skinning/Skinning.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

void SkinInfluencesVar::addVertex(std::span<const u16> j, std::span<const f32> w) {
    const usize n = std::min(j.size(), w.size());
    joints.insert(joints.end(), j.begin(), j.begin() + static_cast<std::ptrdiff_t>(n));
    weights.insert(weights.end(), w.begin(), w.begin() + static_cast<std::ptrdiff_t>(n));
    if (offsets.empty()) {
        offsets.push_back(0);
    }
    offsets.push_back(static_cast<u32>(joints.size()));
}

namespace {

u32 normalizeRange(f32* w, usize n, u16* joints) noexcept {
    f32 sum = 0.f;
    for (usize k = 0; k < n; ++k) {
        if (!(w[k] > 0.f) || !std::isfinite(w[k])) {
            w[k] = 0.f;
        }
        sum += w[k];
    }
    if (sum <= 1e-12f) {
        if (n > 0) {
            w[0] = 1.f;
            if (joints != nullptr) {
                joints[0] = 0;
            }
        }
        return 1;
    }
    const f32 inv = 1.f / sum;
    for (usize k = 0; k < n; ++k) {
        w[k] *= inv;
    }
    return 0;
}

} // namespace

u32 normalizeWeights(std::span<f32> weights, usize perVertex) noexcept {
    if (perVertex == 0) {
        return 0;
    }
    u32 bad = 0;
    for (usize v = 0; v + perVertex <= weights.size(); v += perVertex) {
        bad += normalizeRange(weights.data() + v, perVertex, nullptr);
    }
    return bad;
}

u32 normalizeWeights(SkinInfluencesVar& inf) noexcept {
    u32 bad = 0;
    for (usize v = 0; v < inf.vertexCount(); ++v) {
        const u32 b = inf.offsets[v];
        const u32 e = inf.offsets[v + 1];
        if (e > b) {
            bad += normalizeRange(inf.weights.data() + b, e - b, inf.joints.data() + b);
        } else {
            ++bad;
        }
    }
    return bad;
}

ValidationReport validateInfluences(std::span<const u16> joints, std::span<const f32> weights, usize perVertex,
                                    u32 paletteSize, f32 sumTolerance) {
    ValidationReport r;
    if (perVertex == 0 || joints.size() != weights.size() || weights.size() % perVertex != 0) {
        r.error(kInvalidIndex, "influence arrays have mismatched sizes");
        return r;
    }
    u32 reported = 0;
    for (usize v = 0; v < weights.size() / perVertex && reported < 16; ++v) {
        f32 sum = 0.f;
        for (usize k = 0; k < perVertex; ++k) {
            const usize i = v * perVertex + k;
            const f32 w = weights[i];
            if (!std::isfinite(w) || w < 0.f) {
                r.error(static_cast<u32>(v), "vertex " + std::to_string(v) + ": weight is negative or not finite");
                ++reported;
            }
            if (w > 0.f && joints[i] >= paletteSize) {
                r.error(static_cast<u32>(v), "vertex " + std::to_string(v) + ": joint " + std::to_string(joints[i]) + " out of range");
                ++reported;
            }
            sum += w;
        }
        if (std::abs(sum - 1.f) > sumTolerance) {
            r.warning(static_cast<u32>(v), "vertex " + std::to_string(v) + ": weights sum to " + std::to_string(sum));
            ++reported;
        }
    }
    return r;
}

namespace {

template <usize N>
f32 reduceTo(const SkinInfluencesVar& in, std::vector<u16>& joints, std::vector<f32>& weights) {
    const usize vc = in.vertexCount();
    joints.assign(vc * N, 0);
    weights.assign(vc * N, 0.f);
    f32 worstDropped = 0.f;
    std::vector<std::pair<f32, u16>> tmp;
    for (usize v = 0; v < vc; ++v) {
        tmp.clear();
        f32 total = 0.f;
        for (u32 i = in.offsets[v]; i < in.offsets[v + 1]; ++i) {
            if (in.weights[i] > 0.f) {
                tmp.emplace_back(in.weights[i], in.joints[i]);
                total += in.weights[i];
            }
        }
        std::stable_sort(tmp.begin(), tmp.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        f32 kept = 0.f;
        for (usize k = 0; k < std::min(N, tmp.size()); ++k) {
            joints[v * N + k] = tmp[k].second;
            weights[v * N + k] = tmp[k].first;
            kept += tmp[k].first;
        }
        if (total > 0.f) {
            worstDropped = std::max(worstDropped, (total - kept) / total);
        }
        normalizeRange(weights.data() + v * N, N, joints.data() + v * N);
    }
    return worstDropped;
}

} // namespace

f32 reduceInfluences(const SkinInfluencesVar& in, SkinInfluences4& out) {
    return reduceTo<4>(in, out.joints, out.weights);
}

f32 reduceInfluences(const SkinInfluencesVar& in, SkinInfluences8& out) {
    return reduceTo<8>(in, out.joints, out.weights);
}

void computeSkinningPalette(const Skeleton& skeleton, std::span<const Mat4> model, std::span<Mat4> palette,
                            const SkinBinding* binding) noexcept {
    if (binding == nullptr || binding->jointToBone.empty()) {
        const usize n = std::min({palette.size(), model.size(), usize{skeleton.boneCount()}});
        const auto ib = binding != nullptr && !binding->inverseBind.empty() ? std::span<const Mat4>(binding->inverseBind)
                                                                              : skeleton.inverseBindMatrices();
        activeSimdKernels().multiplyMatrices(&model.data()->columns[0].x, &ib.data()->columns[0].x,
                                             &palette.data()->columns[0].x, std::min(n, ib.size()));
        return;
    }
    const usize n = std::min(palette.size(), binding->jointToBone.size());
    for (usize j = 0; j < n; ++j) {
        const BoneIndex b = binding->jointToBone[j];
        if (b >= model.size()) {
            palette[j] = Mat4::identity();
            continue;
        }
        const Mat4& ib = j < binding->inverseBind.size() ? binding->inverseBind[j] : skeleton.inverseBindMatrices()[b];
        palette[j] = model[b] * ib;
    }
}

namespace {

usize endOf(usize vc, usize begin, usize end) noexcept {
    const usize e = end == 0 ? vc : std::min(end, vc);
    return std::max(e, begin);
}

// 혼합 행렬 (3 행 × 4 열, 열 우선: m[c*3+r]) 로 정점 하나 변환
struct Blended {
    f32 m[12]{};
    void add(const Mat4& p, f32 w) noexcept {
        for (int c = 0; c < 4; ++c) {
            m[c * 3 + 0] += p.columns[static_cast<usize>(c)].x * w;
            m[c * 3 + 1] += p.columns[static_cast<usize>(c)].y * w;
            m[c * 3 + 2] += p.columns[static_cast<usize>(c)].z * w;
        }
    }
    [[nodiscard]] Vec3 point(Vec3 p) const noexcept {
        return {m[0] * p.x + m[3] * p.y + m[6] * p.z + m[9], m[1] * p.x + m[4] * p.y + m[7] * p.z + m[10],
                m[2] * p.x + m[5] * p.y + m[8] * p.z + m[11]};
    }
    [[nodiscard]] Vec3 vector(Vec3 v) const noexcept {
        return {m[0] * v.x + m[3] * v.y + m[6] * v.z, m[1] * v.x + m[4] * v.y + m[7] * v.z,
                m[2] * v.x + m[5] * v.y + m[8] * v.z};
    }
    [[nodiscard]] Vec3 normal(Vec3 n, bool inverseTranspose) const noexcept {
        if (!inverseTranspose) {
            return safeNormalize(vector(n), n);
        }
        // 3x3 의 역전치 = 여인수 행렬 / det (det 부호만 맞으면 정규화로 크기 무관)
        const Vec3 c0{m[0], m[1], m[2]}, c1{m[3], m[4], m[5]}, c2{m[6], m[7], m[8]};
        const Vec3 r0 = cross(c1, c2), r1 = cross(c2, c0), r2 = cross(c0, c1);
        const f32 det = dot(c0, r0);
        const Vec3 o = (r0 * n.x + r1 * n.y + r2 * n.z) * (det < 0.f ? -1.f : 1.f);
        return safeNormalize(o, n);
    }
};

void writeVertex(const Blended& b, const SkinMeshInput& in, const SkinMeshOutput& out, usize v,
                 bool inverseTranspose) noexcept {
    out.positions[v] = b.point(in.positions[v]);
    if (!in.normals.empty() && !out.normals.empty()) {
        out.normals[v] = b.normal(in.normals[v], inverseTranspose);
    }
    if (!in.tangents.empty() && !out.tangents.empty()) {
        const Vec4 t = in.tangents[v];
        const Vec3 d = safeNormalize(b.vector({t.x, t.y, t.z}), {1.f, 0.f, 0.f});
        out.tangents[v] = {d.x, d.y, d.z, t.w};
    }
}

} // namespace

void skinLinear(const SkinMeshInput& in, const SkinInfluences4& inf, std::span<const Mat4> palette,
                const SkinMeshOutput& out, const SkinOptions& options, usize vertexBegin, usize vertexEnd) noexcept {
    const usize vc = std::min({in.positions.size(), inf.vertexCount(), out.positions.size()});
    const usize end = endOf(vc, vertexBegin, vertexEnd);
    if (vertexBegin >= end) {
        return;
    }
    const bool fast = !options.normalsInverseTranspose && in.tangents.empty();
    if (fast) {
        const SimdKernels& k = options.useActivePath ? activeSimdKernels() : simdKernels(options.forcePath);
        SkinningKernelArgs a;
        a.positions = &in.positions[vertexBegin].x;
        a.normals = !in.normals.empty() && !out.normals.empty() ? &in.normals[vertexBegin].x : nullptr;
        a.joints = inf.joints.data() + vertexBegin * 4;
        a.weights = inf.weights.data() + vertexBegin * 4;
        a.palette = &palette.data()->columns[0].x;
        a.paletteSize = palette.size();
        a.vertexCount = end - vertexBegin;
        a.outPositions = &out.positions[vertexBegin].x;
        a.outNormals = a.normals != nullptr ? &out.normals[vertexBegin].x : nullptr;
        k.skinLinear4(a);
        return;
    }
    for (usize v = vertexBegin; v < end; ++v) {
        Blended b;
        for (usize k = 0; k < 4; ++k) {
            const f32 w = inf.weights[v * 4 + k];
            if (w != 0.f) {
                b.add(palette[inf.joints[v * 4 + k]], w);
            }
        }
        writeVertex(b, in, out, v, options.normalsInverseTranspose);
    }
}

void skinLinear(const SkinMeshInput& in, const SkinInfluences8& inf, std::span<const Mat4> palette,
                const SkinMeshOutput& out, usize vertexBegin, usize vertexEnd) noexcept {
    const usize vc = std::min({in.positions.size(), inf.vertexCount(), out.positions.size()});
    const usize end = endOf(vc, vertexBegin, vertexEnd);
    for (usize v = vertexBegin; v < end; ++v) {
        Blended b;
        for (usize k = 0; k < 8; ++k) {
            const f32 w = inf.weights[v * 8 + k];
            if (w != 0.f) {
                b.add(palette[inf.joints[v * 8 + k]], w);
            }
        }
        writeVertex(b, in, out, v, false);
    }
}

void skinLinear(const SkinMeshInput& in, const SkinInfluencesVar& inf, std::span<const Mat4> palette,
                const SkinMeshOutput& out, usize vertexBegin, usize vertexEnd) noexcept {
    const usize vc = std::min({in.positions.size(), inf.vertexCount(), out.positions.size()});
    const usize end = endOf(vc, vertexBegin, vertexEnd);
    for (usize v = vertexBegin; v < end; ++v) {
        Blended b;
        for (u32 i = inf.offsets[v]; i < inf.offsets[v + 1]; ++i) {
            if (inf.weights[i] != 0.f) {
                b.add(palette[inf.joints[i]], inf.weights[i]);
            }
        }
        writeVertex(b, in, out, v, false);
    }
}

void skinLinearParallel(Executor& executor, const SkinMeshInput& in, const SkinInfluences4& inf,
                        std::span<const Mat4> palette, const SkinMeshOutput& out, usize grain) {
    const usize vc = std::min({in.positions.size(), inf.vertexCount(), out.positions.size()});
    executor.parallelFor(vc, grain, [&](usize b, usize e, u32) { skinLinear(in, inf, palette, out, {}, b, e); });
}

// ---- DQS ------------------------------------------------------------------------------------------------------
void buildDualQuatPalette(std::span<const Mat4> palette, DualQuatPalette& out, f32 tol) {
    const usize n = palette.size();
    out.dq.resize(n);
    out.uniformScale.resize(n);
    out.classes.resize(n);
    out.bonesNeedingLinear = 0;
    for (usize i = 0; i < n; ++i) {
        Vec3 t, s;
        Quat r;
        const bool clean = decomposeTrs(palette[i], t, r, s);
        const f32 sx = std::abs(s.x), sy = std::abs(s.y), sz = std::abs(s.z);
        const f32 smax = std::max({sx, sy, sz});
        const bool negative = s.x < 0.f || s.y < 0.f || s.z < 0.f;
        const bool uniform = smax > 0.f && (smax - std::min({sx, sy, sz})) <= tol * smax;
        out.dq[i] = DualQuat::fromRigid(r, t);
        if (!clean || negative || !uniform) {
            out.classes[i] = DqsBoneClass::NeedsLinear;
            out.uniformScale[i] = 1.f;
            ++out.bonesNeedingLinear;
        } else if (std::abs(smax - 1.f) <= tol) {
            out.classes[i] = DqsBoneClass::Rigid;
            out.uniformScale[i] = 1.f;
        } else {
            out.classes[i] = DqsBoneClass::UniformScale;
            out.uniformScale[i] = smax;
        }
    }
}

void skinDualQuat(const SkinMeshInput& in, const SkinInfluences4& inf, const DualQuatPalette& dqp,
                  std::span<const Mat4> palette, const SkinMeshOutput& out, usize vertexBegin,
                  usize vertexEnd) noexcept {
    const usize vc = std::min({in.positions.size(), inf.vertexCount(), out.positions.size()});
    const usize end = endOf(vc, vertexBegin, vertexEnd);
    for (usize v = vertexBegin; v < end; ++v) {
        const u16* j = inf.joints.data() + v * 4;
        const f32* w = inf.weights.data() + v * 4;
        bool linear = false;
        for (usize k = 0; k < 4; ++k) {
            if (w[k] != 0.f && dqp.classes[j[k]] == DqsBoneClass::NeedsLinear) {
                linear = true;
            }
        }
        if (linear) {
            Blended b;
            for (usize k = 0; k < 4; ++k) {
                if (w[k] != 0.f) {
                    b.add(palette[j[k]], w[k]);
                }
            }
            writeVertex(b, in, out, v, false);
            continue;
        }
        // 첫 영향의 반구에 맞춰 더한다
        DualQuat acc{{0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f}};
        f32 scale = 0.f;
        const Quat pivot = dqp.dq[j[0]].real;
        for (usize k = 0; k < 4; ++k) {
            if (w[k] == 0.f) {
                continue;
            }
            const DualQuat& d = dqp.dq[j[k]];
            const f32 ws = dot(pivot, d.real) < 0.f ? -w[k] : w[k];
            acc.real = add(acc.real, d.real * ws);
            acc.dual = add(acc.dual, d.dual * ws);
            scale += dqp.uniformScale[j[k]] * w[k];
        }
        const DualQuat n = normalize(acc);
        const Vec3 p = in.positions[v] * scale;
        out.positions[v] = transformPoint(n, p);
        if (!in.normals.empty() && !out.normals.empty()) {
            out.normals[v] = safeNormalize(transformVector(n, in.normals[v]), in.normals[v]);
        }
        if (!in.tangents.empty() && !out.tangents.empty()) {
            const Vec4 t = in.tangents[v];
            const Vec3 d = safeNormalize(transformVector(n, {t.x, t.y, t.z}), {1.f, 0.f, 0.f});
            out.tangents[v] = {d.x, d.y, d.z, t.w};
        }
    }
}

// ---- GPU ------------------------------------------------------------------------------------------------------
usize gpuPaletteFloatsPerJoint(GpuPaletteLayout layout) noexcept {
    switch (layout) {
    case GpuPaletteLayout::Mat4ColumnMajor:
        return 16;
    case GpuPaletteLayout::Mat3x4RowMajor:
        return 12;
    case GpuPaletteLayout::DualQuat:
        return 8;
    }
    return 16;
}

usize writeGpuPalette(std::span<const Mat4> palette, GpuPaletteLayout layout, std::span<f32> out) noexcept {
    const usize per = gpuPaletteFloatsPerJoint(layout);
    if (out.size() < palette.size() * per) {
        return 0;
    }
    for (usize i = 0; i < palette.size(); ++i) {
        f32* dst = out.data() + i * per;
        switch (layout) {
        case GpuPaletteLayout::Mat4ColumnMajor:
            toColumnMajor(palette[i], dst);
            break;
        case GpuPaletteLayout::Mat3x4RowMajor:
            toRowMajor3x4(palette[i], dst);
            break;
        case GpuPaletteLayout::DualQuat: {
            const DualQuat d = DualQuat::fromMat4(palette[i]);
            const f32 v[8] = {d.real.x, d.real.y, d.real.z, d.real.w, d.dual.x, d.dual.y, d.dual.z, d.dual.w};
            std::memcpy(dst, v, sizeof(v));
            break;
        }
        }
    }
    return palette.size() * per;
}

usize packInfluencesForGpu(const SkinInfluences4& inf, const GpuInfluenceFormat& fmt, std::span<u8> out) noexcept {
    const usize jointBytes = fmt.joints8bit ? 4 : 8;
    const usize weightBytes = fmt.weightsUnorm8 ? 4 : 16;
    const usize stride = jointBytes + weightBytes;
    const usize vc = inf.vertexCount();
    if (out.size() < vc * stride) {
        return 0;
    }
    for (usize v = 0; v < vc; ++v) {
        u8* dst = out.data() + v * stride;
        for (usize k = 0; k < 4; ++k) {
            const u16 j = inf.joints[v * 4 + k];
            if (fmt.joints8bit) {
                if (j > 255) {
                    return 0;
                }
                dst[k] = static_cast<u8>(j);
            } else {
                std::memcpy(dst + k * 2, &j, 2);
            }
        }
        u8* wd = dst + jointBytes;
        if (fmt.weightsUnorm8) {
            // 반올림 후 합이 255 가 되도록 가장 큰 가중치에 오차를 몰아준다
            std::array<i32, 4> q{};
            i32 sum = 0;
            usize big = 0;
            for (usize k = 0; k < 4; ++k) {
                q[k] = static_cast<i32>(std::lround(std::clamp(inf.weights[v * 4 + k], 0.f, 1.f) * 255.f));
                sum += q[k];
                if (inf.weights[v * 4 + k] > inf.weights[v * 4 + big]) {
                    big = k;
                }
            }
            q[big] = std::clamp(q[big] + (255 - sum), 0, 255);
            for (usize k = 0; k < 4; ++k) {
                wd[k] = static_cast<u8>(q[k]);
            }
        } else {
            std::memcpy(wd, inf.weights.data() + v * 4, 16);
        }
    }
    return stride;
}

void reduceInfluenceCount(const SkinInfluences4& in, u32 maxInfluences, SkinInfluences4& out) {
    maxInfluences = std::clamp(maxInfluences, 1u, 4u);
    out.joints = in.joints;
    out.weights = in.weights;
    for (usize v = 0; v < in.vertexCount(); ++v) {
        std::array<std::pair<f32, u16>, 4> t{};
        for (usize k = 0; k < 4; ++k) {
            t[k] = {in.weights[v * 4 + k], in.joints[v * 4 + k]};
        }
        std::stable_sort(t.begin(), t.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (usize k = 0; k < 4; ++k) {
            out.joints[v * 4 + k] = k < maxInfluences ? t[k].second : 0;
            out.weights[v * 4 + k] = k < maxInfluences ? t[k].first : 0.f;
        }
        normalizeRange(out.weights.data() + v * 4, 4, out.joints.data() + v * 4);
    }
}

} // namespace kinetoryta
