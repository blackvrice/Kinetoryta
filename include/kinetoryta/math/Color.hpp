#pragma once
// 색 · 사각형 (Math 모듈) — 속성 애니메이션 · GUI 애니메이션의 값 타입.
// Color 는 선형 또는 sRGB 값을 담을 수 있다 — 어느 공간인지는 호출자가 정한다. 보간은 저장된 공간에서
// 선형이다. 지각적으로 고른 sRGB 보간이 필요하면 lerpColorLinearSpace (sRGB → 선형 → 보간 → sRGB) 를 쓴다.
// 스레드 안전: 값 타입.

#include <kinetoryta/math/Math.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct Color {
    f32 r = 0.f;
    f32 g = 0.f;
    f32 b = 0.f;
    f32 a = 1.f;
    friend constexpr bool operator==(const Color&, const Color&) noexcept = default;
};

[[nodiscard]] constexpr Color lerp(Color a, Color b, f32 t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
[[nodiscard]] f32 srgbToLinear(f32 c) noexcept;
[[nodiscard]] f32 linearToSrgb(f32 c) noexcept;
[[nodiscard]] Color lerpColorLinearSpace(Color srgbA, Color srgbB, f32 t) noexcept;

struct Rect {
    f32 x = 0.f;
    f32 y = 0.f;
    f32 width = 0.f;
    f32 height = 0.f;
    friend constexpr bool operator==(const Rect&, const Rect&) noexcept = default;
};

[[nodiscard]] constexpr Rect lerp(Rect a, Rect b, f32 t) noexcept {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.width + (b.width - a.width) * t,
            a.height + (b.height - a.height) * t};
}

} // namespace kinetoryta
