// AVX2 + FMA 커널. 이 번역 단위만 /arch:AVX2 (-mavx2 -mfma) 로 컴파일된다. 런타임 CPU 검사를 통과했을 때만
// 이 표의 함수가 불린다 (src/core/Simd.cpp). 이 파일 밖에서 AVX 명령이 생기지 않도록 공용 inline 함수를 부르지 않는다.
#include "simd/Kernels.hpp"

#include <immintrin.h>

#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE::detail {
namespace {

void lerpFloats(const f32* a, const f32* b, f32 w, f32* out, usize n) {
    const __m256 vw = _mm256_set1_ps(w);
    usize i = 0;
    for (; i + 8 <= n; i += 8) {
        const __m256 va = _mm256_loadu_ps(a + i);
        const __m256 vb = _mm256_loadu_ps(b + i);
        _mm256_storeu_ps(out + i, _mm256_fmadd_ps(_mm256_sub_ps(vb, va), vw, va));
    }
    for (; i < n; ++i) {
        out[i] = a[i] + (b[i] - a[i]) * w;
    }
}

// 두 쿼터니언 (각 128비트 반쪽) 의 내적을 반쪽마다 모든 칸에
inline __m256 dot4x2(__m256 a, __m256 b) noexcept {
    __m256 m = _mm256_mul_ps(a, b);
    __m256 s = _mm256_add_ps(m, _mm256_shuffle_ps(m, m, _MM_SHUFFLE(2, 3, 0, 1)));
    return _mm256_add_ps(s, _mm256_shuffle_ps(s, s, _MM_SHUFFLE(1, 0, 3, 2)));
}

inline __m256 normalizeQuat2(__m256 r) noexcept {
    const __m256 len2 = dot4x2(r, r);
    const __m256 isZero = _mm256_cmp_ps(len2, _mm256_setzero_ps(), _CMP_LE_OQ);
    const __m256 inv = _mm256_div_ps(_mm256_set1_ps(1.f), _mm256_sqrt_ps(_mm256_max_ps(len2, _mm256_set1_ps(1e-30f))));
    const __m256 identity = _mm256_set_ps(1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f);
    return _mm256_blendv_ps(_mm256_mul_ps(r, inv), identity, isZero);
}

inline void nlerpTail(const f32* qa, const f32* qb, f32 w, f32* out) noexcept {
    const f32 d = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3];
    const f32 s = d < 0.f ? -1.f : 1.f;
    f32 r[4];
    for (int k = 0; k < 4; ++k) {
        r[k] = qa[k] + (qb[k] * s - qa[k]) * w;
    }
    const f32 len2 = r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3];
    if (len2 <= 0.f) {
        out[0] = out[1] = out[2] = 0.f;
        out[3] = 1.f;
        return;
    }
    const f32 inv = 1.f / std::sqrt(len2);
    for (int k = 0; k < 4; ++k) {
        out[k] = r[k] * inv;
    }
}

void nlerpQuats(const f32* a, const f32* b, f32 w, f32* out, usize n) {
    const __m256 vw = _mm256_set1_ps(w);
    const __m256 signBit = _mm256_set1_ps(-0.f);
    usize q = 0;
    for (; q + 2 <= n; q += 2) {
        const __m256 qa = _mm256_loadu_ps(a + q * 4);
        __m256 qb = _mm256_loadu_ps(b + q * 4);
        qb = _mm256_xor_ps(qb, _mm256_and_ps(dot4x2(qa, qb), signBit));
        _mm256_storeu_ps(out + q * 4, normalizeQuat2(_mm256_fmadd_ps(_mm256_sub_ps(qb, qa), vw, qa)));
    }
    for (; q < n; ++q) {
        nlerpTail(a + q * 4, b + q * 4, w, out + q * 4);
    }
}

void accumulateFloats(const f32* src, f32 w, f32* acc, usize n) {
    const __m256 vw = _mm256_set1_ps(w);
    usize i = 0;
    for (; i + 8 <= n; i += 8) {
        _mm256_storeu_ps(acc + i, _mm256_fmadd_ps(_mm256_loadu_ps(src + i), vw, _mm256_loadu_ps(acc + i)));
    }
    for (; i < n; ++i) {
        acc[i] += src[i] * w;
    }
}

