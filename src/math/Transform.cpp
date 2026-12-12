#include <kinetoryta/math/Coordinate.hpp>
#include <kinetoryta/math/Color.hpp>
#include <kinetoryta/math/DualQuat.hpp>
#include <kinetoryta/math/Transform.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

Transform combine(const Transform& p, const Transform& l) noexcept {
    Transform r;
    r.translation = p.translation + rotate(p.rotation, mul(p.scale, l.translation));
    r.rotation = normalize(p.rotation * l.rotation);
    r.scale = mul(p.scale, l.scale);
    return r;
}

Transform inverse(const Transform& t) noexcept {
    Transform r;
    r.scale = {t.scale.x != 0.f ? 1.f / t.scale.x : 0.f, t.scale.y != 0.f ? 1.f / t.scale.y : 0.f,
               t.scale.z != 0.f ? 1.f / t.scale.z : 0.f};
    r.rotation = conjugate(normalize(t.rotation));
    r.translation = -mul(r.scale, rotate(r.rotation, t.translation));
    return r;
}

Transform relative(const Transform& parent, const Transform& world) noexcept {
    return combine(inverse(parent), world);
}

Vec3 transformPoint(const Transform& t, Vec3 p) noexcept {
    return t.translation + rotate(t.rotation, mul(t.scale, p));
}

Vec3 transformVector(const Transform& t, Vec3 v) noexcept {
    return rotate(t.rotation, mul(t.scale, v));
}

Mat4 toMat4(const Transform& t) noexcept {
    return composeTrs(t.translation, t.rotation, t.scale);
}

Transform fromMat4(const Mat4& m) noexcept {
    Transform t;
    (void)decomposeTrs(m, t.translation, t.rotation, t.scale);
    return t;
}

Transform lerp(const Transform& a, const Transform& b, f32 t) noexcept {
    return {lerp(a.translation, b.translation, t), nlerp(a.rotation, b.rotation, t), lerp(a.scale, b.scale, t)};
}

bool approxEqual(const Transform& a, const Transform& b, f32 tol) noexcept {
    return approxEqual(a.translation, b.translation, tol) && approxEqual(a.scale, b.scale, tol) &&
           sameRotation(a.rotation, b.rotation, tol * 4.f);
}

bool isFinite(const Transform& t) noexcept {
    return isFinite(t.translation) && isFinite(t.rotation) && isFinite(t.scale);
}

void propagateTransforms(const Transform* local, const u32* parents, usize count, Transform* world) noexcept {
    for (usize i = 0; i < count; ++i) {
        const u32 p = parents[i];
        world[i] = p == kInvalidIndex ? local[i] : combine(world[p], local[i]);
    }
}

void propagateMatrices(const Mat4* local, const u32* parents, usize count, Mat4* world) noexcept {
    for (usize i = 0; i < count; ++i) {
        const u32 p = parents[i];
        world[i] = p == kInvalidIndex ? local[i] : world[p] * local[i];
    }
}

// ---- DualQuat ------------------------------------------------------------------------------------------------
DualQuat DualQuat::fromRigid(Quat r, Vec3 t) noexcept {
    DualQuat d;
    d.real = normalize(r);
    const Quat tq{t.x, t.y, t.z, 0.f};
    d.dual = (tq * d.real) * 0.5f;
    return d;
}

DualQuat DualQuat::fromMat4(const Mat4& m) noexcept {
    return fromRigid(extractRotation(Mat3::fromMat4(m)), m.columns[3].xyz());
}

Vec3 translationOf(const DualQuat& dq) noexcept {
    const Quat t = (dq.dual * 2.f) * conjugate(dq.real);
    return {t.x, t.y, t.z};
}

DualQuat normalize(const DualQuat& dq) noexcept {
    const f32 len = length(dq.real);
    if (len <= 1e-12f) {
        return DualQuat{};
    }
    const f32 inv = 1.f / len;
    DualQuat r{dq.real * inv, dq.dual * inv};
    // 이중부를 실수부에 직교하게 (수치 오차 제거)
    const f32 d = dot(r.real, r.dual);
    r.dual = add(r.dual, r.real * -d);
    return r;
}

DualQuat operator*(const DualQuat& a, const DualQuat& b) noexcept {
    return {a.real * b.real, add(a.real * b.dual, a.dual * b.real)};
}

Vec3 transformPoint(const DualQuat& dq, Vec3 p) noexcept {
    return rotate(dq.real, p) + translationOf(dq);
}

Vec3 transformVector(const DualQuat& dq, Vec3 v) noexcept {
    return rotate(dq.real, v);
}

// ---- Coordinate ----------------------------------------------------------------------------------------------
Vec3 axisVector(Axis a) noexcept {
    switch (a) {
    case Axis::PosX: return {1.f, 0.f, 0.f};
    case Axis::NegX: return {-1.f, 0.f, 0.f};
    case Axis::PosY: return {0.f, 1.f, 0.f};
    case Axis::NegY: return {0.f, -1.f, 0.f};
    case Axis::PosZ: return {0.f, 0.f, 1.f};
    case Axis::NegZ: return {0.f, 0.f, -1.f};
    }
    return {};
}

std::optional<Mat3> basisFromCanonical(const CoordinateSystem& cs) noexcept {
    const Vec3 up = axisVector(cs.up);
    const Vec3 fwd = axisVector(cs.forward);
    if (std::abs(dot(up, fwd)) > 0.5f) {
        return std::nullopt;
    }
    const Vec3 right = cs.handedness == Handedness::Right ? cross(fwd, up) : cross(up, fwd);
    return Mat3::fromColumns(right, up, -fwd);
}

CoordinateConverter::CoordinateConverter(const CoordinateSystem& from, const CoordinateSystem& to) noexcept {
    const auto bf = basisFromCanonical(from);
    const auto bt = basisFromCanonical(to);
    if (!bf || !bt) {
        return;
    }
    const auto bfInv = inverse(*bf);
    if (!bfInv) {
        return;
    }
    m_basis = (*bt) * (*bfInv);
    const auto inv = inverse(m_basis);
    if (!inv) {
        m_basis = {};
        return;
    }
    m_inverse = *inv;
    m_flip = determinant(m_basis) < 0.f;
    m_valid = true;
}

Quat CoordinateConverter::convertRotation(Quat q) const noexcept {
    return toQuat(m_basis * Mat3::rotation(q) * m_inverse);
}

Transform CoordinateConverter::convert(const Transform& t) const noexcept {
    return fromMat4(convert(toMat4(t)));
}

Mat4 CoordinateConverter::convert(const Mat4& m) const noexcept {
    const Mat4 b = toMat4(m_basis);
    const Mat4 bi = toMat4(m_inverse);
    return b * m * bi;
}

// ---- Color ---------------------------------------------------------------------------------------------------
f32 srgbToLinear(f32 c) noexcept {
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

f32 linearToSrgb(f32 c) noexcept {
    return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.f / 2.4f) - 0.055f;
}

Color lerpColorLinearSpace(Color a, Color b, f32 t) noexcept {
    const Color la{srgbToLinear(a.r), srgbToLinear(a.g), srgbToLinear(a.b), a.a};
    const Color lb{srgbToLinear(b.r), srgbToLinear(b.g), srgbToLinear(b.b), b.a};
    const Color m = lerp(la, lb, t);
    return {linearToSrgb(m.r), linearToSrgb(m.g), linearToSrgb(m.b), m.a};
}

} // namespace kinetoryta
