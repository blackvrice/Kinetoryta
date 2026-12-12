#include <kinetoryta/curve/Curve.hpp>
#include <kinetoryta/curve/QuatCurve.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

namespace detail {
f32 solveBezierTime(f32 x0, f32 x1, f32 x2, f32 x3, f32 x) noexcept {
    // x(s) = (1-s)^3 x0 + 3(1-s)^2 s x1 + 3(1-s) s^2 x2 + s^3 x3 — 손잡이를 [0,1] 로 잘라 단조를 보장
    x1 = clamp01(x1);
    x2 = clamp01(x2);
    auto eval = [&](f32 s) {
        const f32 v = 1.f - s;
        return v * v * v * x0 + 3.f * v * v * s * x1 + 3.f * v * s * s * x2 + s * s * s * x3;
    };
    auto deriv = [&](f32 s) {
        const f32 v = 1.f - s;
        return 3.f * v * v * (x1 - x0) + 6.f * v * s * (x2 - x1) + 3.f * s * s * (x3 - x2);
    };
    f32 s = x;
    for (int i = 0; i < 8; ++i) {
        const f32 e = eval(s) - x;
        if (std::abs(e) < 1e-6f) {
            return s;
        }
        const f32 d = deriv(s);
        if (std::abs(d) < 1e-6f) {
            break;
        }
        s = clamp01(s - e / d);
    }
    f32 lo = 0.f, hi = 1.f;
    s = x;
    for (int i = 0; i < 40; ++i) {
        const f32 v = eval(s);
        if (std::abs(v - x) < 1e-7f) {
            break;
        }
        (v < x ? lo : hi) = s;
        s = 0.5f * (lo + hi);
    }
    return s;
}
} // namespace detail

usize QuatCurve::addKey(f32 time, Quat value) {
    auto it = std::lower_bound(m_keys.begin(), m_keys.end(), time,
                               [](const QuatKey& k, f32 t) { return k.time < t; });
    if (it != m_keys.end() && it->time == time) {
        it->value = normalize(value);
    } else {
        it = m_keys.insert(it, QuatKey{time, normalize(value)});
    }
    const usize i = static_cast<usize>(it - m_keys.begin());
    rebuild();
    return i;
}

void QuatCurve::removeKey(usize i) {
    if (i < m_keys.size()) {
        m_keys.erase(m_keys.begin() + static_cast<std::ptrdiff_t>(i));
        rebuild();
    }
}

void QuatCurve::rebuild() {
    for (usize i = 1; i < m_keys.size(); ++i) {
        m_keys[i].value = alignHemisphere(m_keys[i - 1].value, m_keys[i].value);
    }
    m_controls.resize(m_keys.size());
    const usize n = m_keys.size();
    for (usize i = 0; i < n; ++i) {
        const Quat prev = m_keys[i > 0 ? i - 1 : 0].value;
        const Quat next = m_keys[i + 1 < n ? i + 1 : n - 1].value;
        m_controls[i] = squadControl(prev, m_keys[i].value, next);
    }
}

Quat QuatCurve::evaluate(f32 t, CurveCursor& cursor) const noexcept {
    const usize n = m_keys.size();
    if (n == 0) {
        return Quat::identity();
    }
    if (n == 1) {
        return m_keys[0].value;
    }
    const f32 t0 = m_keys.front().time, t1 = m_keys.back().time;
    if (t < t0 || t > t1) {
        const Extrapolation mode = t < t0 ? preExtrapolation : postExtrapolation;
        const f32 span = t1 - t0;
        if ((mode == Extrapolation::Cycle || mode == Extrapolation::Oscillate) && span > 0.f) {
            const f32 rel = t - t0;
            const f32 cycles = std::floor(rel / span);
            f32 local = rel - cycles * span;
            if (mode == Extrapolation::Oscillate && (static_cast<i64>(cycles) & 1) != 0) {
                local = span - local;
            }
            t = t0 + local;
        } else {
            return t < t0 ? m_keys.front().value : m_keys.back().value;
        }
    }
    // 구간 검색 (Curve 와 같은 순차 캐시)
    usize s = cursor.segment;
    if (!(s + 1 < n && m_keys[s].time <= t && t < m_keys[s + 1].time)) {
        auto it = std::upper_bound(m_keys.begin(), m_keys.end(), t,
                                   [](f32 x, const QuatKey& k) { return x < k.time; });
        s = it == m_keys.begin() ? 0 : static_cast<usize>(it - m_keys.begin()) - 1;
        if (s + 1 >= n) {
            s = n - 2;
        }
        cursor.segment = static_cast<u32>(s);
    }
    const QuatKey& a = m_keys[s];
    const QuatKey& b = m_keys[s + 1];
    const f32 dt = b.time - a.time;
    if (dt <= 0.f || t >= b.time) {
        return t >= b.time ? b.value : a.value;
    }
    const f32 u = (t - a.time) / dt;
    switch (m_interp) {
    case QuatInterpolation::Constant: return a.value;
    case QuatInterpolation::Nlerp: return nlerp(a.value, b.value, u);
    case QuatInterpolation::Slerp: return slerp(a.value, b.value, u);
    case QuatInterpolation::Squad: return squad(a.value, b.value, m_controls[s], m_controls[s + 1], u);
    }
    return a.value;
}

void makeQuatsContinuous(std::span<Quat> quats) noexcept {
    for (usize i = 1; i < quats.size(); ++i) {
        quats[i] = alignHemisphere(quats[i - 1], quats[i]);
    }
}

} // namespace kinetoryta
