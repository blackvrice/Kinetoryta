#pragma once
// 이진 부호화 도구 (Serialization 모듈) — 바이트 순서와 무관한 리틀 엔디언 읽기 · 쓰기, varint, CRC-32.
// ByteReader 는 신뢰할 수 없는 입력을 가정한다: 범위를 넘으면 실패 상태가 되고 이후 읽기는 0 을 돌려준다
// (예외 · 정의되지 않은 동작 없음). 호출자는 끝에서 ok() 를 확인한다.
// Serivexa 연동은 integrations/serivexa 가 이 바이트 열을 Serivexa 봉투에 담는다 (이 모듈은 Serivexa 에 의존하지 않는다).

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <kinetoryta/core/Types.hpp>
#include <kinetoryta/math/Transform.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

[[nodiscard]] u32 crc32(std::span<const u8> data, u32 seed = 0) noexcept;

class ByteWriter {
public:
    void u8v(u8 v) { m_buf.push_back(v); }
    void u16v(u16 v);
    void u32v(u32 v);
    void u64v(u64 v);
    void i32v(i32 v) { u32v(static_cast<u32>(v)); }
    void f32v(f32 v);
    void boolv(bool v) { u8v(v ? 1 : 0); }
    void varint(u64 v);
    void zigzag(i64 v) { varint((static_cast<u64>(v) << 1) ^ static_cast<u64>(v >> 63)); }
    void str(std::string_view s);
    void bytes(std::span<const u8> b);
    void vec2(Vec2 v);
    void vec3(Vec3 v);
    void vec4(Vec4 v);
    void quat(Quat q);
    void transform(const Transform& t);
    void align(usize a);
    void patchU32(usize at, u32 v);
    void patchU64(usize at, u64 v);
    [[nodiscard]] usize size() const noexcept { return m_buf.size(); }
    [[nodiscard]] std::vector<u8>& buffer() noexcept { return m_buf; }
    [[nodiscard]] std::span<const u8> view() const noexcept { return m_buf; }

private:
    std::vector<u8> m_buf;
};

struct ReadLimits {
    u64 maxFileBytes = u64{1} << 31; // 2 GiB
    u32 maxStringBytes = 1u << 20;
    u64 maxElements = 1u << 26;      // 배열 하나의 원소 수
    u32 maxNesting = 16;             // 중첩 (타임라인 · 상태 머신)
};

class ByteReader {
public:
    ByteReader(std::span<const u8> data, const ReadLimits& limits = {}) : m_data(data), m_limits(limits) {}
    u8 u8v() noexcept;
    u16 u16v() noexcept;
    u32 u32v() noexcept;
    u64 u64v() noexcept;
    i32 i32v() noexcept { return static_cast<i32>(u32v()); }
    f32 f32v() noexcept;           // 유한하지 않으면 실패
    f32 f32any() noexcept;         // NaN 허용 (거의 쓰지 않는다)
    bool boolv() noexcept;         // 0 · 1 이외면 실패
    u64 varint() noexcept;
    i64 zigzag() noexcept {
        const u64 v = varint();
        return static_cast<i64>(v >> 1) ^ -static_cast<i64>(v & 1);
    }
    std::string str();
    std::span<const u8> bytes(usize n) noexcept;
    Vec2 vec2() noexcept;
    Vec3 vec3() noexcept;
    Vec4 vec4() noexcept;
    Quat quat() noexcept;          // 정규화한다 (0 이면 실패)
    Transform transform() noexcept;
    // 원소 수: 한 원소가 최소 minBytes 를 차지한다고 보고 남은 바이트로 상한을 건다
    u64 count(usize minBytes) noexcept;
    template <class E>
    E enumv(u32 count) noexcept {
        const u8 v = u8v();
        if (v >= count) {
            fail();
        }
        return static_cast<E>(v < count ? v : 0);
    }
    void skip(usize n) noexcept;
    void fail() noexcept { m_ok = false; }
    [[nodiscard]] bool ok() const noexcept { return m_ok; }
    [[nodiscard]] usize position() const noexcept { return m_pos; }
    [[nodiscard]] usize remaining() const noexcept { return m_ok ? m_data.size() - m_pos : 0; }
    [[nodiscard]] const ReadLimits& limits() const noexcept { return m_limits; }
    // 중첩 깊이 (재귀 읽기 방어)
    bool enter() noexcept;
    void leave() noexcept { --m_depth; }

private:
    bool need(usize n) noexcept;
    std::span<const u8> m_data;
    ReadLimits m_limits;
    usize m_pos = 0;
    u32 m_depth = 0;
    bool m_ok = true;
};

} // namespace kinetoryta
