#pragma once
// 이름 식별자 (Core 모듈). 런타임 비교는 32비트 해시로, 원래 문자열은 정의 데이터에만 둔다.
// 해시 = FNV-1a 32 (★ 동결 — 파일 형식과 C ABI 가 이 값을 싣는다. 바꾸지 않는다).
// 스레드 안전: 값 타입 · constexpr.
//
//   constexpr NameId footstep = NameId::of("Footstep");
//   if (event.name == footstep) { ... }

#include <string_view>

#include <kinetoryta/core/Types.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

[[nodiscard]] constexpr u32 hashName(std::string_view s) noexcept {
    u32 h = 2166136261u;
    for (char c : s) {
        h ^= static_cast<u8>(c);
        h *= 16777619u;
    }
    return h;
}

struct NameId {
    u32 value = 0; // 0 = 이름 없음 (빈 문자열의 해시는 0 이 아니므로 구분된다)

    [[nodiscard]] static constexpr NameId of(std::string_view s) noexcept { return NameId{hashName(s)}; }
    [[nodiscard]] constexpr bool valid() const noexcept { return value != 0; }
    friend constexpr bool operator==(NameId, NameId) noexcept = default;
    friend constexpr auto operator<=>(NameId, NameId) noexcept = default;
};

} // namespace kinetoryta
