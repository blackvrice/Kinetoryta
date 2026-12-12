#pragma once
// 분석 · 디버깅 도구 (Diagnostics 모듈): 구간 시간 측정 · 카운터. 그래프 프로파일링 · 벤치마크가 쓴다.
// 측정을 켜지 않으면 비용이 없다 (ProfileRecorder 포인터가 nullptr 이면 ScopedProfile 이 시계를 읽지 않는다).
// 스레드 안전: ProfileRecorder 하나를 한 스레드에서만 쓴다 (스레드마다 하나씩 두고 나중에 합친다).
//
//   ProfileRecorder rec;
//   { ScopedProfile p(&rec, NameId::of("Sample")); sample(...); }
//   for (auto& s : rec.samples()) print(s.name, s.nanoseconds);

#include <chrono>
#include <span>
#include <vector>

#include <kinetoryta/core/Name.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

[[nodiscard]] inline u64 nowNanoseconds() noexcept {
    return static_cast<u64>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

struct ProfileSample {
    NameId name{};
    u32 object = kInvalidIndex; // 노드 번호 등
    u64 nanoseconds = 0;
};

class ProfileRecorder {
public:
    void record(NameId name, u32 object, u64 ns) { m_samples.push_back({name, object, ns}); }
    [[nodiscard]] std::span<const ProfileSample> samples() const noexcept { return m_samples; }
    void clear() noexcept { m_samples.clear(); }
    [[nodiscard]] u64 total(NameId name) const noexcept {
        u64 t = 0;
        for (const auto& s : m_samples) {
            if (s.name == name) {
                t += s.nanoseconds;
            }
        }
        return t;
    }

private:
    std::vector<ProfileSample> m_samples;
};

class ScopedProfile {
public:
    ScopedProfile(ProfileRecorder* rec, NameId name, u32 object = kInvalidIndex) noexcept
        : m_rec(rec), m_name(name), m_object(object), m_start(rec ? nowNanoseconds() : 0) {}
    ~ScopedProfile() {
        if (m_rec) {
            m_rec->record(m_name, m_object, nowNanoseconds() - m_start);
        }
    }
    ScopedProfile(const ScopedProfile&) = delete;
    ScopedProfile& operator=(const ScopedProfile&) = delete;

private:
    ProfileRecorder* m_rec;
    NameId m_name;
    u32 m_object;
    u64 m_start;
};

} // namespace kinetoryta
