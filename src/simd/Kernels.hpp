#pragma once
// SIMD 커널 표 (내부). 경로마다 한 번역 단위 — AVX2 번역 단위만 AVX2 플래그로 컴파일된다.
#include <kinetoryta/core/Simd.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE::detail {

const SimdKernels& scalarKernels() noexcept;
#if defined(KINETORYTA_HAS_SSE2_KERNELS)
const SimdKernels& sse2Kernels() noexcept;
#endif
#if defined(KINETORYTA_HAS_AVX2_KERNELS)
const SimdKernels& avx2Kernels() noexcept;
#endif
#if defined(KINETORYTA_HAS_NEON_KERNELS)
const SimdKernels& neonKernels() noexcept;
#endif

} // namespace kinetoryta::detail
