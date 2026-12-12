#pragma once
// 애니메이션 이벤트 (Event 모듈). docs/TIME_AND_EVENTS.md
//
// 이벤트는 "애니메이션의 이 시점에 이런 일이 표현상 일어난다" 는 알림이다 (발소리 · 이펙트 · 효과음 · UI).
// 네트워크 게임의 권위 판정 (공격 적중 등) 을 직접 실행하지 않는다 — 게임 로직이 이벤트를 참고해 자기 규칙으로 판정한다.
//
// 종류
//   점 이벤트 (duration = 0)   구간이 시각을 지나면 Fire 한 번
//   범위 이벤트 (duration > 0) 시작을 지나면 Begin, 끝을 지나면 End (한 구간이 범위 전체를 덮으면 Begin · End 둘 다)
// 정책 (EventPolicy)
//   - Playhead 구간 규칙을 따른다: 반복 · 왕복 · 역재생에서 빠짐 · 겹침 없음. seek 은 이벤트를 만들지 않는다.
//   - Cross Fade: 혼합 가중치가 minWeight 미만인 소스의 이벤트는 거른다 (기본 0 — 모두 낸다. 보통 0.5 로 "주도 클립만").
//   - 고정 틱: 틱마다 수집한다. 렌더 보간은 이벤트를 만들지 않는다.
//   - LOD: 포즈 평가를 건너뛰어도 시간 · 이벤트는 진행한다 (skeletal/Lod.hpp) — 게임 플레이 이벤트가 빠지지 않는다.
// 순서: 한 구간 안에서는 진행 방향의 시각 순, 같은 시각이면 트랙에 넣은 순. 구간은 차례대로. 소스끼리는 수집 호출 순.
//
// 스레드 안전: EventTrack 은 만든 뒤 읽기 전용 (여러 스레드에서 읽어도 된다). EventQueue 는 한 스레드에서.

#include <span>
#include <vector>

#include <kinetoryta/core/Name.hpp>
#include <kinetoryta/time/Playhead.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct EventPayload {
    NameId tag{};       // 보조 이름 (사운드 이름 · 이펙트 이름 …)
    i32 intValue = 0;
    f32 floatValue = 0.f;
    u64 user = 0;       // 응용 정의 (자산 ID 등). 포인터를 넣지 않는다 (직렬화 · 수명)
};

struct AnimationEvent {
    NameId name{};
    f32 time = 0.f;     // 초 (트랙 · 클립 로컬)
    f32 duration = 0.f; // 0 = 점 이벤트
    u32 category = 1;   // 필터용 비트 마스크
    EventPayload payload{};
};

enum class EventPhase : u8 { Fire, Begin, End };

// 발생한 이벤트
struct EventRecord {
    NameId name{};
    EventPhase phase = EventPhase::Fire;
    u32 source = 0;      // 어느 플레이어 · 레이어 · 트랙에서 (수집 호출이 준 값)
    u32 eventIndex = 0;  // 트랙 안 번호
    u32 category = 1;
    u32 cycle = 0;
    f32 time = 0.f;      // 이벤트 시각 (트랙 로컬)
    f32 weight = 1.f;    // 소스의 혼합 가중치
    EventPayload payload{};
};

struct EventPolicy {
    f32 minWeight = 0.f;         // 이 가중치 미만인 소스의 이벤트는 거른다
    u32 categoryMask = 0xFFFF'FFFFu;
    bool fireRangeEnds = true;   // 범위 이벤트의 End
};

class EventTrack {
public:
    EventTrack() = default;
    explicit EventTrack(std::vector<AnimationEvent> events); // 시각순으로 정렬 (같은 시각은 넣은 순)
    void add(const AnimationEvent& e);                         // 정렬 유지
    void clear() noexcept { m_events.clear(); }
    [[nodiscard]] std::span<const AnimationEvent> events() const noexcept { return m_events; }
    [[nodiscard]] bool empty() const noexcept { return m_events.empty(); }
    [[nodiscard]] usize size() const noexcept { return m_events.size(); }

private:
    std::vector<AnimationEvent> m_events;
};

class EventQueue {
public:
    explicit EventQueue(usize reserve = 64) { m_records.reserve(reserve); }
    void push(const EventRecord& r) { m_records.push_back(r); }
    [[nodiscard]] std::span<const EventRecord> records() const noexcept { return m_records; }
    [[nodiscard]] bool empty() const noexcept { return m_records.empty(); }
    [[nodiscard]] usize size() const noexcept { return m_records.size(); }
    void clear() noexcept { m_records.clear(); } // 용량은 유지 (재생 중 할당 없음)

private:
    std::vector<EventRecord> m_records;
};

// 한 구간의 이벤트를 수집한다. timeScale = 트랙 시간 / 구간 시간 (보통 1)
void collectEvents(const EventTrack& track, const TimeSegment& segment, u32 source, f32 weight,
                   const EventPolicy& policy, EventQueue& out);
// Playhead 한 걸음의 모든 구간
void collectEvents(const EventTrack& track, const PlayheadStep& step, u32 source, f32 weight,
                   const EventPolicy& policy, EventQueue& out);

} // namespace kinetoryta
