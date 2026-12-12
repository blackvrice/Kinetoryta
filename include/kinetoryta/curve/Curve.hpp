#pragma once
// 애니메이션 곡선 (Curve 모듈) — 키프레임 · 접선 · 가중 접선 · 외삽 · 편집 · 순차 캐시 검색.
//
// Curve<T>: T = f32 · Vec2 · Vec3 · Vec4 · Color … (+, -, * f32). 쿼터니언은 QuatCurve (curve/QuatCurve.hpp).
//
// 구간 보간 (왼쪽 키의 interpolation 이 정한다)
//   Constant  왼쪽 키 값 유지 (Step)
//   Linear    선형
//   Cubic     에르미트. 접선은 "값 / 초" 단위 (outTangent · inTangent).
//             weighted 키면 (시간, 값) 2차원 베지어로 — 가중치 = 접선 손잡이 길이 / 구간 길이 (기본 1/3 은 에르미트와 같다).
// 외삽: Constant · Linear (끝 접선) · Cycle · CycleWithOffset · Oscillate
//
// 키 검색: CurveCursor 를 넘기면 직전 구간 · 다음 구간을 먼저 보고 (순차 재생은 O(1)), 아니면 이진 탐색.
// 스레드 안전: 평가 (const) 는 여러 스레드에서 동시에 해도 된다 — 커서는 호출자마다 따로 둔다. 편집은 단독으로.
//
//   Curve<f32> c;
//   c.addKey({0.f, 0.f});  c.addKey({1.f, 10.f});
//   c.setAutoTangents();
//   CurveCursor cur;  f32 v = c.evaluate(0.5f, cur);

#include <algorithm>
#include <cmath>
#include <span>
#include <type_traits>
#include <vector>

#include <kinetoryta/curve/Interpolation.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

enum class KeyInterpolation : u8 { Constant, Linear, Cubic };
enum class TangentMode : u8 { Free, Auto, Linear, Flat };
enum class Extrapolation : u8 { Constant, Linear, Cycle, CycleWithOffset, Oscillate };

template <class T>
struct Keyframe {
    f32 time = 0.f;
    T value{};
    T inTangent{};
    T outTangent{};
    f32 inWeight = 1.f / 3.f;
    f32 outWeight = 1.f / 3.f;
    KeyInterpolation interpolation = KeyInterpolation::Cubic;
    TangentMode tangentMode = TangentMode::Auto;
    bool weighted = false;
};

struct CurveCursor {
    u32 segment = 0;
};

// 값 사이 거리 (단순화 · 오차 측정)
[[nodiscard]] inline f32 valueDistance(f32 a, f32 b) noexcept {
    return std::abs(a - b);
}
[[nodiscard]] inline f32 valueDistance(Vec2 a, Vec2 b) noexcept {
    return length(a - b);
}
[[nodiscard]] inline f32 valueDistance(Vec3 a, Vec3 b) noexcept {
    return length(a - b);
}
[[nodiscard]] inline f32 valueDistance(Vec4 a, Vec4 b) noexcept {
    const Vec4 d = a - b;
    return std::sqrt(dot(d, d));
}

namespace detail {
// 2차원 베지어 x(u) = t 풀이 (단조 x 를 가정)
f32 solveBezierTime(f32 x0, f32 x1, f32 x2, f32 x3, f32 x) noexcept;
} // namespace detail

template <class T>
class Curve {
public:
    using Key = Keyframe<T>;

    Curve() = default;
    explicit Curve(std::vector<Key> keys) : m_keys(std::move(keys)) { sortKeys(); }

    // ---- 조회 ------------------------------------------------------------------------------------------------
    [[nodiscard]] std::span<const Key> keys() const noexcept { return m_keys; }
    [[nodiscard]] usize keyCount() const noexcept { return m_keys.size(); }
    [[nodiscard]] bool empty() const noexcept { return m_keys.empty(); }
    [[nodiscard]] f32 startTime() const noexcept { return m_keys.empty() ? 0.f : m_keys.front().time; }
    [[nodiscard]] f32 endTime() const noexcept { return m_keys.empty() ? 0.f : m_keys.back().time; }
    [[nodiscard]] f32 duration() const noexcept { return endTime() - startTime(); }
    Extrapolation preExtrapolation = Extrapolation::Constant;
    Extrapolation postExtrapolation = Extrapolation::Constant;

