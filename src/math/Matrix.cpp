#include <kinetoryta/math/Matrix.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

Mat3 Mat3::rotation(Quat q) noexcept {
    const f32 xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    const f32 xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    const f32 wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    return fromColumns({1.f - 2.f * (yy + zz), 2.f * (xy + wz), 2.f * (xz - wy)},
                       {2.f * (xy - wz), 1.f - 2.f * (xx + zz), 2.f * (yz + wx)},
                       {2.f * (xz + wy), 2.f * (yz - wx), 1.f - 2.f * (xx + yy)});
}

Mat3 Mat3::fromMat4(const Mat4& m) noexcept {
    return fromColumns(m.columns[0].xyz(), m.columns[1].xyz(), m.columns[2].xyz());
}

std::optional<Mat3> inverse(const Mat3& m, f32 epsilon) noexcept {
    const Vec3 a = m.columns[0], b = m.columns[1], c = m.columns[2];
    const Vec3 r0 = cross(b, c), r1 = cross(c, a), r2 = cross(a, b);
    const f32 det = dot(a, r0);
    if (std::abs(det) <= epsilon || !std::isfinite(det)) {
        return std::nullopt;
    }
    const f32 inv = 1.f / det;
    // 역행렬의 행 = r0, r1, r2 / det → 열 우선으로 전치해 담는다
    return transpose(Mat3::fromColumns(r0 * inv, r1 * inv, r2 * inv));
}

Quat toQuat(const Mat3& m) noexcept {
    const f32 m00 = m.at(0, 0), m11 = m.at(1, 1), m22 = m.at(2, 2);
    const f32 trace = m00 + m11 + m22;
    Quat q;
    if (trace > 0.f) {
        const f32 s = std::sqrt(trace + 1.f) * 2.f;
        q = {(m.at(2, 1) - m.at(1, 2)) / s, (m.at(0, 2) - m.at(2, 0)) / s, (m.at(1, 0) - m.at(0, 1)) / s, 0.25f * s};
    } else if (m00 > m11 && m00 > m22) {
        const f32 s = std::sqrt(1.f + m00 - m11 - m22) * 2.f;
        q = {0.25f * s, (m.at(0, 1) + m.at(1, 0)) / s, (m.at(0, 2) + m.at(2, 0)) / s, (m.at(2, 1) - m.at(1, 2)) / s};
    } else if (m11 > m22) {
        const f32 s = std::sqrt(1.f + m11 - m00 - m22) * 2.f;
        q = {(m.at(0, 1) + m.at(1, 0)) / s, 0.25f * s, (m.at(1, 2) + m.at(2, 1)) / s, (m.at(0, 2) - m.at(2, 0)) / s};
    } else {
        const f32 s = std::sqrt(1.f + m22 - m00 - m11) * 2.f;
        q = {(m.at(0, 2) + m.at(2, 0)) / s, (m.at(1, 2) + m.at(2, 1)) / s, 0.25f * s, (m.at(1, 0) - m.at(0, 1)) / s};
    }
    q = normalize(q);
    return q.w < 0.f ? negate(q) : q;
}

Quat extractRotation(const Mat3& m) noexcept {
    Vec3 x = safeNormalize(m.columns[0], {1.f, 0.f, 0.f});
    Vec3 y = m.columns[1] - x * dot(x, m.columns[1]);
    y = safeNormalize(y, anyPerpendicular(x));
    Vec3 z = cross(x, y);
    if (dot(z, m.columns[2]) < 0.f) {
        // 반사 행렬 — 회전 부분만 (z 를 뒤집지 않는다: 호출자가 크기 부호로 처리)
    }
    return toQuat(Mat3::fromColumns(x, y, z));
}

Mat4 toMat4(const Mat3& m) noexcept {
    Mat4 r;
    for (usize c = 0; c < 3; ++c) {
        r.columns[c] = {m.columns[c].x, m.columns[c].y, m.columns[c].z, 0.f};
    }
    return r;
}

