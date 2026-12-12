#pragma once
// 곡선 연산 (Curve 모듈): 굽기 (Bake) · 재표본화 (Resample) · 단순화 (Simplify) · 혼합 (Blend).
// 스레드 안전: 입력은 읽기만, 새 곡선을 돌려준다.
//
//   std::vector<f32> samples = bakeCurve(c, 30.f);                      // 30 Hz 표본
//   Curve<f32> lin = resampleCurve(c, 30.f);                            // 선형 키로 다시
//   Curve<f32> small = simplifyCurve(lin, 0.001f);                     // 오차 0.001 안에서 키 줄이기
//   Curve<f32> mix = blendCurves(a, b, 0.25f, 60.f);                    // a*0.75 + b*0.25 를 60 Hz 로

#include <kinetoryta/curve/Curve.hpp>
#include <kinetoryta/curve/QuatCurve.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// [start, end] 를 sampleRate 로 표본화 (양 끝 포함). end < start 면 곡선 범위
template <class T>
[[nodiscard]] std::vector<T> bakeCurve(const Curve<T>& c, f32 sampleRate, f32 start = 0.f, f32 end = -1.f) {
    std::vector<T> out;
    if (!(sampleRate > 0.f)) {
        return out;
    }
    if (end < start) {
        start = c.startTime();
        end = c.endTime();
    }
    const usize n = static_cast<usize>(std::floor((end - start) * sampleRate + 0.5f)) + 1;
    out.reserve(n);
    CurveCursor cur;
    for (usize i = 0; i < n; ++i) {
        const f32 t = std::min(end, start + static_cast<f32>(i) / sampleRate);
        out.push_back(c.evaluate(t, cur));
    }
    return out;
}

template <class T>
[[nodiscard]] Curve<T> resampleCurve(const Curve<T>& c, f32 sampleRate) {
    Curve<T> out;
    out.preExtrapolation = c.preExtrapolation;
    out.postExtrapolation = c.postExtrapolation;
    const std::vector<T> v = bakeCurve(c, sampleRate);
    for (usize i = 0; i < v.size(); ++i) {
        Keyframe<T> k;
        k.time = std::min(c.endTime(), c.startTime() + static_cast<f32>(i) / sampleRate);
        k.value = v[i];
        k.interpolation = KeyInterpolation::Linear;
        k.tangentMode = TangentMode::Linear;
        out.addKey(k);
    }
    return out;
}

// 선형 키 곡선을 Ramer–Douglas–Peucker 로 단순화한다 (원래 키 사이 선형 근사의 최대 오차 ≤ tolerance).
// 입력이 선형이 아니면 먼저 resampleCurve 로 바꾼다.
template <class T>
[[nodiscard]] Curve<T> simplifyCurve(const Curve<T>& c, f32 tolerance) {
    const auto keys = c.keys();
    const usize n = keys.size();
    Curve<T> out;
    out.preExtrapolation = c.preExtrapolation;
    out.postExtrapolation = c.postExtrapolation;
    if (n <= 2) {
        for (const auto& k : keys) {
            out.addKey(k);
        }
        return out;
    }
    std::vector<u8> keep(n, 0);
    keep[0] = keep[n - 1] = 1;
    std::vector<std::pair<usize, usize>> stack{{0, n - 1}};
    while (!stack.empty()) {
        const auto [a, b] = stack.back();
        stack.pop_back();
        f32 worst = -1.f;
        usize worstIdx = a;
        const f32 dt = keys[b].time - keys[a].time;
        for (usize i = a + 1; i < b; ++i) {
            const f32 u = dt > 0.f ? (keys[i].time - keys[a].time) / dt : 0.f;
            const f32 err = valueDistance(keys[i].value, mixValue(keys[a].value, keys[b].value, u));
            if (err > worst) {
                worst = err;
                worstIdx = i;
            }
        }
        if (worst > tolerance) {
            keep[worstIdx] = 1;
            stack.push_back({a, worstIdx});
            stack.push_back({worstIdx, b});
        }
    }
    for (usize i = 0; i < n; ++i) {
        if (keep[i]) {
            Keyframe<T> k = keys[i];
            k.interpolation = KeyInterpolation::Linear;
            k.tangentMode = TangentMode::Linear;
            out.addKey(k);
        }
    }
    return out;
}

// 두 곡선을 가중 혼합해 굽는다 (범위 = 두 곡선의 합집합)
template <class T>
[[nodiscard]] Curve<T> blendCurves(const Curve<T>& a, const Curve<T>& b, f32 weight, f32 sampleRate) {
    Curve<T> out;
    if (!(sampleRate > 0.f)) {
        return out;
    }
    const f32 start = std::min(a.startTime(), b.startTime());
    const f32 end = std::max(a.endTime(), b.endTime());
    const usize n = static_cast<usize>(std::floor((end - start) * sampleRate + 0.5f)) + 1;
    CurveCursor ca, cb;
    for (usize i = 0; i < n; ++i) {
        const f32 t = std::min(end, start + static_cast<f32>(i) / sampleRate);
        Keyframe<T> k;
        k.time = t;
        k.value = mixValue(a.evaluate(t, ca), b.evaluate(t, cb), weight);
        k.interpolation = KeyInterpolation::Linear;
        k.tangentMode = TangentMode::Linear;
        out.addKey(k);
    }
    return out;
}

// 원 곡선과 근사 곡선의 최대 오차 (표본 기준)
template <class T>
[[nodiscard]] f32 maxCurveError(const Curve<T>& reference, const Curve<T>& approx, f32 sampleRate) {
    const auto r = bakeCurve(reference, sampleRate);
    const auto a = bakeCurve(approx, sampleRate, reference.startTime(), reference.endTime());
    f32 worst = 0.f;
    for (usize i = 0; i < std::min(r.size(), a.size()); ++i) {
        worst = std::max(worst, valueDistance(r[i], a[i]));
    }
    return worst;
}

} // namespace kinetoryta
