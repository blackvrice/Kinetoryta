#include <kinetoryta/serialization/Binary.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <cstring>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

namespace {
constexpr std::array<u32, 256> makeCrcTable() {
    std::array<u32, 256> t{};
    for (u32 i = 0; i < 256; ++i) {
        u32 c = i;
        for (int k = 0; k < 8; ++k) {
            c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        }
        t[i] = c;
    }
    return t;
}
constexpr auto kCrcTable = makeCrcTable();
} // namespace

u32 crc32(std::span<const u8> data, u32 seed) noexcept {
    u32 c = ~seed;
    for (u8 b : data) {
        c = kCrcTable[(c ^ b) & 0xFFu] ^ (c >> 8);
    }
    return ~c;
}

// ---- 쓰기 -------------------------------------------------------------------------------------------------------
void ByteWriter::u16v(u16 v) {
    u8v(static_cast<u8>(v));
    u8v(static_cast<u8>(v >> 8));
}
void ByteWriter::u32v(u32 v) {
    for (int i = 0; i < 4; ++i) {
        u8v(static_cast<u8>(v >> (8 * i)));
    }
}
void ByteWriter::u64v(u64 v) {
    for (int i = 0; i < 8; ++i) {
        u8v(static_cast<u8>(v >> (8 * i)));
    }
}
void ByteWriter::f32v(f32 v) {
    u32v(std::bit_cast<u32>(v));
}
void ByteWriter::varint(u64 v) {
    while (v >= 0x80) {
        u8v(static_cast<u8>(v | 0x80));
        v >>= 7;
    }
    u8v(static_cast<u8>(v));
}
void ByteWriter::str(std::string_view s) {
    varint(s.size());
    m_buf.insert(m_buf.end(), s.begin(), s.end());
}
void ByteWriter::bytes(std::span<const u8> b) {
    m_buf.insert(m_buf.end(), b.begin(), b.end());
}
void ByteWriter::vec2(Vec2 v) {
    f32v(v.x);
    f32v(v.y);
}
void ByteWriter::vec3(Vec3 v) {
    f32v(v.x);
    f32v(v.y);
    f32v(v.z);
}
void ByteWriter::vec4(Vec4 v) {
    f32v(v.x);
    f32v(v.y);
    f32v(v.z);
    f32v(v.w);
}
void ByteWriter::quat(Quat q) {
    f32v(q.x);
    f32v(q.y);
    f32v(q.z);
    f32v(q.w);
}
void ByteWriter::transform(const Transform& t) {
    vec3(t.translation);
    quat(t.rotation);
    vec3(t.scale);
}
void ByteWriter::align(usize a) {
    while (m_buf.size() % a != 0) {
        u8v(0);
    }
}
void ByteWriter::patchU32(usize at, u32 v) {
    for (int i = 0; i < 4; ++i) {
        m_buf[at + i] = static_cast<u8>(v >> (8 * i));
    }
}
void ByteWriter::patchU64(usize at, u64 v) {
    for (int i = 0; i < 8; ++i) {
        m_buf[at + i] = static_cast<u8>(v >> (8 * i));
    }
}

// ---- 읽기 -------------------------------------------------------------------------------------------------------
bool ByteReader::need(usize n) noexcept {
    if (!m_ok || n > m_data.size() - m_pos) {
        m_ok = false;
        return false;
    }
    return true;
}

u8 ByteReader::u8v() noexcept {
    return need(1) ? m_data[m_pos++] : 0;
}
u16 ByteReader::u16v() noexcept {
    if (!need(2)) {
        return 0;
    }
    const u16 v = static_cast<u16>(m_data[m_pos] | (m_data[m_pos + 1] << 8));
    m_pos += 2;
    return v;
}
u32 ByteReader::u32v() noexcept {
    if (!need(4)) {
        return 0;
    }
    u32 v = 0;
    for (int i = 0; i < 4; ++i) {
        v |= static_cast<u32>(m_data[m_pos + i]) << (8 * i);
    }
    m_pos += 4;
    return v;
}
u64 ByteReader::u64v() noexcept {
    if (!need(8)) {
        return 0;
    }
    u64 v = 0;
    for (int i = 0; i < 8; ++i) {
        v |= static_cast<u64>(m_data[m_pos + i]) << (8 * i);
    }
    m_pos += 8;
    return v;
}
f32 ByteReader::f32any() noexcept {
    return std::bit_cast<f32>(u32v());
}
f32 ByteReader::f32v() noexcept {
    const f32 v = f32any();
    if (!std::isfinite(v)) {
        m_ok = false;
        return 0.f;
    }
    return v;
}
bool ByteReader::boolv() noexcept {
    const u8 v = u8v();
    if (v > 1) {
        m_ok = false;
    }
    return v == 1;
}
u64 ByteReader::varint() noexcept {
    u64 v = 0;
    for (u32 shift = 0; shift < 64; shift += 7) {
        const u8 b = u8v();
        if (!m_ok) {
            return 0;
        }
        v |= static_cast<u64>(b & 0x7F) << shift;
        if ((b & 0x80) == 0) {
            return v;
        }
    }
    m_ok = false; // 10 바이트 넘는 varint
    return 0;
}
std::string ByteReader::str() {
    const u64 n = varint();
    if (n > m_limits.maxStringBytes || !need(static_cast<usize>(n))) {
        m_ok = false;
        return {};
    }
    std::string s(reinterpret_cast<const char*>(m_data.data() + m_pos), static_cast<usize>(n));
    m_pos += static_cast<usize>(n);
    return s;
}
std::span<const u8> ByteReader::bytes(usize n) noexcept {
    if (!need(n)) {
        return {};
    }
    auto s = m_data.subspan(m_pos, n);
    m_pos += n;
    return s;
}
Vec2 ByteReader::vec2() noexcept {
    const f32 x = f32v();
    return {x, f32v()};
}
Vec3 ByteReader::vec3() noexcept {
    const f32 x = f32v();
    const f32 y = f32v();
    return {x, y, f32v()};
}
Vec4 ByteReader::vec4() noexcept {
    const f32 x = f32v();
    const f32 y = f32v();
    const f32 z = f32v();
    return {x, y, z, f32v()};
}
Quat ByteReader::quat() noexcept {
    const f32 x = f32v();
    const f32 y = f32v();
    const f32 z = f32v();
    const f32 w = f32v();
    const f32 len2 = x * x + y * y + z * z + w * w;
    if (!(len2 > 1e-12f)) {
        m_ok = false;
        return {};
    }
    return normalize(Quat{x, y, z, w});
}
Transform ByteReader::transform() noexcept {
    Transform t;
    t.translation = vec3();
    t.rotation = quat();
    t.scale = vec3();
    return t;
}
u64 ByteReader::count(usize minBytes) noexcept {
    const u64 n = varint();
    if (!m_ok) {
        return 0;
    }
    if (n > m_limits.maxElements || (minBytes > 0 && n > remaining() / minBytes)) {
        m_ok = false;
        return 0;
    }
    return n;
}
void ByteReader::skip(usize n) noexcept {
    if (need(n)) {
        m_pos += n;
    }
}
bool ByteReader::enter() noexcept {
    if (++m_depth > m_limits.maxNesting) {
        m_ok = false;
        return false;
    }
    return true;
}

} // namespace kinetoryta