    // ---- 편집 ------------------------------------------------------------------------------------------------
    // 같은 시각의 키가 있으면 바꾼다. 넣은 키의 번호
    usize addKey(const Key& k) {
        auto it = std::lower_bound(m_keys.begin(), m_keys.end(), k.time,
                                   [](const Key& a, f32 t) { return a.time < t; });
        if (it != m_keys.end() && it->time == k.time) {
            *it = k;
        } else {
            it = m_keys.insert(it, k);
        }
        const usize i = static_cast<usize>(it - m_keys.begin());
        refreshTangentsAround(i);
        return i;
    }
    usize addKey(f32 time, const T& value, KeyInterpolation interp = KeyInterpolation::Cubic) {
        Key k;
        k.time = time;
        k.value = value;
        k.interpolation = interp;
        return addKey(k);
    }
    void removeKey(usize i) {
        if (i < m_keys.size()) {
            m_keys.erase(m_keys.begin() + static_cast<std::ptrdiff_t>(i));
            if (!m_keys.empty()) {
                refreshTangentsAround(std::min(i, m_keys.size() - 1));
            }
        }
    }
    // 시각을 옮긴다 — 정렬이 바뀌면 새 번호를 돌려준다 (같은 시각의 다른 키는 덮어쓴다)
    usize moveKey(usize i, f32 newTime) {
        if (i >= m_keys.size()) {
            return i;
        }
        Key k = m_keys[i];
        m_keys.erase(m_keys.begin() + static_cast<std::ptrdiff_t>(i));
        k.time = newTime;
        return addKey(k);
    }
    void setValue(usize i, const T& v) {
        if (i < m_keys.size()) {
            m_keys[i].value = v;
            refreshTangentsAround(i);
        }
    }
    // 접선을 직접 정한다 (모드 Free)
    void setTangents(usize i, const T& in, const T& out) {
        if (i < m_keys.size()) {
            m_keys[i].inTangent = in;
            m_keys[i].outTangent = out;
            m_keys[i].tangentMode = TangentMode::Free;
        }
    }
    void setWeights(usize i, f32 in, f32 out) {
        if (i < m_keys.size()) {
            m_keys[i].inWeight = std::clamp(in, 0.f, 1.f);
            m_keys[i].outWeight = std::clamp(out, 0.f, 1.f);
            m_keys[i].weighted = true;
        }
    }
    void setInterpolation(KeyInterpolation interp) {
        for (Key& k : m_keys) {
            k.interpolation = interp;
        }
    }
    // Free 가 아닌 모든 키의 접선을 다시 계산
    void setAutoTangents() {
        for (usize i = 0; i < m_keys.size(); ++i) {
            computeTangent(i);
        }
    }
    void clear() noexcept { m_keys.clear(); }

    // ---- 평가 ------------------------------------------------------------------------------------------------
    [[nodiscard]] T evaluate(f32 t) const noexcept {
        CurveCursor c;
        return evaluate(t, c);
    }

    [[nodiscard]] T evaluate(f32 t, CurveCursor& cursor) const noexcept {
        const usize n = m_keys.size();
        if (n == 0) {
            return T{};
        }
        if (n == 1) {
            return m_keys[0].value;
        }
        const f32 t0 = m_keys.front().time, t1 = m_keys.back().time;
        const f32 span = t1 - t0;
        if (t < t0 || t > t1) {
            const bool before = t < t0;
            const Extrapolation mode = before ? preExtrapolation : postExtrapolation;
            switch (mode) {
            case Extrapolation::Constant: return before ? m_keys.front().value : m_keys.back().value;
            case Extrapolation::Linear: {
                const Key& k = before ? m_keys.front() : m_keys.back();
                const T slope = before ? startSlope() : endSlope();
                return k.value + slope * (t - k.time);
            }
            case Extrapolation::Cycle:
            case Extrapolation::CycleWithOffset:
            case Extrapolation::Oscillate: {
                if (span <= 0.f) {
                    return before ? m_keys.front().value : m_keys.back().value;
                }
                const f32 rel = t - t0;
                const f32 cycles = std::floor(rel / span);
                f32 local = rel - cycles * span;
                if (mode == Extrapolation::Oscillate && (static_cast<i64>(cycles) & 1) != 0) {
                    local = span - local;
                }
                T v = evaluateInside(t0 + local, cursor);
                if (mode == Extrapolation::CycleWithOffset) {
                    v = v + (m_keys.back().value - m_keys.front().value) * cycles;
                }
                return v;
            }
            }
        }
        return evaluateInside(t, cursor);
    }

    // [t0, t1] 안의 구간 번호 (마지막 키 시각이면 마지막 구간)
    [[nodiscard]] usize findSegment(f32 t, CurveCursor& cursor) const noexcept {
        const usize n = m_keys.size();
        usize s = cursor.segment;
        if (s + 1 < n && m_keys[s].time <= t && t < m_keys[s + 1].time) {
            return s;
        }
        if (s + 2 < n && m_keys[s + 1].time <= t && t < m_keys[s + 2].time) {
            cursor.segment = static_cast<u32>(s + 1);
            return s + 1;
        }
        auto it = std::upper_bound(m_keys.begin(), m_keys.end(), t, [](f32 x, const Key& k) { return x < k.time; });
        usize i = it == m_keys.begin() ? 0 : static_cast<usize>(it - m_keys.begin()) - 1;
        if (i + 1 >= n) {
            i = n - 2;
        }
        cursor.segment = static_cast<u32>(i);
        return i;
    }

private:
    void sortKeys() {
        std::stable_sort(m_keys.begin(), m_keys.end(), [](const Key& a, const Key& b) { return a.time < b.time; });
    }