void accumulateQuats(const f32* src, const f32* ref, f32 w, f32* acc, usize n) {
    const __m256 vw = _mm256_set1_ps(w);
    const __m256 signBit = _mm256_set1_ps(-0.f);
    usize q = 0;
    for (; q + 2 <= n; q += 2) {
        const __m256 s = _mm256_loadu_ps(src + q * 4);
        const __m256 ws = _mm256_xor_ps(vw, _mm256_and_ps(dot4x2(s, _mm256_loadu_ps(ref + q * 4)), signBit));
        _mm256_storeu_ps(acc + q * 4, _mm256_fmadd_ps(s, ws, _mm256_loadu_ps(acc + q * 4)));
    }
    for (; q < n; ++q) {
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
    usize i = 0;
    for (; i + 2 <= n; i += 2) {
        _mm256_storeu_ps(q + i * 4, normalizeQuat2(_mm256_loadu_ps(q + i * 4)));
    }
    for (; i < n; ++i) {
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
        // A 의 열 쌍을 복제: (a0|a0) …
        const __m256 a0 = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(A));
        const __m256 a1 = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(A + 4));
        const __m256 a2 = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(A + 8));
        const __m256 a3 = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(A + 12));
        for (int c = 0; c < 4; c += 2) {
            const f32* b0 = B + c * 4;
            const f32* b1 = B + (c + 1) * 4;
            __m256 r = _mm256_mul_ps(a0, _mm256_setr_ps(b0[0], b0[0], b0[0], b0[0], b1[0], b1[0], b1[0], b1[0]));
            r = _mm256_fmadd_ps(a1, _mm256_setr_ps(b0[1], b0[1], b0[1], b0[1], b1[1], b1[1], b1[1], b1[1]), r);
            r = _mm256_fmadd_ps(a2, _mm256_setr_ps(b0[2], b0[2], b0[2], b0[2], b1[2], b1[2], b1[2], b1[2]), r);
            r = _mm256_fmadd_ps(a3, _mm256_setr_ps(b0[3], b0[3], b0[3], b0[3], b1[3], b1[3], b1[3], b1[3]), r);
            _mm256_storeu_ps(out + m * 16 + static_cast<usize>(c) * 4, r);
        }
    }
}

void skinLinear4(const SkinningKernelArgs& a) {
    for (usize v = 0; v < a.vertexCount; ++v) {
        __m256 lo = _mm256_setzero_ps(); // 열 0 | 열 1
        __m256 hi = _mm256_setzero_ps(); // 열 2 | 열 3
        for (int k = 0; k < 4; ++k) {
            const f32 w = a.weights[v * 4 + static_cast<usize>(k)];
            if (w == 0.f) {
                continue;
            }
            const f32* p = a.palette + static_cast<usize>(a.joints[v * 4 + static_cast<usize>(k)]) * 16;
            const __m256 vw = _mm256_set1_ps(w);
            lo = _mm256_fmadd_ps(_mm256_loadu_ps(p), vw, lo);
            hi = _mm256_fmadd_ps(_mm256_loadu_ps(p + 8), vw, hi);
        }
        const f32* pos = a.positions + v * 3;
        const __m256 xy = _mm256_setr_ps(pos[0], pos[0], pos[0], pos[0], pos[1], pos[1], pos[1], pos[1]);
        const __m256 z1 = _mm256_setr_ps(pos[2], pos[2], pos[2], pos[2], 1.f, 1.f, 1.f, 1.f);
        const __m256 sum = _mm256_fmadd_ps(lo, xy, _mm256_mul_ps(hi, z1));
        const __m128 r = _mm_add_ps(_mm256_castps256_ps128(sum), _mm256_extractf128_ps(sum, 1));
        alignas(16) f32 tmp[4];
        _mm_store_ps(tmp, r);
        a.outPositions[v * 3 + 0] = tmp[0];
        a.outPositions[v * 3 + 1] = tmp[1];
        a.outPositions[v * 3 + 2] = tmp[2];
        if (a.normals && a.outNormals) {
            const f32* nrm = a.normals + v * 3;
            const __m256 nxy = _mm256_setr_ps(nrm[0], nrm[0], nrm[0], nrm[0], nrm[1], nrm[1], nrm[1], nrm[1]);
            const __m256 nz0 = _mm256_setr_ps(nrm[2], nrm[2], nrm[2], nrm[2], 0.f, 0.f, 0.f, 0.f);
            const __m256 ns = _mm256_fmadd_ps(lo, nxy, _mm256_mul_ps(hi, nz0));
            _mm_store_ps(tmp, _mm_add_ps(_mm256_castps256_ps128(ns), _mm256_extractf128_ps(ns, 1)));
            const f32 len2 = tmp[0] * tmp[0] + tmp[1] * tmp[1] + tmp[2] * tmp[2];
            const f32 inv = len2 > 0.f ? 1.f / std::sqrt(len2) : 0.f;
            a.outNormals[v * 3 + 0] = tmp[0] * inv;
            a.outNormals[v * 3 + 1] = tmp[1] * inv;
            a.outNormals[v * 3 + 2] = tmp[2] * inv;
        }
    }
}

const SimdKernels kTable{SimdPath::Avx2, lerpFloats,     nlerpQuats,       accumulateFloats,
                         accumulateQuats, normalizeQuats, multiplyMatrices, skinLinear4};

} // namespace

const SimdKernels& avx2Kernels() noexcept {
    return kTable;
}

} // namespace kinetoryta::detail
