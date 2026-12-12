#pragma once
// 3x3 · 4x4 행렬 (Math 모듈). Mat4 는 Axiontela 의 열 우선 행렬, Mat3 은 여기서 정의한다 (Axiontela 에 없다).
// 저장: 열 우선 (columns[c]), 열 벡터 (v' = M v). 외부 API 로 보낼 때 toColumnMajor / toRowMajor.
// 스레드 안전: 값 타입.
//
//   Mat4 m = composeTrs({1, 0, 0}, fromAxisAngle({0, 1, 0}, kHalfPi), {2, 2, 2});
//   Vec3 t; Quat r; Vec3 s;
//   decomposeTrs(m, t, r, s);      // 전단 (shear) 이 있으면 근사 — 반환값 false

#include <array>
#include <optional>

#include <kinetoryta/math/Math.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct Mat3 {
    std::array<Vec3, 3> columns{Vec3{1.f, 0.f, 0.f}, Vec3{0.f, 1.f, 0.f}, Vec3{0.f, 0.f, 1.f}};

    friend constexpr bool operator==(const Mat3&, const Mat3&) noexcept = default;

    [[nodiscard]] static constexpr Mat3 identity() noexcept { return {}; }
    [[nodiscard]] static constexpr Mat3 scale(Vec3 s) noexcept {
        Mat3 m;
        m.columns[0].x = s.x;
        m.columns[1].y = s.y;
        m.columns[2].z = s.z;
        return m;
    }
    [[nodiscard]] static Mat3 rotation(Quat q) noexcept;
    [[nodiscard]] static Mat3 fromMat4(const Mat4& m) noexcept; // 왼쪽 위 3x3
    [[nodiscard]] static constexpr Mat3 fromColumns(Vec3 c0, Vec3 c1, Vec3 c2) noexcept {
        Mat3 m;
        m.columns = {c0, c1, c2};
        return m;
    }

    [[nodiscard]] constexpr f32 at(int row, int col) const noexcept {
        const Vec3& c = columns[static_cast<usize>(col)];
        return row == 0 ? c.x : (row == 1 ? c.y : c.z);
    }
    constexpr Vec3 operator*(Vec3 v) const noexcept { return columns[0] * v.x + columns[1] * v.y + columns[2] * v.z; }
    constexpr Mat3 operator*(const Mat3& b) const noexcept {
        return fromColumns((*this) * b.columns[0], (*this) * b.columns[1], (*this) * b.columns[2]);
    }
};

[[nodiscard]] constexpr Mat3 transpose(const Mat3& m) noexcept {
    return Mat3::fromColumns({m.at(0, 0), m.at(0, 1), m.at(0, 2)}, {m.at(1, 0), m.at(1, 1), m.at(1, 2)},
                             {m.at(2, 0), m.at(2, 1), m.at(2, 2)});
}
[[nodiscard]] constexpr f32 determinant(const Mat3& m) noexcept {
    return dot(m.columns[0], cross(m.columns[1], m.columns[2]));
}
[[nodiscard]] std::optional<Mat3> inverse(const Mat3& m, f32 epsilon = 1e-12f) noexcept;
// 회전 행렬 (직교 · det = 1) → 쿼터니언 (Shepperd). 정규화된 결과
[[nodiscard]] Quat toQuat(const Mat3& rotation) noexcept;
// 임의 행렬의 회전 부분 (그람-슈미트 직교화 후 변환)
[[nodiscard]] Quat extractRotation(const Mat3& m) noexcept;

[[nodiscard]] Mat4 toMat4(const Mat3& m) noexcept;
// T * R * S
[[nodiscard]] Mat4 composeTrs(Vec3 translation, Quat rotation, Vec3 scale) noexcept;
// 아핀 행렬 → T · R · S. 음수 행렬식이면 X 축 크기를 음수로 둔다. 전단이 있으면 회전을 직교화한 근사이고 false.
// 크기 성분이 0 (퇴화) 이면 false, 회전은 단위.
bool decomposeTrs(const Mat4& m, Vec3& translation, Quat& rotation, Vec3& scale, f32 shearTolerance = 1e-4f) noexcept;
// 아핀 행렬 (마지막 행 0 0 0 1) 의 빠른 역행렬. 특이면 nullopt
[[nodiscard]] std::optional<Mat4> inverseAffine(const Mat4& m) noexcept;
[[nodiscard]] bool approxEqual(const Mat4& a, const Mat4& b, f32 tol = 1e-5f) noexcept;
[[nodiscard]] bool isAffine(const Mat4& m, f32 tol = 1e-6f) noexcept;

// 외부 배열 변환 (Graphics SDK · 셰이더 상수 버퍼 · Dynamoryta)
void toColumnMajor(const Mat4& m, f32 out[16]) noexcept;
void toRowMajor(const Mat4& m, f32 out[16]) noexcept;
[[nodiscard]] Mat4 fromColumnMajor(const f32 in[16]) noexcept;
[[nodiscard]] Mat4 fromRowMajor(const f32 in[16]) noexcept;
// 3x4 행 우선 (마지막 행 0001 생략 — GPU 스키닝 팔레트에서 흔한 float4x3 형식)
void toRowMajor3x4(const Mat4& m, f32 out[12]) noexcept;

} // namespace kinetoryta
