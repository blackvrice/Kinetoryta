#pragma once
// Tween 값 보간 규칙 (Tween 모듈). TweenLerp<T> 를 특수화하면 사용자 정의 타입도 Tween 할 수 있다.
//
//   struct Hsv { f32 h, s, v; };
//   template <> struct kinetoryta::TweenLerp<Hsv> { static Hsv lerp(const Hsv& a, const Hsv& b, f32 t) { ... } };
//
// 스레드 안전: 순수 함수.

#include <cmath>

#include <kinetoryta/math/Color.hpp>
#include <kinetoryta/math/Transform.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

template <class T>
struct TweenLerp {
    static T lerp(const T& a, const T& b, f32 t) { return a + (b - a) * t; }
};

template <>
struct TweenLerp<f64> {
    static f64 lerp(f64 a, f64 b, f32 t) { return a + (b - a) * static_cast<f64>(t); }
};
template <>
struct TweenLerp<i32> { // 가까운 정수로 반올림
    static i32 lerp(i32 a, i32 b, f32 t) {
        return static_cast<i32>(std::lround(static_cast<f64>(a) + static_cast<f64>(b - a) * static_cast<f64>(t)));
    }
};
template <>
struct TweenLerp<Quat> {
    static Quat lerp(Quat a, Quat b, f32 t) { return slerp(a, b, t); }
};
template <>
struct TweenLerp<Color> {
    static Color lerp(Color a, Color b, f32 t) { return kinetoryta::lerp(a, b, t); }
};
template <>
struct TweenLerp<Rect> {
    static Rect lerp(Rect a, Rect b, f32 t) { return kinetoryta::lerp(a, b, t); }
};
template <>
struct TweenLerp<Transform> {
    static Transform lerp(const Transform& a, const Transform& b, f32 t) { return kinetoryta::lerp(a, b, t); }
};
template <>
struct TweenLerp<bool> { // 이산 값: 끝에서 바뀐다
    static bool lerp(bool a, bool b, f32 t) { return t >= 1.f ? b : a; }
};

} // namespace kinetoryta
