// ARM NEON 커널 (AArch64). ARM64 빌드에서만 컴파일된다.
// [미검증] 이 저장소의 개발 환경 (Windows x64) 에서는 컴파일 · 실행하지 못했다 — CI 의 ARM64 러너가 검증 대상
// (ROADMAP 의 플랫폼 표).
#include "simd/Kernels.hpp"

#include <arm_neon.h>

#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE::detail {
namespace {

inline float32x4_t dot4(float32x4_t a, float32x4_t b) noexcept {
    return vdupq_n_f32(vaddvq_f32(vmulq_f32(a, b)));
}

void lerpFloats(const f32* a, const f32* b, f32 w, f32* out, usize n) {
    const float32x4_t vw = vdupq_n_f32(w);
    usize i = 0;
    for (; i + 4 <= n; i += 4) {
        const float32x4_t va = vld1q_f32(a + i);
        const float32x4_t vb = vld1q_f32(b + i);
        vst1q_f32(out + i, vmlaq_f32(va, vsubq_f32(vb, va), vw));
    }
    for (; i < n; ++i) {
        out[i] = a[i] + (b[i] - a[i]) * w;
    }
}

inline float32x4_t normalizeQuat(float32x4_t r) noexcept {
    const f32 len2 = vaddvq_f32(vmulq_f32(r, r));
    if (len2 <= 0.f) {
        const float identity[4] = {0.f, 0.f, 0.f, 1.f};
        return vld1q_f32(identity);
    }
    return vmulq_n_f32(r, 1.f / std::sqrt(len2));
}

void nlerpQuats(const f32* a, const f32* b, f32 w, f32* out, usize n) {
    const float32x4_t vw = vdupq_n_f32(w);
    for (usize q = 0; q < n; ++q) {
        const float32x4_t qa = vld1q_f32(a + q * 4);
        float32x4_t qb = vld1q_f32(b + q * 4);
        if (vgetq_lane_f32(dot4(qa, qb), 0) < 0.f) {
            qb = vnegq_f32(qb);
        }
        vst1q_f32(out + q * 4, normalizeQuat(vmlaq_f32(qa, vsubq_f32(qb, qa), vw)));
    }
}

void accumulateFloats(const f32* src, f32 w, f32* acc, usize n) {
    const float32x4_t vw = vdupq_n_f32(w);
    usize i = 0;
    for (; i + 4 <= n; i += 4) {
        vst1q_f32(acc + i, vmlaq_f32(vld1q_f32(acc + i), vld1q_f32(src + i), vw));
    }
    for (; i < n; ++i) {
        acc[i] += src[i] * w;
    }
}

void accumulateQuats(const f32* src, const f32* ref, f32 w, f32* acc, usize n) {
    for (usize q = 0; q < n; ++q) {
        const float32x4_t s = vld1q_f32(src + q * 4);
        const f32 d = vaddvq_f32(vmulq_f32(s, vld1q_f32(ref + q * 4)));
        vst1q_f32(acc + q * 4, vmlaq_n_f32(vld1q_f32(acc + q * 4), s, d < 0.f ? -w : w));
    }
}

void normalizeQuats(f32* q, usize n) {
    for (usize i = 0; i < n; ++i) {
        vst1q_f32(q + i * 4, normalizeQuat(vld1q_f32(q + i * 4)));
    }
}

void multiplyMatrices(const f32* a, const f32* b, f32* out, usize n) {
    for (usize m = 0; m < n; ++m) {
        const f32* A = a + m * 16;
        const f32* B = b + m * 16;
        const float32x4_t a0 = vld1q_f32(A), a1 = vld1q_f32(A + 4), a2 = vld1q_f32(A + 8), a3 = vld1q_f32(A + 12);
        for (int c = 0; c < 4; ++c) {
            const float32x4_t bc = vld1q_f32(B + c * 4);
            float32x4_t r = vmulq_laneq_f32(a0, bc, 0);
            r = vfmaq_laneq_f32(r, a1, bc, 1);
            r = vfmaq_laneq_f32(r, a2, bc, 2);
            r = vfmaq_laneq_f32(r, a3, bc, 3);
            vst1q_f32(out + m * 16 + static_cast<usize>(c) * 4, r);
        }
    }
}

void skinLinear4(const SkinningKernelArgs& a) {
    for (usize v = 0; v < a.vertexCount; ++v) {
        float32x4_t c0 = vdupq_n_f32(0.f), c1 = c0, c2 = c0, c3 = c0;
        for (int k = 0; k < 4; ++k) {
            const f32 w = a.weights[v * 4 + static_cast<usize>(k)];
            if (w == 0.f) {
                continue;
            }
            const f32* p = a.palette + static_cast<usize>(a.joints[v * 4 + static_cast<usize>(k)]) * 16;
            c0 = vmlaq_n_f32(c0, vld1q_f32(p), w);
            c1 = vmlaq_n_f32(c1, vld1q_f32(p + 4), w);
            c2 = vmlaq_n_f32(c2, vld1q_f32(p + 8), w);
            c3 = vmlaq_n_f32(c3, vld1q_f32(p + 12), w);
        }
        const f32* pos = a.positions + v * 3;
        float32x4_t r = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(c3, c0, pos[0]), c1, pos[1]), c2, pos[2]);
        a.outPositions[v * 3 + 0] = vgetq_lane_f32(r, 0);
        a.outPositions[v * 3 + 1] = vgetq_lane_f32(r, 1);
        a.outPositions[v * 3 + 2] = vgetq_lane_f32(r, 2);
        if (a.normals && a.outNormals) {
            const f32* nrm = a.normals + v * 3;
            float32x4_t nv = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(c0, nrm[0]), c1, nrm[1]), c2, nrm[2]);
            const f32 x = vgetq_lane_f32(nv, 0), y = vgetq_lane_f32(nv, 1), z = vgetq_lane_f32(nv, 2);
            const f32 len2 = x * x + y * y + z * z;
            const f32 inv = len2 > 0.f ? 1.f / std::sqrt(len2) : 0.f;
            a.outNormals[v * 3 + 0] = x * inv;
            a.outNormals[v * 3 + 1] = y * inv;
            a.outNormals[v * 3 + 2] = z * inv;
        }
    }
}

const SimdKernels kTable{SimdPath::Neon, lerpFloats,     nlerpQuats,       accumulateFloats,
                         accumulateQuats, normalizeQuats, multiplyMatrices, skinLinear4};

} // namespace

const SimdKernels& neonKernels() noexcept {
    return kTable;
}

} // namespace kinetoryta::detail
