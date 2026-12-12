#include <kinetoryta/curve/Easing.hpp>
#include <kinetoryta/math/Math.hpp>

#include <algorithm>
#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {
namespace {

f32 bounceOut(f32 t) noexcept {
    constexpr f32 n1 = 7.5625f, d1 = 2.75f;
    if (t < 1.f / d1) {
        return n1 * t * t;
    }
    if (t < 2.f / d1) {
        t -= 1.5f / d1;
        return n1 * t * t + 0.75f;
    }
    if (t < 2.5f / d1) {
        t -= 2.25f / d1;
        return n1 * t * t + 0.9375f;
    }
    t -= 2.625f / d1;
    return n1 * t * t + 0.984375f;
}

f32 bezierComponent(f32 a, f32 b, f32 u) noexcept {
    // B(u) = 3(1-u)^2 u a + 3(1-u) u^2 b + u^3
    const f32 v = 1.f - u;
    return 3.f * v * v * u * a + 3.f * v * u * u * b + u * u * u;
}
f32 bezierDerivative(f32 a, f32 b, f32 u) noexcept {
    const f32 v = 1.f - u;
    return 3.f * v * v * a + 6.f * v * u * (b - a) + 3.f * u * u * (1.f - b);
}

} // namespace

f32 ease(Easing e, f32 t) noexcept {
    t = clamp01(t);
    constexpr f32 c1 = 1.70158f, c2 = c1 * 1.525f, c3 = c1 + 1.f;
    constexpr f32 c4 = kTwoPi / 3.f, c5 = kTwoPi / 4.5f;
    switch (e) {
    case Easing::Linear: return t;
    case Easing::EaseIn: return CubicBezierEase{0.42f, 0.f, 1.f, 1.f}(t);
    case Easing::EaseOut: return CubicBezierEase{0.f, 0.f, 0.58f, 1.f}(t);
    case Easing::EaseInOut: return CubicBezierEase{0.42f, 0.f, 0.58f, 1.f}(t);
    case Easing::QuadIn: return t * t;
    case Easing::QuadOut: return 1.f - (1.f - t) * (1.f - t);
    case Easing::QuadInOut: return t < 0.5f ? 2.f * t * t : 1.f - std::pow(-2.f * t + 2.f, 2.f) * 0.5f;
    case Easing::CubicIn: return t * t * t;
    case Easing::CubicOut: return 1.f - std::pow(1.f - t, 3.f);
    case Easing::CubicInOut: return t < 0.5f ? 4.f * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 3.f) * 0.5f;
    case Easing::QuartIn: return t * t * t * t;
    case Easing::QuartOut: return 1.f - std::pow(1.f - t, 4.f);
    case Easing::QuartInOut: return t < 0.5f ? 8.f * t * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 4.f) * 0.5f;
    case Easing::QuintIn: return t * t * t * t * t;
    case Easing::QuintOut: return 1.f - std::pow(1.f - t, 5.f);
    case Easing::QuintInOut: return t < 0.5f ? 16.f * t * t * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 5.f) * 0.5f;
    case Easing::SineIn: return 1.f - std::cos(t * kHalfPi);
    case Easing::SineOut: return std::sin(t * kHalfPi);
    case Easing::SineInOut: return -(std::cos(kPi * t) - 1.f) * 0.5f;
    case Easing::ExpoIn: return t == 0.f ? 0.f : std::pow(2.f, 10.f * t - 10.f);
    case Easing::ExpoOut: return t == 1.f ? 1.f : 1.f - std::pow(2.f, -10.f * t);
    case Easing::ExpoInOut:
        if (t == 0.f || t == 1.f) {
            return t;
        }
        return t < 0.5f ? std::pow(2.f, 20.f * t - 10.f) * 0.5f : (2.f - std::pow(2.f, -20.f * t + 10.f)) * 0.5f;
    case Easing::CircIn: return 1.f - std::sqrt(1.f - t * t);
    case Easing::CircOut: return std::sqrt(1.f - (t - 1.f) * (t - 1.f));
    case Easing::CircInOut:
        return t < 0.5f ? (1.f - std::sqrt(1.f - 4.f * t * t)) * 0.5f
                        : (std::sqrt(1.f - std::pow(-2.f * t + 2.f, 2.f)) + 1.f) * 0.5f;
    case Easing::ElasticIn:
        if (t == 0.f || t == 1.f) {
            return t;
        }
        return -std::pow(2.f, 10.f * t - 10.f) * std::sin((t * 10.f - 10.75f) * c4);
    case Easing::ElasticOut:
        if (t == 0.f || t == 1.f) {
            return t;
        }
        return std::pow(2.f, -10.f * t) * std::sin((t * 10.f - 0.75f) * c4) + 1.f;
    case Easing::ElasticInOut:
        if (t == 0.f || t == 1.f) {
            return t;
        }
        return t < 0.5f ? -(std::pow(2.f, 20.f * t - 10.f) * std::sin((20.f * t - 11.125f) * c5)) * 0.5f
                        : (std::pow(2.f, -20.f * t + 10.f) * std::sin((20.f * t - 11.125f) * c5)) * 0.5f + 1.f;
    case Easing::BounceIn: return 1.f - bounceOut(1.f - t);
    case Easing::BounceOut: return bounceOut(t);
    case Easing::BounceInOut:
        return t < 0.5f ? (1.f - bounceOut(1.f - 2.f * t)) * 0.5f : (1.f + bounceOut(2.f * t - 1.f)) * 0.5f;
    case Easing::BackIn: return c3 * t * t * t - c1 * t * t;
    case Easing::BackOut: return 1.f + c3 * std::pow(t - 1.f, 3.f) + c1 * std::pow(t - 1.f, 2.f);
    case Easing::BackInOut:
        return t < 0.5f ? (std::pow(2.f * t, 2.f) * ((c2 + 1.f) * 2.f * t - c2)) * 0.5f
                        : (std::pow(2.f * t - 2.f, 2.f) * ((c2 + 1.f) * (t * 2.f - 2.f) + c2) + 2.f) * 0.5f;
    case Easing::Smoothstep: return t * t * (3.f - 2.f * t);
    case Easing::Count: break;
    }
    return t;
}

