#pragma once
// 기본 자료형 · 오류 모델 (Core 모듈). Axiontela Base 를 그대로 쓴다 (중복 구현하지 않는다).
//
// - 외부 입력 (파일 · 사용자 데이터 · FFI 인자) 의 실패는 Result<T> / Status 로 돌려준다.
// - 예외를 SDK 밖으로 던지지 않는다. 표준 라이브러리의 std::bad_alloc 만 예외로 남는다 (C ABI 경계에서 잡는다).
// - 프로그래머 오류 (잘못된 인덱스 등 호출 계약 위반) 는 디버그 빌드에서 KINETORYTA_ASSERT 로 잡는다.
//
// 스레드 안전: 값 타입.
//
//   kinetoryta::Status validate(const Skeleton& s);
//   if (auto st = validate(s); !st) { log(st.error().describe()); }

#include <cassert>
#include <cstddef>
#include <cstdint>

#include <axiontela/base/Error.hpp>
#include <axiontela/base/Types.hpp>

#include <kinetoryta/core/Version.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

using axiontela::f32;
using axiontela::f64;
using axiontela::i16;
using axiontela::i32;
using axiontela::i64;
using axiontela::i8;
using axiontela::u16;
using axiontela::u32;
using axiontela::u64;
using axiontela::u8;
using axiontela::usize;

using axiontela::Error;
using axiontela::ErrorCode;
using axiontela::makeError;
using axiontela::Result;
using Status = Result<void>;

[[nodiscard]] inline Status ok() noexcept {
    return {};
}

// 런타임 버전 (헤더와 바이너리가 맞는지 확인할 때)
struct SdkVersion {
    u32 major = 0;
    u32 minor = 0;
    u32 patch = 0;
};
[[nodiscard]] SdkVersion sdkVersion() noexcept;
[[nodiscard]] const char* sdkVersionString() noexcept;
[[nodiscard]] const char* sdkGitCommit() noexcept;

inline constexpr u32 kInvalidIndex = 0xFFFF'FFFFu;

} // namespace kinetoryta

#if defined(NDEBUG)
#define KINETORYTA_ASSERT(cond) ((void)0)
#else
#define KINETORYTA_ASSERT(cond) assert(cond)
#endif
