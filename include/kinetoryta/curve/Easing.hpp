#pragma once
// 이징 함수 (Curve 모듈). 입력 · 출력 t ∈ [0, 1] (Elastic · Back 은 출력이 범위를 잠시 넘는다).
// Penner 식 이징 + CSS 의 cubic-bezier() · steps() 와 같은 의미의 이징 + 사용자 정의 함수.
// 스레드 안전: 순수 함수 · 값 타입.
//
//   f32 v = ease(Easing::CubicOut, t);
//   Ease e = Ease::cubicBezier(0.25f, 0.1f, 0.25f, 1.f);   // CSS "ease"
//   f32 w = e(t);

#include <kinetoryta/core/Types.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

enum class Easing : u8 {
    Linear,
    EaseIn,    // CSS ease-in      = cubic-bezier(0.42, 0, 1, 1)
    EaseOut,   // CSS ease-out     = cubic-bezier(0, 0, 0.58, 1)
    EaseInOut, // CSS ease-in-out  = cubic-bezier(0.42, 0, 0.58, 1)
    QuadIn, QuadOut, QuadInOut,
    CubicIn, CubicOut, CubicInOut,
    QuartIn, QuartOut, QuartInOut,
    QuintIn, QuintOut, QuintInOut,
    SineIn, SineOut, SineInOut,
    ExpoIn, ExpoOut, ExpoInOut,
    CircIn, CircOut, CircInOut,
    ElasticIn, ElasticOut, ElasticInOut,
    BounceIn, BounceOut, BounceInOut,
    BackIn, BackOut, BackInOut,
    Smoothstep,
    Count
};

[[nodiscard]] f32 ease(Easing e, f32 t) noexcept;
[[nodiscard]] const char* easingName(Easing e) noexcept;

// CSS cubic-bezier(x1, y1, x2, y2): x 를 뉴턴 + 이분법으로 풀어 y 를 돌려준다. x1 · x2 는 [0, 1] 로 자른다.
struct CubicBezierEase {
    f32 x1 = 0.25f, y1 = 0.1f, x2 = 0.25f, y2 = 1.f;
    [[nodiscard]] f32 operator()(f32 t) const noexcept;
};

// CSS steps(n, position)
enum class StepPosition : u8 { JumpEnd, JumpStart, JumpNone, JumpBoth };
struct StepsEase {
    u32 steps = 1;
    StepPosition position = StepPosition::JumpEnd;
    [[nodiscard]] f32 operator()(f32 t) const noexcept;
};

// 이징 값 — 미리 정의 · 베지어 · 계단 · 사용자 함수 (함수 포인터 + 문맥)
class Ease {
public:
    using Fn = f32 (*)(f32 t, const void* context);

    constexpr Ease() noexcept = default;
    constexpr Ease(Easing e) noexcept : m_kind(Kind::Preset), m_preset(e) {} // NOLINT(google-explicit-constructor)
    [[nodiscard]] static constexpr Ease cubicBezier(f32 x1, f32 y1, f32 x2, f32 y2) noexcept {
        Ease e;
        e.m_kind = Kind::Bezier;
        e.m_bezier = {x1, y1, x2, y2};
        return e;
    }
    [[nodiscard]] static constexpr Ease steps(u32 n, StepPosition p = StepPosition::JumpEnd) noexcept {
        Ease e;
        e.m_kind = Kind::Steps;
        e.m_steps = {n, p};
        return e;
    }
    // context 의 수명은 호출자가 보장한다
    [[nodiscard]] static constexpr Ease custom(Fn fn, const void* context = nullptr) noexcept {
        Ease e;
        e.m_kind = Kind::Custom;
        e.m_fn = fn;
        e.m_context = context;
        return e;
    }

    [[nodiscard]] f32 operator()(f32 t) const noexcept;

    // 직렬화용 설명. Custom 은 함수 포인터라 저장할 수 없다 (isCustom 으로 확인)
    [[nodiscard]] constexpr bool isPreset() const noexcept { return m_kind == Kind::Preset; }
    [[nodiscard]] constexpr bool isBezier() const noexcept { return m_kind == Kind::Bezier; }
    [[nodiscard]] constexpr bool isSteps() const noexcept { return m_kind == Kind::Steps; }
    [[nodiscard]] constexpr bool isCustom() const noexcept { return m_kind == Kind::Custom; }
    [[nodiscard]] constexpr Easing preset() const noexcept { return m_preset; }
    [[nodiscard]] constexpr const CubicBezierEase& bezier() const noexcept { return m_bezier; }
    [[nodiscard]] constexpr const StepsEase& stepsDescription() const noexcept { return m_steps; }

private:
    enum class Kind : u8 { Preset, Bezier, Steps, Custom };
    Kind m_kind = Kind::Preset;
    Easing m_preset = Easing::Linear;
    CubicBezierEase m_bezier{};
    StepsEase m_steps{};
    Fn m_fn = nullptr;
    const void* m_context = nullptr;
};

} // namespace kinetoryta