    T startSlope() const noexcept {
        const Key& a = m_keys[0];
        const Key& b = m_keys[1];
        if (a.interpolation == KeyInterpolation::Cubic) {
            return a.outTangent;
        }
        if (a.interpolation == KeyInterpolation::Constant) {
            return T{};
        }
        const f32 dt = b.time - a.time;
        return dt > 0.f ? (b.value - a.value) * (1.f / dt) : T{};
    }
    T endSlope() const noexcept {
        const usize n = m_keys.size();
        const Key& a = m_keys[n - 2];
        const Key& b = m_keys[n - 1];
        if (a.interpolation == KeyInterpolation::Cubic) {
            return b.inTangent;
        }
        if (a.interpolation == KeyInterpolation::Constant) {
            return T{};
        }
        const f32 dt = b.time - a.time;
        return dt > 0.f ? (b.value - a.value) * (1.f / dt) : T{};
    }

    T evaluateInside(f32 t, CurveCursor& cursor) const noexcept {
        const usize i = findSegment(t, cursor);
        const Key& a = m_keys[i];
        const Key& b = m_keys[i + 1];
        const f32 dt = b.time - a.time;
        if (dt <= 0.f || t >= b.time) {
            return t >= b.time ? b.value : a.value;
        }
        const f32 u = (t - a.time) / dt;
        switch (a.interpolation) {
        case KeyInterpolation::Constant: return a.value;
        case KeyInterpolation::Linear: return mixValue(a.value, b.value, u);
        case KeyInterpolation::Cubic:
            if (a.weighted || b.weighted) {
                const f32 w0 = a.outWeight, w1 = b.inWeight;
                const f32 s = detail::solveBezierTime(0.f, w0, 1.f - w1, 1.f, u);
                const T p1 = a.value + a.outTangent * (w0 * dt);
                const T p2 = b.value - b.inTangent * (w1 * dt);
                return bezier(a.value, p1, p2, b.value, s);
            }
            return hermite(a.value, a.outTangent * dt, b.value, b.inTangent * dt, u);
        }
        return a.value;
    }

    void refreshTangentsAround(usize i) {
        for (usize k = (i > 0 ? i - 1 : 0); k <= std::min(i + 1, m_keys.size() - 1); ++k) {
            computeTangent(k);
        }
    }

    void computeTangent(usize i) {
        Key& k = m_keys[i];
        const usize n = m_keys.size();
        switch (k.tangentMode) {
        case TangentMode::Free: return;
        case TangentMode::Flat:
            k.inTangent = T{};
            k.outTangent = T{};
            return;
        case TangentMode::Linear: {
            k.inTangent = i > 0 ? slopeBetween(i - 1, i) : T{};
            k.outTangent = i + 1 < n ? slopeBetween(i, i + 1) : T{};
            return;
        }
        case TangentMode::Auto: {
            T tan{};
            if (i > 0 && i + 1 < n) {
                const f32 dt = m_keys[i + 1].time - m_keys[i - 1].time;
                if (dt > 0.f) {
                    tan = (m_keys[i + 1].value - m_keys[i - 1].value) * (1.f / dt);
                }
                tan = clampAutoTangent(tan, m_keys[i - 1].value, k.value, m_keys[i + 1].value);
            } else if (i + 1 < n) {
                tan = slopeBetween(i, i + 1);
            } else if (i > 0) {
                tan = slopeBetween(i - 1, i);
            }
            k.inTangent = tan;
            k.outTangent = tan;
            return;
        }
        }
    }

    T slopeBetween(usize a, usize b) const noexcept {
        const f32 dt = m_keys[b].time - m_keys[a].time;
        return dt > 0.f ? (m_keys[b].value - m_keys[a].value) * (1.f / dt) : T{};
    }

    // 스칼라 곡선은 극값 키에서 평평하게 (넘침 방지 — "clamped auto"). 벡터는 그대로
    static T clampAutoTangent(const T& tan, const T& prev, const T& cur, const T& next) noexcept {
        if constexpr (std::is_same_v<T, f32>) {
            if ((cur >= prev && cur >= next) || (cur <= prev && cur <= next)) {
                return 0.f;
            }
        }
        (void)prev;
        (void)cur;
        (void)next;
        return tan;
    }

    std::vector<Key> m_keys;
};

} // namespace kinetoryta
