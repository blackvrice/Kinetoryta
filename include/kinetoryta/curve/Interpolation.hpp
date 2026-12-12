#pragma once
// 보간 함수 (Curve 모듈). T 는 +, -, * f32 를 갖는 값 (f32 · Vec2 · Vec3 · Vec4 · Color …).
// 쿼터니언 보간 (nlerp · slerp · squad) 은 math/Math.hpp.
// 스레드 안전: 순수 함수.
//
//   Vec3 p = catmullRom(p0, p1, p2, p3, t);
//   f32 h = bilinear(q00, q10, q01, q11, tx, ty);
//   CubicSpline<f32> s; s.build(xs, ys); f32 y = s.evaluate(1.5f);

#include <span>
#include <vector>

#include <kinetoryta/math/Math.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

template <class T>
[[nodiscard]] constexpr T mixValue(const T& a, const T& b, f32 t) noexcept {
    return a + (b - a) * t;
}

template <class T>
[[nodiscard]] constexpr T stepValue(const T& a, const T& b, f32 t) noexcept {
    return t < 1.f ? a : b;
}

template <class T>
[[nodiscard]] constexpr T bilinear(const T& q00, const T& q10, const T& q01, const T& q11, f32 tx, f32 ty) noexcept {
    return mixValue(mixValue(q00, q10, tx), mixValue(q01, q11, tx), ty);
}

// c[ix + 2*iy + 4*iz]
template <class T>
[[nodiscard]] constexpr T trilinear(const T (&c)[8], f32 tx, f32 ty, f32 tz) noexcept {
    return mixValue(bilinear(c[0], c[1], c[2], c[3], tx, ty), bilinear(c[4], c[5], c[6], c[7], tx, ty), tz);
}

// 3차 에르미트: 끝점 p0 · p1, 접선 m0 · m1 (t 단위 — 시간 단위 접선이면 구간 길이를 곱해 넘긴다)
template <class T>
[[nodiscard]] constexpr T hermite(const T& p0, const T& m0, const T& p1, const T& m1, f32 t) noexcept {
    const f32 t2 = t * t, t3 = t2 * t;
    const f32 h00 = 2.f * t3 - 3.f * t2 + 1.f;
    const f32 h10 = t3 - 2.f * t2 + t;
    const f32 h01 = -2.f * t3 + 3.f * t2;
    const f32 h11 = t3 - t2;
    return p0 * h00 + m0 * h10 + p1 * h01 + m1 * h11;
}

// 균일 Catmull-Rom (p1 → p2 구간)
template <class T>
[[nodiscard]] constexpr T catmullRom(const T& p0, const T& p1, const T& p2, const T& p3, f32 t) noexcept {
    return hermite(p1, (p2 - p0) * 0.5f, p2, (p3 - p1) * 0.5f, t);
}

// 3차 베지어 (드 카스텔조)
template <class T>
[[nodiscard]] constexpr T bezier(const T& p0, const T& p1, const T& p2, const T& p3, f32 t) noexcept {
    const T a = mixValue(p0, p1, t), b = mixValue(p1, p2, t), c = mixValue(p2, p3, t);
    const T d = mixValue(a, b, t), e = mixValue(b, c, t);
    return mixValue(d, e, t);
}

template <class T>
[[nodiscard]] constexpr T bezierQuadratic(const T& p0, const T& p1, const T& p2, f32 t) noexcept {
    return mixValue(mixValue(p0, p1, t), mixValue(p1, p2, t), t);
}

// 균일 3차 B-스플라인 (p1 → p2 구간, 제어점을 지나지 않는다)
template <class T>
[[nodiscard]] constexpr T bspline(const T& p0, const T& p1, const T& p2, const T& p3, f32 t) noexcept {
    const f32 t2 = t * t, t3 = t2 * t;
    const f32 b0 = (1.f - 3.f * t + 3.f * t2 - t3) / 6.f;
    const f32 b1 = (4.f - 6.f * t2 + 3.f * t3) / 6.f;
    const f32 b2 = (1.f + 3.f * t + 3.f * t2 - 3.f * t3) / 6.f;
    const f32 b3 = t3 / 6.f;
    return p0 * b0 + p1 * b1 + p2 * b2 + p3 * b3;
}

// 자연 3차 스플라인 (점을 모두 지나는 C2 곡선). xs 는 엄격히 증가해야 한다.
template <class T>
class CubicSpline {
public:
    // 성공하면 true. 점이 2 개 미만이거나 xs 가 증가하지 않으면 false
    bool build(std::span<const f32> xs, std::span<const T> ys) {
        m_x.assign(xs.begin(), xs.end());
        m_y.assign(ys.begin(), ys.end());
        const usize n = m_x.size();
        if (n < 2 || ys.size() != n) {
            m_x.clear();
            return false;
        }
        for (usize i = 1; i < n; ++i) {
            if (!(m_x[i] > m_x[i - 1])) {
                m_x.clear();
                return false;
            }
        }
        // 2차 도함수 m[i] (자연 경계: m[0] = m[n-1] = 0) — 삼중대각 Thomas 알고리즘
        m_m.assign(n, T{});
        if (n > 2) {
            std::vector<f32> c(n, 0.f);
            std::vector<T> d(n, T{});
            for (usize i = 1; i + 1 < n; ++i) {
                const f32 h0 = m_x[i] - m_x[i - 1], h1 = m_x[i + 1] - m_x[i];
                const f32 a = h0, b = 2.f * (h0 + h1), cc = h1;
                const T rhs = ((m_y[i + 1] - m_y[i]) * (1.f / h1) - (m_y[i] - m_y[i - 1]) * (1.f / h0)) * 6.f;
                const f32 denom = b - a * c[i - 1];
                c[i] = cc / denom;
                d[i] = (rhs - d[i - 1] * a) * (1.f / denom);
            }
            for (usize i = n - 2; i >= 1; --i) {
                m_m[i] = d[i] - m_m[i + 1] * c[i];
            }
        }
        return true;
    }

    [[nodiscard]] bool valid() const noexcept { return !m_x.empty(); }

    // 범위 밖은 끝 구간을 연장한다
    [[nodiscard]] T evaluate(f32 x) const noexcept {
        const usize n = m_x.size();
        if (n == 0) {
            return T{};
        }
        usize i = 0;
        usize lo = 0, hi = n - 1;
        while (hi - lo > 1) {
            const usize mid = (lo + hi) / 2;
            if (m_x[mid] <= x) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        i = lo;
        const f32 h = m_x[i + 1] - m_x[i];
        const f32 a = (m_x[i + 1] - x) / h, b = (x - m_x[i]) / h;
        return m_y[i] * a + m_y[i + 1] * b +
               (m_m[i] * (a * a * a - a) + m_m[i + 1] * (b * b * b - b)) * (h * h / 6.f);
    }

private:
    std::vector<f32> m_x;
    std::vector<T> m_y;
    std::vector<T> m_m;
};

} // namespace kinetoryta
