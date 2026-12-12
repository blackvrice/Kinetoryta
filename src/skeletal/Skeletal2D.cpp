#include <kinetoryta/skeletal/Skeletal2D.hpp>

#include <algorithm>
#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

Transform toTransform3D(const Transform2D& t) noexcept {
    return {{t.position.x, t.position.y, 0.f}, fromAxisAngle({0, 0, 1}, t.rotation), {t.scale.x, t.scale.y, 1.f}};
}

Transform2D toTransform2D(const Transform& t) noexcept {
    // Z 축 둘레의 비틀림만 남긴다
    Quat swing, twist;
    swingTwist(t.rotation, {0, 0, 1}, swing, twist);
    const f32 angle = 2.f * std::atan2(twist.z, twist.w);
    return {{t.translation.x, t.translation.y}, wrapAngle(angle), {t.scale.x, t.scale.y}};
}

Transform2D combine2D(const Transform2D& p, const Transform2D& l) noexcept {
    const Vec2 scaled{l.position.x * p.scale.x, l.position.y * p.scale.y};
    const Vec2 r = rotate(scaled, p.rotation);
    return {{p.position.x + r.x, p.position.y + r.y}, wrapAngle(p.rotation + l.rotation),
            {p.scale.x * l.scale.x, p.scale.y * l.scale.y}};
}

Vec2 transformPoint2D(const Transform2D& t, Vec2 p) noexcept {
    const Vec2 r = rotate(Vec2{p.x * t.scale.x, p.y * t.scale.y}, t.rotation);
    return {t.position.x + r.x, t.position.y + r.y};
}

namespace {
Vec2 apply(const Mat4& m, Vec2 v) noexcept {
    const Vec3 p = transformPoint(m, Vec3{v.x, v.y, 0.f});
    return {p.x, p.y};
}
} // namespace

void deformMesh2D(std::span<const Vec2> vertices, const SkinInfluences4& inf, std::span<const Mat4> palette,
                  std::span<Vec2> out) noexcept {
    const usize n = std::min({vertices.size(), inf.vertexCount(), out.size()});
    for (usize v = 0; v < n; ++v) {
        Vec2 acc{0.f, 0.f};
        for (usize k = 0; k < 4; ++k) {
            const f32 w = inf.weights[v * 4 + k];
            const u16 j = inf.joints[v * 4 + k];
            if (w != 0.f && j < palette.size()) {
                const Vec2 p = apply(palette[j], vertices[v]);
                acc = {acc.x + p.x * w, acc.y + p.y * w};
            }
        }
        out[v] = acc;
    }
}

void deformMesh2D(std::span<const Vec2> vertices, const SkinInfluencesVar& inf, std::span<const Mat4> palette,
                  std::span<Vec2> out) noexcept {
    const usize n = std::min({vertices.size(), inf.vertexCount(), out.size()});
    for (usize v = 0; v < n; ++v) {
        Vec2 acc{0.f, 0.f};
        for (u32 i = inf.offsets[v]; i < inf.offsets[v + 1]; ++i) {
            if (inf.weights[i] != 0.f && inf.joints[i] < palette.size()) {
                const Vec2 p = apply(palette[inf.joints[i]], vertices[v]);
                acc = {acc.x + p.x * inf.weights[i], acc.y + p.y * inf.weights[i]};
            }
        }
        out[v] = acc;
    }
}

} // namespace kinetoryta
