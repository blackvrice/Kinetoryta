#pragma once
// 2차 감쇠 스프링-댐퍼 솔버 (Tween 모듈, v0.2.0).
//
// - UI · 카메라 · 캐릭터 추종 보간을 위한 안정적 반암시적 오일러(semi-implicit Euler)
//   1D / 2D / 3D 스프링-댐퍼를 제공한다.

#include <cmath>

#include <kinetoryta/core/Types.hpp>
#include <kinetoryta/core/Version.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct SpringDamperParams {
    f32 stiffness = 120.0f; // 스프링 강성 k
    f32 damping = 20.0f;    // 감쇠 계수 c (임계 감쇠: 2 * sqrt(k))
    f32 maxSubstep = 1.0f / 60.0f;
};

struct SpringDamper1D {
    f32 value = 0.0f;
    f32 velocity = 0.0f;
    SpringDamperParams params{};

    f32 step(f32 dt, f32 target) noexcept {
        if (dt <= 0.0f) return value;
        f32 rem = dt;
        const f32 hMax = (params.maxSubstep > 0.0f) ? params.maxSubstep : dt;
        while (rem > 0.0f) {
            const f32 h = (rem > hMax) ? hMax : rem;
            const f32 acc = params.stiffness * (target - value) - params.damping * velocity;
            velocity += acc * h;
            value += velocity * h;
            rem -= h;
        }
        return value;
    }

    [[nodiscard]] bool settled(f32 target, f32 eps = 1e-3f) const noexcept {
        return std::fabs(target - value) <= eps && std::fabs(velocity) <= eps;
    }
};

struct SpringDamper2D {
    SpringDamper1D x{};
    SpringDamper1D y{};

    void setParams(SpringDamperParams p) noexcept { x.params = p; y.params = p; }
    void step(f32 dt, f32 targetX, f32 targetY) noexcept {
        (void)x.step(dt, targetX);
        (void)y.step(dt, targetY);
    }
    [[nodiscard]] bool settled(f32 targetX, f32 targetY, f32 eps = 1e-3f) const noexcept {
        return x.settled(targetX, eps) && y.settled(targetY, eps);
    }
};

struct SpringDamper3D {
    SpringDamper1D x{};
    SpringDamper1D y{};
    SpringDamper1D z{};

    void setParams(SpringDamperParams p) noexcept { x.params = p; y.params = p; z.params = p; }
    void step(f32 dt, f32 targetX, f32 targetY, f32 targetZ) noexcept {
        (void)x.step(dt, targetX);
        (void)y.step(dt, targetY);
        (void)z.step(dt, targetZ);
    }
    [[nodiscard]] bool settled(f32 targetX, f32 targetY, f32 targetZ, f32 eps = 1e-3f) const noexcept {
        return x.settled(targetX, eps) && y.settled(targetY, eps) && z.settled(targetZ, eps);
    }
};

} // namespace kinetoryta