Mat4 composeTrs(Vec3 t, Quat r, Vec3 s) noexcept {
    const Mat3 rot = Mat3::rotation(r);
    Mat4 m;
    m.columns[0] = {rot.columns[0].x * s.x, rot.columns[0].y * s.x, rot.columns[0].z * s.x, 0.f};
    m.columns[1] = {rot.columns[1].x * s.y, rot.columns[1].y * s.y, rot.columns[1].z * s.y, 0.f};
    m.columns[2] = {rot.columns[2].x * s.z, rot.columns[2].y * s.z, rot.columns[2].z * s.z, 0.f};
    m.columns[3] = {t.x, t.y, t.z, 1.f};
    return m;
}

bool decomposeTrs(const Mat4& m, Vec3& translation, Quat& rotation, Vec3& scale, f32 shearTolerance) noexcept {
    translation = m.columns[3].xyz();
    Vec3 c0 = m.columns[0].xyz(), c1 = m.columns[1].xyz(), c2 = m.columns[2].xyz();
    f32 sx = length(c0), sy = length(c1), sz = length(c2);
    if (sx <= 1e-12f || sy <= 1e-12f || sz <= 1e-12f) {
        scale = {sx, sy, sz};
        rotation = Quat::identity();
        return false;
    }
    if (dot(c0, cross(c1, c2)) < 0.f) {
        sx = -sx; // 반사: X 축 크기를 음수로
    }
    c0 = c0 / sx;
    c1 = c1 / sy;
    c2 = c2 / sz;
    scale = {sx, sy, sz};
    const bool orthogonal = std::abs(dot(c0, c1)) <= shearTolerance && std::abs(dot(c0, c2)) <= shearTolerance &&
                            std::abs(dot(c1, c2)) <= shearTolerance;
    rotation = orthogonal ? toQuat(Mat3::fromColumns(c0, c1, c2)) : extractRotation(Mat3::fromColumns(c0, c1, c2));
    return orthogonal;
}

std::optional<Mat4> inverseAffine(const Mat4& m) noexcept {
    const auto inv3 = inverse(Mat3::fromMat4(m));
    if (!inv3) {
        return std::nullopt;
    }
    Mat4 r = toMat4(*inv3);
    const Vec3 t = (*inv3) * m.columns[3].xyz();
    r.columns[3] = {-t.x, -t.y, -t.z, 1.f};
    return r;
}

bool approxEqual(const Mat4& a, const Mat4& b, f32 tol) noexcept {
    for (usize c = 0; c < 4; ++c) {
        if (!approxEqual(a.columns[c], b.columns[c], tol)) {
            return false;
        }
    }
    return true;
}

bool isAffine(const Mat4& m, f32 tol) noexcept {
    return std::abs(m.columns[0].w) <= tol && std::abs(m.columns[1].w) <= tol && std::abs(m.columns[2].w) <= tol &&
           std::abs(m.columns[3].w - 1.f) <= tol;
}

void toColumnMajor(const Mat4& m, f32 out[16]) noexcept {
    for (usize c = 0; c < 4; ++c) {
        out[c * 4 + 0] = m.columns[c].x;
        out[c * 4 + 1] = m.columns[c].y;
        out[c * 4 + 2] = m.columns[c].z;
        out[c * 4 + 3] = m.columns[c].w;
    }
}

void toRowMajor(const Mat4& m, f32 out[16]) noexcept {
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            out[r * 4 + c] = m.at(r, c);
        }
    }
}

Mat4 fromColumnMajor(const f32 in[16]) noexcept {
    Mat4 m;
    for (usize c = 0; c < 4; ++c) {
        m.columns[c] = {in[c * 4 + 0], in[c * 4 + 1], in[c * 4 + 2], in[c * 4 + 3]};
    }
    return m;
}

Mat4 fromRowMajor(const f32 in[16]) noexcept {
    Mat4 m;
    for (usize c = 0; c < 4; ++c) {
        m.columns[c] = {in[0 * 4 + c], in[1 * 4 + c], in[2 * 4 + c], in[3 * 4 + c]};
    }
    return m;
}

void toRowMajor3x4(const Mat4& m, f32 out[12]) noexcept {
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            out[r * 4 + c] = m.at(r, c);
        }
    }
}

} // namespace kinetoryta
