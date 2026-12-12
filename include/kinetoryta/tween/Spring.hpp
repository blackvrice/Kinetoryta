#pragma once
// 스프링 애니메이션 (Tween 모듈) — 속성 애니메이션 · 절차적 자세에 쓰는 경량 감쇠 진동자.
// 물리 엔진이 아니다 (충돌 · 강체는 Dynamoryta).
//
// 적분: 반암시적 오일러를 고정 하위 단계 (기본 1/240 초) 로 — Δt 가 바뀌어도 같은 총 시간이면 결과가 같다
//       (같은 플랫폼 기준, 남는 시간은 다음 갱신으로 넘긴다).
// SpringParams 기본값 = stiffness 170, damping 26, mass 1 (UI 에서 흔한 "기본" 스프링).
// 스레드 안전: 값 타입.
//
//   Spring<Vec2> s(SpringParams{}, {0, 0});
//   s.setTarget({100, 0});
//   while (!s.settled()) s.update(dt);

#include <cmath>
#include <type_traits>

#include <kinetoryta/math/Color.hpp>
#include <kinetoryta/math/Transform.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct SpringParams {
    f32 stiffness = 170.f;
    f32 damping = 26.f;
    f32 mass = 1.f;
    f32 substep = 1.f / 240.f;
    // 감쇠비 ζ 와 고유 진동수 ω (rad/s) 로 만든다. ζ=1 임계 감쇠, <1 출렁임
    [[nodiscard]] static SpringParams fromDampingRatio(f32 zeta, f32 omega, f32 mass = 1.f) noexcept {
        return {omega * omega * mass, 2.f * zeta * omega * mass, mass, 1.f / 240.f};
    }
};

namespace detail {
template <class T>
[[nodiscard]] inline f32 springMagnitude(const T& v) noexcept {
    if constexpr (std::is_same_v<T, f32>) {
        return std::abs(v);
    } else if constexpr (std::is_same_v<T, Vec2>) {
        return length(v);
    } else if constexpr (std::is_same_v<T, Vec3>) {
        return length(v);
    } else if constexpr (std::is_same_v<T, Vec4>) {
        return std::sqrt(dot(v, v));
    } else {
        return 0.f;
    }
}
} // namespace detail

template <class T>
class Spring {
public:
    Spring() = default;
    Spring(const SpringParams& p, const T& value) : m_params(p), m_value(value), m_target(value) {}

    void setTarget(const T& t) noexcept { m_target = t; }
    void setValue(const T& v, const T& velocity = T{}) noexcept {
        m_value = v;
        m_velocity = velocity;
    }
    void setParams(const SpringParams& p) noexcept { m_params = p; }
    // 속도에 충격 (반동 · 흔들림)
    void addImpulse(const T& dv) noexcept { m_velocity = m_velocity + dv; }

    void update(f32 dt) noexcept {
        if (!(dt > 0.f)) {
            return;
        }
        const f32 h = m_params.substep > 0.f ? m_params.substep : 1.f / 240.f;
        const f32 invMass = m_params.mass > 0.f ? 1.f / m_params.mass : 1.f;
        m_carry += dt;
        int guard = 0;
        while (m_carry >= h && guard++ < 4096) {
            const T force = (m_target - m_value) * m_params.stiffness - m_velocity * m_params.damping;
            m_velocity = m_velocity + force * (invMass * h);
            m_value = m_value + m_velocity * h;
            m_carry -= h;
        }
        if (guard >= 4096) {
            m_carry = 0.f; // 매우 큰 Δt — 나머지를 버린다
        }
    }

    [[nodiscard]] const T& value() const noexcept { return m_value; }
    [[nodiscard]] const T& velocity() const noexcept { return m_velocity; }
    [[nodiscard]] const T& target() const noexcept { return m_target; }
    [[nodiscard]] bool settled(f32 positionEps = 1e-3f, f32 velocityEps = 1e-3f) const noexcept {
        return detail::springMagnitude(m_target - m_value) <= positionEps &&
               detail::springMagnitude(m_velocity) <= velocityEps;
    }

private:
    SpringParams m_params{};
    T m_value{};
    T m_target{};
    T m_velocity{};
    f32 m_carry = 0.f;
};

// SmoothDamp (임계 감쇠 추종) — 카메라 · 따라가기 · 시선. smoothTime = 목표의 약 63% 에 닿는 시간
[[nodiscard]] f32 smoothDamp(f32 current, f32 target, f32& velocity, f32 smoothTime, f32 dt) noexcept;
[[nodiscard]] Vec3 smoothDamp(Vec3 current, Vec3 target, Vec3& velocity, f32 smoothTime, f32 dt) noexcept;

} // namespace kinetoryta
