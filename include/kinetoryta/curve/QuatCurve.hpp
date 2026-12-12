#pragma once
// 회전 곡선 (Curve 모듈). 쿼터니언 키프레임.
//
// 부호 반전 처리: 키를 넣을 때 앞 키와 같은 반구 (dot ≥ 0) 로 맞춰 저장한다 (q 와 −q 는 같은 회전) — 보간이 먼 길로
// 돌거나 구간 사이에서 튀는 불연속이 생기지 않는다. 보간 방법: Constant · Nlerp · Slerp · Squad (C1 연속, 제어점 캐시).
// 스레드 안전: Curve<T> 와 같다.
//
//   QuatCurve rot(QuatInterpolation::Squad);
//   rot.addKey(0.f, q0); rot.addKey(1.f, q1); rot.addKey(2.f, q2);
//   Quat q = rot.evaluate(1.25f);

#include <span>
#include <vector>

#include <kinetoryta/curve/Curve.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

enum class QuatInterpolation : u8 { Constant, Nlerp, Slerp, Squad };

struct QuatKey {
    f32 time = 0.f;
    Quat value{};
};

class QuatCurve {
public:
    explicit QuatCurve(QuatInterpolation interp = QuatInterpolation::Slerp) : m_interp(interp) {}

    usize addKey(f32 time, Quat value);
    void removeKey(usize i);
    void clear() noexcept {
        m_keys.clear();
        m_controls.clear();
    }
    void setInterpolation(QuatInterpolation i) noexcept { m_interp = i; }
    [[nodiscard]] QuatInterpolation interpolation() const noexcept { return m_interp; }
    [[nodiscard]] std::span<const QuatKey> keys() const noexcept { return m_keys; }
    [[nodiscard]] usize keyCount() const noexcept { return m_keys.size(); }
    [[nodiscard]] f32 startTime() const noexcept { return m_keys.empty() ? 0.f : m_keys.front().time; }
    [[nodiscard]] f32 endTime() const noexcept { return m_keys.empty() ? 0.f : m_keys.back().time; }
    Extrapolation preExtrapolation = Extrapolation::Constant; // Constant · Cycle 만 의미 있다 (그 밖은 Constant)
    Extrapolation postExtrapolation = Extrapolation::Constant;

    [[nodiscard]] Quat evaluate(f32 t) const noexcept {
        CurveCursor c;
        return evaluate(t, c);
    }
    [[nodiscard]] Quat evaluate(f32 t, CurveCursor& cursor) const noexcept;

private:
    void rebuild(); // 반구 정렬 · squad 제어점
    std::vector<QuatKey> m_keys;
    std::vector<Quat> m_controls;
    QuatInterpolation m_interp;
};

// 쿼터니언 배열의 부호를 앞 원소와 같은 반구로 맞춘다 (가져온 데이터 정리)
void makeQuatsContinuous(std::span<Quat> quats) noexcept;

} // namespace kinetoryta
