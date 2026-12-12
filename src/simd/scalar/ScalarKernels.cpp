// 스칼라 기준 커널 — 다른 경로의 정답. 시험 (test_simd) 이 모든 경로를 이 결과와 비교한다.
#include "simd/Kernels.hpp"

#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE::detail {
namespace {

void lerpFloats(const f32* a, const f32* b, f32 w, f32* out, usize n) {
    for (usize i = 0; i < n; ++i) {
        out[i] = a[i] + (b[i] - a[i]) * w;
    }
}

void nlerpQuats(const f32* a, const f32* b, f32 w, f32* out, usize n) {
    for (usize q = 0; q < n; ++q) {
        const f32* qa = a + q * 4;
        const f32* qb = b + q * 4;
        const f32 d = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3];
        const f32 s = d < 0.f ? -1.f : 1.f;
        f32 r[4];
        for (int k = 0; k < 4; ++k) {
            r[k] = qa[k] + (qb[k] * s - qa[k]) * w;
        }
        const f32 len2 = r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3];
        const f32 inv = len2 > 0.f ? 1.f / std::sqrt(len2) : 0.f;
        for (int k = 0; k < 4; ++k) {
            out[q * 4 + static_cast<usize>(k)] = r[k] * inv;
        }
        if (len2 <= 0.f) {
            out[q * 4 + 3] = 1.f;
        }
    }
}

void accumulateFloats(const f32* src, f32 w, f32* acc, usize n) {
    for (usize i = 0; i < n; ++i) {
        acc[i] += src[i] * w;
    }
}

void accumulateQuats(const f32* src, const f32* ref, f32 w, f32* acc, usize n) {
    for (usize q = 0; q < n; ++q) {
        const f32* s = src + q * 4;
        const f32* r = ref + q * 4;
        const f32 d = s[0] * r[0] + s[1] * r[1] + s[2] * r[2] + s[3] * r[3];
        const f32 ws = d < 0.f ? -w : w;
        for (int k = 0; k < 4; ++k) {
            acc[q * 4 + static_cast<usize>(k)] += s[k] * ws;
        }
    }
}

void normalizeQuats(f32* q, usize n) {
    for (usize i = 0; i < n; ++i) {
        f32* p = q + i * 4;
        const f32 len2 = p[0] * p[0] + p[1] * p[1] + p[2] * p[2] + p[3] * p[3];
        if (len2 <= 0.f) {
            p[0] = p[1] = p[2] = 0.f;
            p[3] = 1.f;
            continue;
        }
        const f32 inv = 1.f / std::sqrt(len2);
        for (int k = 0; k < 4; ++k) {
            p[k] *= inv;
        }
    }
}

void multiplyMatrices(const f32* a, const f32* b, f32* out, usize n) {
    for (usize m = 0; m < n; ++m) {
        const f32* A = a + m * 16;
        const f32* B = b + m * 16;
        f32* O = out + m * 16;
        for (int c = 0; c < 4; ++c) {
            for (int r = 0; r < 4; ++r) {
                O[c * 4 + r] = A[0 * 4 + r] * B[c * 4 + 0] + A[1 * 4 + r] * B[c * 4 + 1] + A[2 * 4 + r] * B[c * 4 + 2] +
                               A[3 * 4 + r] * B[c * 4 + 3];
            }
        }
    }
}

void skinLinear4(const SkinningKernelArgs& a) {
    for (usize v = 0; v < a.vertexCount; ++v) {
        f32 m[12] = {}; // 혼합된 행렬의 첫 세 행 (열 우선 4열 × xyz)
        for (int k = 0; k < 4; ++k) {
            const f32 w = a.weights[v * 4 + static_cast<usize>(k)];
            if (w == 0.f) {
                continue;
            }
            const f32* p = a.palette + static_cast<usize>(a.joints[v * 4 + static_cast<usize>(k)]) * 16;
            for (int c = 0; c < 4; ++c) {
                m[c * 3 + 0] += p[c * 4 + 0] * w;
                m[c * 3 + 1] += p[c * 4 + 1] * w;
                m[c * 3 + 2] += p[c * 4 + 2] * w;
            }
        }
        const f32* pos = a.positions + v * 3;
        for (int r = 0; r < 3; ++r) {
            a.outPositions[v * 3 + static_cast<usize>(r)] = m[0 + r] * pos[0] + m[3 + r] * pos[1] + m[6 + r] * pos[2] + m[9 + r];
        }
        if (a.normals && a.outNormals) {
            const f32* nrm = a.normals + v * 3;
            f32 o[3];
            for (int r = 0; r < 3; ++r) {
                o[r] = m[0 + r] * nrm[0] + m[3 + r] * nrm[1] + m[6 + r] * nrm[2];
            }
            const f32 len2 = o[0] * o[0] + o[1] * o[1] + o[2] * o[2];
            const f32 inv = len2 > 0.f ? 1.f / std::sqrt(len2) : 0.f;
            for (int r = 0; r < 3; ++r) {
                a.outNormals[v * 3 + static_cast<usize>(r)] = o[r] * inv;
            }
        }
    }
}

const SimdKernels kTable{SimdPath::Scalar, lerpFloats,     nlerpQuats,       accumulateFloats,
                         accumulateQuats,  normalizeQuats, multiplyMatrices, skinLinear4};

} // namespace

const SimdKernels& scalarKernels() noexcept {
    return kTable;
}

} // namespace kinetoryta::detail
