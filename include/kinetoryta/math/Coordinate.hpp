#pragma once
// 좌표계 변환 (Math 모듈). Kinetoryta 기준 = 오른손 · +Y 위 · -Z 앞 (glTF).
// 외부 도구 · 엔진의 좌표계 (예: Z 위 오른손, Y 위 왼손) 에서 들어온 변환을 기준 좌표계로 바꾼다.
// 손잡이가 다르면 (반사) 회전의 방향이 바뀐다 — 행렬 M' = B M B⁻¹ 로 바꾼 뒤 분해한다.
// 스레드 안전: 값 타입.
//
//   auto zUp = CoordinateSystem{Axis::PosZ, Axis::PosY, Handedness::Right}; // up=+Z, forward=+Y
//   CoordinateConverter conv(zUp, kCanonicalSpace);
//   Transform t2 = conv.convert(t);   Vec3 p2 = conv.convertPoint(p);

#include <kinetoryta/math/Transform.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

enum class Axis : u8 { PosX, NegX, PosY, NegY, PosZ, NegZ };
enum class Handedness : u8 { Right, Left };

struct CoordinateSystem {
    Axis up = Axis::PosY;
    Axis forward = Axis::NegZ;
    Handedness handedness = Handedness::Right;
};

inline constexpr CoordinateSystem kCanonicalSpace{Axis::PosY, Axis::NegZ, Handedness::Right};

[[nodiscard]] Vec3 axisVector(Axis a) noexcept;
// 기준 좌표 (오른쪽 · 위 · 뒤) → 이 좌표계의 수치 좌표. up · forward 가 같은 축이면 nullopt
[[nodiscard]] std::optional<Mat3> basisFromCanonical(const CoordinateSystem& cs) noexcept;

class CoordinateConverter {
public:
    // from · to 가 잘못되면 (up ∥ forward) 단위 변환이고 valid() = false
    CoordinateConverter(const CoordinateSystem& from, const CoordinateSystem& to) noexcept;
    [[nodiscard]] bool valid() const noexcept { return m_valid; }
    [[nodiscard]] bool flipsHandedness() const noexcept { return m_flip; }
    [[nodiscard]] Vec3 convertPoint(Vec3 p) const noexcept { return m_basis * p; }
    [[nodiscard]] Vec3 convertVector(Vec3 v) const noexcept { return m_basis * v; }
    [[nodiscard]] Quat convertRotation(Quat q) const noexcept;
    [[nodiscard]] Transform convert(const Transform& t) const noexcept;
    [[nodiscard]] Mat4 convert(const Mat4& m) const noexcept;
    [[nodiscard]] const Mat3& basis() const noexcept { return m_basis; }

private:
    Mat3 m_basis{};
    Mat3 m_inverse{};
    bool m_valid = false;
    bool m_flip = false;
};

} // namespace kinetoryta