const char* easingName(Easing e) noexcept {
    static constexpr const char* kNames[] = {
        "Linear",     "EaseIn",      "EaseOut",      "EaseInOut",  "QuadIn",     "QuadOut",     "QuadInOut",
        "CubicIn",    "CubicOut",    "CubicInOut",   "QuartIn",    "QuartOut",   "QuartInOut",  "QuintIn",
        "QuintOut",   "QuintInOut",  "SineIn",       "SineOut",    "SineInOut",  "ExpoIn",      "ExpoOut",
        "ExpoInOut",  "CircIn",      "CircOut",      "CircInOut",  "ElasticIn",  "ElasticOut",  "ElasticInOut",
        "BounceIn",   "BounceOut",   "BounceInOut",  "BackIn",     "BackOut",    "BackInOut",   "Smoothstep"};
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == static_cast<usize>(Easing::Count));
    const auto i = static_cast<usize>(e);
    return i < static_cast<usize>(Easing::Count) ? kNames[i] : "Unknown";
}

f32 CubicBezierEase::operator()(f32 t) const noexcept {
    t = clamp01(t);
    const f32 ax = clamp01(x1), bx = clamp01(x2);
    // 뉴턴 8회 → 수렴하지 않으면 이분법
    f32 u = t;
    for (int i = 0; i < 8; ++i) {
        const f32 x = bezierComponent(ax, bx, u) - t;
        if (std::abs(x) < 1e-6f) {
            return bezierComponent(y1, y2, u);
        }
        const f32 d = bezierDerivative(ax, bx, u);
        if (std::abs(d) < 1e-6f) {
            break;
        }
        u = clamp01(u - x / d);
    }
    f32 lo = 0.f, hi = 1.f;
    u = t;
    for (int i = 0; i < 40; ++i) {
        const f32 x = bezierComponent(ax, bx, u);
        if (std::abs(x - t) < 1e-7f) {
            break;
        }
        if (x < t) {
            lo = u;
        } else {
            hi = u;
        }
        u = (lo + hi) * 0.5f;
    }
    return bezierComponent(y1, y2, u);
}

f32 StepsEase::operator()(f32 t) const noexcept {
    t = clamp01(t);
    const u32 n = std::max<u32>(steps, 1);
    const f32 nf = static_cast<f32>(n);
    f32 step = std::floor(t * nf);
    if (position == StepPosition::JumpStart || position == StepPosition::JumpBoth) {
        step += 1.f;
    }
    f32 jumps = nf;
    if (position == StepPosition::JumpNone) {
        jumps = std::max(nf - 1.f, 1.f);
    } else if (position == StepPosition::JumpBoth) {
        jumps = nf + 1.f;
    }
    if (t >= 1.f && position != StepPosition::JumpStart && position != StepPosition::JumpBoth) {
        step = jumps;
    }
    return std::clamp(step / jumps, 0.f, 1.f);
}

f32 Ease::operator()(f32 t) const noexcept {
    switch (m_kind) {
    case Kind::Preset: return ease(m_preset, t);
    case Kind::Bezier: return m_bezier(t);
    case Kind::Steps: return m_steps(t);
    case Kind::Custom: return m_fn ? m_fn(t, m_context) : t;
    }
    return t;
}

} // namespace kinetoryta
