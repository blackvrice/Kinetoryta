#include <kinetoryta/core/Simd.hpp>

#include "simd/Kernels.hpp"

#include <array>
#include <atomic>

#if defined(_M_X64) || defined(__x86_64__)
#define KINETORYTA_X86 1
#if defined(_MSC_VER)
#include <immintrin.h>
#include <intrin.h>
#else
#include <cpuid.h>
#endif
#endif

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {
namespace {

#if defined(KINETORYTA_X86)
void cpuid(int leaf, int sub, int regs[4]) noexcept {
#if defined(_MSC_VER)
    __cpuidex(regs, leaf, sub);
#else
    unsigned a = 0, b = 0, c = 0, d = 0;
    __cpuid_count(static_cast<unsigned>(leaf), static_cast<unsigned>(sub), a, b, c, d);
    regs[0] = static_cast<int>(a);
    regs[1] = static_cast<int>(b);
    regs[2] = static_cast<int>(c);
    regs[3] = static_cast<int>(d);
#endif
}
unsigned long long xgetbv0() noexcept {
#if defined(_MSC_VER)
    return _xgetbv(0);
#else
    unsigned eax = 0, edx = 0;
    __asm__ volatile("xgetbv" : "=a"(eax), "=d"(edx) : "c"(0));
    return (static_cast<unsigned long long>(edx) << 32) | eax;
#endif
}
#endif

CpuFeatures detect() noexcept {
    CpuFeatures f;
#if defined(KINETORYTA_X86)
    int r[4] = {};
    cpuid(0, 0, r);
    const int maxLeaf = r[0];
    if (maxLeaf >= 1) {
        cpuid(1, 0, r);
        f.sse2 = (r[3] & (1 << 26)) != 0;
        f.sse41 = (r[2] & (1 << 19)) != 0;
        f.fma = (r[2] & (1 << 12)) != 0;
        const bool osxsave = (r[2] & (1 << 27)) != 0;
        f.avx = (r[2] & (1 << 28)) != 0;
        if (osxsave) {
            const unsigned long long xcr0 = xgetbv0();
            f.osAvxState = (xcr0 & 0x6) == 0x6;           // XMM + YMM
            f.osAvx512State = (xcr0 & 0xE6) == 0xE6;      // + opmask, ZMM
        }
        if (maxLeaf >= 7) {
            cpuid(7, 0, r);
            f.avx2 = (r[1] & (1 << 5)) != 0;
            f.avx512f = (r[1] & (1 << 16)) != 0;
        }
    }
#elif defined(_M_ARM64) || defined(__aarch64__)
    f.neon = true; // ARMv8-A 의 필수 기능
#endif
    return f;
}

struct PathTable {
    std::array<SimdPath, 5> paths{};
    usize count = 0;
};

PathTable buildPaths() noexcept {
    PathTable t;
    t.paths[t.count++] = SimdPath::Scalar;
    [[maybe_unused]] const CpuFeatures& f = cpuFeatures();
#if defined(KINETORYTA_HAS_SSE2_KERNELS)
    if (f.sse2) {
        t.paths[t.count++] = SimdPath::Sse2;
    }
#endif
#if defined(KINETORYTA_HAS_AVX2_KERNELS)
    if (f.avx && f.avx2 && f.fma && f.osAvxState) {
        t.paths[t.count++] = SimdPath::Avx2;
    }
#endif
#if defined(KINETORYTA_HAS_NEON_KERNELS)
    if (f.neon) {
        t.paths[t.count++] = SimdPath::Neon;
    }
#endif
    return t;
}

const PathTable& paths() noexcept {
    static const PathTable t = buildPaths();
    return t;
}

std::atomic<u8>& activePathStorage() noexcept {
    static std::atomic<u8> p{static_cast<u8>(paths().paths[paths().count - 1])};
    return p;
}

} // namespace

const CpuFeatures& cpuFeatures() noexcept {
    static const CpuFeatures f = detect();
    return f;
}

std::string_view simdPathName(SimdPath path) noexcept {
    switch (path) {
    case SimdPath::Scalar: return "scalar";
    case SimdPath::Sse2: return "sse2";
    case SimdPath::Avx2: return "avx2";
    case SimdPath::Avx512: return "avx512";
    case SimdPath::Neon: return "neon";
    }
    return "unknown";
}

std::span<const SimdPath> availableSimdPaths() noexcept {
    return {paths().paths.data(), paths().count};
}

bool simdPathAvailable(SimdPath path) noexcept {
    for (SimdPath p : availableSimdPaths()) {
        if (p == path) {
            return true;
        }
    }
    return false;
}

SimdPath bestSimdPath() noexcept {
    return paths().paths[paths().count - 1];
}

SimdPath activeSimdPath() noexcept {
    return static_cast<SimdPath>(activePathStorage().load(std::memory_order_relaxed));
}

Status setActiveSimdPath(SimdPath path) {
    if (!simdPathAvailable(path)) {
        return makeError(ErrorCode::Unsupported, "SIMD path not available on this CPU/build",
                         std::string(simdPathName(path)));
    }
    activePathStorage().store(static_cast<u8>(path), std::memory_order_relaxed);
    return {};
}

const SimdKernels& simdKernels(SimdPath path) noexcept {
    if (!simdPathAvailable(path)) {
        return detail::scalarKernels();
    }
    switch (path) {
    case SimdPath::Scalar: return detail::scalarKernels(); // 커널이 없는 빌드에서도 case 가 하나는 있게 (MSVC C4065)
#if defined(KINETORYTA_HAS_SSE2_KERNELS)
    case SimdPath::Sse2: return detail::sse2Kernels();
#endif
#if defined(KINETORYTA_HAS_AVX2_KERNELS)
    case SimdPath::Avx2: return detail::avx2Kernels();
#endif
#if defined(KINETORYTA_HAS_NEON_KERNELS)
    case SimdPath::Neon: return detail::neonKernels();
#endif
    default: return detail::scalarKernels();
    }
}

const SimdKernels& activeSimdKernels() noexcept {
    return simdKernels(activeSimdPath());
}

} // namespace kinetoryta
