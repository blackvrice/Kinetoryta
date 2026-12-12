#pragma once
// SIMD 경로 선택 (Core 모듈). 모든 커널은 스칼라 경로가 기준 구현이다. 그 밖의 경로는
//   (1) 이 바이너리가 그 경로를 컴파일했고 (x64: SSE2 · AVX2, ARM64: NEON)
//   (2) 런타임 CPU 검사 (CPUID + OS 의 AVX 상태 저장 지원 XGETBV) 가 통과할 때만 선택된다.
// 지원하지 않는 명령어는 실행되지 않는다. AVX-512 경로는 아직 없다 ([계획] — ROADMAP 0.11).
//
// 기본 경로 = 지원되는 가장 빠른 경로. 시험 · 벤치마크는 setActiveSimdPath 로 경로를 바꿔 같은 입력을 비교한다.
// 스레드 안전: 조회는 안전. setActiveSimdPath 는 평가가 진행 중이지 않을 때만 부른다 (전역 설정).
//
//   for (SimdPath p : availableSimdPaths()) { setActiveSimdPath(p); run(); }

#include <span>
#include <string_view>

#include <kinetoryta/core/Types.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

enum class SimdPath : u8 { Scalar = 0, Sse2 = 1, Avx2 = 2, Avx512 = 3, Neon = 4 };

struct CpuFeatures {
    bool sse2 = false;
    bool sse41 = false;
    bool avx = false;
    bool avx2 = false;
    bool fma = false;
    bool avx512f = false;
    bool osAvxState = false;   // OS 가 YMM 레지스터를 저장한다 (XGETBV)
    bool osAvx512State = false;
    bool neon = false;
};

[[nodiscard]] const CpuFeatures& cpuFeatures() noexcept;
[[nodiscard]] std::string_view simdPathName(SimdPath path) noexcept;
// 이 바이너리에 컴파일되어 있고 CPU 가 지원하는 경로 (Scalar 가 항상 첫째)
[[nodiscard]] std::span<const SimdPath> availableSimdPaths() noexcept;
[[nodiscard]] bool simdPathAvailable(SimdPath path) noexcept;
[[nodiscard]] SimdPath bestSimdPath() noexcept;
[[nodiscard]] SimdPath activeSimdPath() noexcept;
// 쓸 수 없는 경로면 Unsupported — 바뀌지 않는다
Status setActiveSimdPath(SimdPath path);

// ---- 커널 표 ------------------------------------------------------------------------------------------------
// 포즈 혼합 · 스키닝의 핫 루프. 모든 포인터는 정렬을 요구하지 않는다 (unaligned load).
struct SkinningKernelArgs {
    const f32* positions = nullptr;  // xyz × vertexCount
    const f32* normals = nullptr;    // xyz × vertexCount (nullptr 가능)
    const u16* joints = nullptr;     // 4 × vertexCount
    const f32* weights = nullptr;    // 4 × vertexCount (합 1 이어야 한다 — 정규화는 호출자 몫)
    const f32* palette = nullptr;    // 열 우선 4x4 × paletteSize
    usize vertexCount = 0;
    usize paletteSize = 0;           // joints 범위 검사는 호출자가 미리 한다 (validateInfluences)
    f32* outPositions = nullptr;
    f32* outNormals = nullptr;
};

struct SimdKernels {
    SimdPath path = SimdPath::Scalar;
    // out[i] = a[i] + (b[i] - a[i]) * w
    void (*lerpFloats)(const f32* a, const f32* b, f32 w, f32* out, usize count) = nullptr;
    // 쿼터니언 배열 nlerp (반구 보정 포함): xyzw × count
    void (*nlerpQuats)(const f32* a, const f32* b, f32 w, f32* out, usize count) = nullptr;
    // acc[i] += src[i] * w
    void (*accumulateFloats)(const f32* src, f32 w, f32* acc, usize count) = nullptr;
    // 쿼터니언 가중 누적: ref 반구에 맞춘 뒤 acc += q * w (정규화는 나중에)
    void (*accumulateQuats)(const f32* src, const f32* ref, f32 w, f32* acc, usize count) = nullptr;
    void (*normalizeQuats)(f32* q, usize count) = nullptr;
    // out[i] = a[i] * b[i] (열 우선 4x4 행렬 배열)
    void (*multiplyMatrices)(const f32* a, const f32* b, f32* out, usize count) = nullptr;
    // 4 영향 선형 혼합 스키닝
    void (*skinLinear4)(const SkinningKernelArgs& args) = nullptr;
};

[[nodiscard]] const SimdKernels& simdKernels(SimdPath path) noexcept; // 쓸 수 없는 경로면 스칼라 표
[[nodiscard]] const SimdKernels& activeSimdKernels() noexcept;

} // namespace kinetoryta
