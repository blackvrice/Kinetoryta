// SSE2 커널 (x64 기준선 — 모든 x64 CPU 가 지원). 결과는 스칼라 경로와 부동소수점 오차 범위에서 같다
// (연산 순서가 달라 비트 단위로 같지는 않다 — docs/DETERMINISM.md).
#include "simd/Kernels.hpp"

#include <emmintrin.h>

#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE::detail {
namespace {

inline __m128 dot4(__m128 a, __m128 b) noexcept {
    __m128 m = _mm_mul_ps(a, b);
    __m128 s = _mm_add_ps(m, _mm_shuffle_ps(m, m, _MM_SHUFFLE(2, 3, 0, 1)));
    return _mm_add_ps(s, _mm_shuffle_ps(s, s, _MM_SHUFFLE(1, 0, 3, 2))); // 모든 칸에 합
}

void lerpFloats(const f32* a, const f32* b, f32 w, f32* out, usize n) {
    const __m128 vw = _mm_set1_ps(w);
    usize i = 0;
    for (; i + 4 <= n; i += 4) {
        const __m128 va = _mm_loadu_ps(a + i);
        const __m128 vb = _mm_loadu_ps(b + i);
        _mm_storeu_ps(out + i, _mm_add_ps(va, _mm_mul_ps(_mm_sub_ps(vb, va), vw)));
    }
    for (; i < n; ++i) {
        out[i] = a[i] + (b[i] - a[i]) * w;
    }
}

inline __m128 normalizeQuat(__m128 r) noexcept {
    const __m128 len2 = dot4(r, r);
    const __m128 zero = _mm_setzero_ps();
    const __m128 isZero = _mm_cmple_ps(len2, zero);
    const __m128 inv = _mm_div_ps(_mm_set1_ps(1.f), _mm_sqrt_ps(_mm_max_ps(len2, _mm_set1_ps(1e-30f))));
    const __m128 n = _mm_mul_ps(r, inv);
    const __m128 identity = _mm_set_ps(1.f, 0.f, 0.f, 0.f);
    return _mm_or_ps(_mm_and_ps(isZero, identity), _mm_andnot_ps(isZero, n));
}

void nlerpQuats(const f32* a, const f32* b, f32 w, f32* out, usize n) {
    const __m128 vw = _mm_set1_ps(w);
    const __m128 signBit = _mm_set1_ps(-0.f);
    for (usize q = 0; q < n; ++q) {
        const __m128 qa = _mm_loadu_ps(a + q * 4);
        __m128 qb = _mm_loadu_ps(b + q * 4);
        const __m128 d = dot4(qa, qb);
        qb = _mm_xor_ps(qb, _mm_and_ps(d, signBit)); // d < 0 이면 부호 반전
        const __m128 r = _mm_add_ps(qa, _mm_mul_ps(_mm_sub_ps(qb, qa), vw));
        _mm_storeu_ps(out + q * 4, normalizeQuat(r));
    }
}

void accumulateFloats(const f32* src, f32 w, f32* acc, usize n) {
    const __m128 vw = _mm_set1_ps(w);
    usize i = 0;
    for (; i + 4 <= n; i += 4) {
        _mm_storeu_ps(acc + i, _mm_add_ps(_mm_loadu_ps(acc + i), _mm_mul_ps(_mm_loadu_ps(src + i), vw)));
    }
    for (; i < n; ++i) {
        acc[i] += src[i] * w;
    }
}

void accumulateQuats(const f32* src, const f32* ref, f32 w, f32* acc, usize n) {
    const __m128 vw = _mm_set1_ps(w);
    const __m128 signBit = _mm_set1_ps(-0.f);
    for (usize q = 0; q < n; ++q) {
        const __m128 s = _mm_loadu_ps(src + q * 4);
        const __m128 d = dot4(s, _mm_loadu_ps(ref + q * 4));
        const __m128 ws = _mm_xor_ps(vw, _mm_and_ps(d, signBit));
        _mm_storeu_ps(acc + q * 4, _mm_add_ps(_mm_loadu_ps(acc + q * 4), _mm_mul_ps(s, ws)));
    }
}

void normalizeQuats(f32* q, usize n) {
    for (usize i = 0; i < n; ++i) {
        _mm_storeu_ps(q + i * 4, normalizeQuat(_mm_loadu_ps(q + i * 4)));
    }
}

void multiplyMatrices(const f32* a, const f32* b, f32* out, usize n) {
    for (usize m = 0; m < n; ++m) {
        const f32* A = a + m * 16;
        const f32* B = b + m * 16;
        const __m128 a0 = _mm_loadu_ps(A), a1 = _mm_loadu_ps(A + 4), a2 = _mm_loadu_ps(A + 8), a3 = _mm_loadu_ps(A + 12);
        for (int c = 0; c < 4; ++c) {
            const f32* bc = B + c * 4;
            __m128 r = _mm_mul_ps(a0, _mm_set1_ps(bc[0]));
            r = _mm_add_ps(r, _mm_mul_ps(a1, _mm_set1_ps(bc[1])));
            r = _mm_add_ps(r, _mm_mul_ps(a2, _mm_set1_ps(bc[2])));
            r = _mm_add_ps(r, _mm_mul_ps(a3, _mm_set1_ps(bc[3])));
            _mm_storeu_ps(out + m * 16 + static_cast<usize>(c) * 4, r);
        }
    }
}

void skinLinear4(const SkinningKernelArgs& a) {
    const __m128 zero = _mm_setzero_ps();
    for (usize v = 0; v < a.vertexCount; ++v) {
        __m128 c0 = zero, c1 = zero, c2 = zero, c3 = zero;
        for (int k = 0; k < 4; ++k) {
            const f32 w = a.weights[v * 4 + static_cast<usize>(k)];
            if (w == 0.f) {
                continue;
            }
            const f32* p = a.palette + static_cast<usize>(a.joints[v * 4 + static_cast<usize>(k)]) * 16;
            const __m128 vw = _mm_set1_ps(w);
            c0 = _mm_add_ps(c0, _mm_mul_ps(_mm_loadu_ps(p), vw));
            c1 = _mm_add_ps(c1, _mm_mul_ps(_mm_loadu_ps(p + 4), vw));
            c2 = _mm_add_ps(c2, _mm_mul_ps(_mm_loadu_ps(p + 8), vw));
            c3 = _mm_add_ps(c3, _mm_mul_ps(_mm_loadu_ps(p + 12), vw));
        }
        const f32* pos = a.positions + v * 3;
        __m128 r = _mm_add_ps(_mm_add_ps(_mm_mul_ps(c0, _mm_set1_ps(pos[0])), _mm_mul_ps(c1, _mm_set1_ps(pos[1]))),
                              _mm_add_ps(_mm_mul_ps(c2, _mm_set1_ps(pos[2])), c3));
        alignas(16) f32 tmp[4];
        _mm_store_ps(tmp, r);
        a.outPositions[v * 3 + 0] = tmp[0];
        a.outPositions[v * 3 + 1] = tmp[1];
        a.outPositions[v * 3 + 2] = tmp[2];
        if (a.normals && a.outNormals) {
            const f32* nrm = a.normals + v * 3;
            __m128 nv = _mm_add_ps(_mm_add_ps(_mm_mul_ps(c0, _mm_set1_ps(nrm[0])), _mm_mul_ps(c1, _mm_set1_ps(nrm[1]))),
                                   _mm_mul_ps(c2, _mm_set1_ps(nrm[2])));
            _mm_store_ps(tmp, nv);
            const f32 len2 = tmp[0] * tmp[0] + tmp[1] * tmp[1] + tmp[2] * tmp[2];
            const f32 inv = len2 > 0.f ? 1.f / std::sqrt(len2) : 0.f;
            a.outNormals[v * 3 + 0] = tmp[0] * inv;
            a.outNormals[v * 3 + 1] = tmp[1] * inv;
            a.outNormals[v * 3 + 2] = tmp[2] * inv;
        }
    }
}

const SimdKernels kTable{SimdPath::Sse2, lerpFloats,     nlerpQuats,       accumulateFloats,
                         accumulateQuats, normalizeQuats, multiplyMatrices, skinLinear4};

} // namespace

const SimdKernels& sse2Kernels() noexcept {
    return kTable;
}

} // namespace kinetoryta::detail
