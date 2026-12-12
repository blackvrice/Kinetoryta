#pragma once
// 2D 스프라이트 애니메이션 (Sprite 모듈). docs/2D.md
//
// 텍스처 로딩 · 렌더링은 하지 않는다 (Thesoryta · Graphics SDK). 여기서는 "지금 어느 영역 (프레임) 을 어떻게 그릴지" 만 정한다.
//   SpriteSheet       텍스처 영역 (픽셀 · UV) · 피벗. 격자 (grid) 로 쉽게 만든다
//   SpriteClip        프레임 순서 (영역 번호 · 프레임 길이) · 반복 · 이벤트. 방향 (4/8 방향) 별 변형
//   SpriteAnimator    재생 상태 (Playhead) · 현재 프레임 · 뒤집기 (flip) · 속도 기반 뒤집기 · 방향 선택
//   SpriteController  상태 전환 (Always · Moving · Still · End · Trigger) — Sandbox 의 기존 스프라이트 애니메이터와
//                     같은 조건을 제공한다 (이전 대상 기능, docs/MIGRATION.md)
//   상태 없는 평가    SpriteClip::sampleAtTick + selectSpriteTransition — 재생 상태를 쌓지 않고 "상태 시작 시각부터 지난
//                     시간" 만으로 프레임 · 전환을 정한다. 스냅숏 · 렌더 틱 결정론 (같은 틱 → 어느 클라이언트에서나 같은
//                     프레임, 늦게 들어온 클라이언트도 같다) 이 필요한 응용용 (Sandbox 클라이언트).
//
// 스레드 안전: SpriteSheet · SpriteClip 은 만든 뒤 불변 (공유). Animator · Controller 는 인스턴스마다.

#include <memory>
#include <span>
#include <string>
#include <vector>

#include <kinetoryta/core/Name.hpp>
#include <kinetoryta/event/Event.hpp>
#include <kinetoryta/math/Color.hpp>
#include <kinetoryta/time/Playhead.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct SpriteRegion {
    Rect pixels{};   // 텍스처 픽셀 좌표 (x, y, w, h)
    Rect uv{};       // [0,1] 정규화 (만들 때 계산)
    Vec2 pivot{0.5f, 0.5f}; // 영역 기준 [0,1]
};

class SpriteSheet {
public:
    SpriteSheet() = default;
    SpriteSheet(u64 textureId, u32 textureWidth, u32 textureHeight)
        : m_texture(textureId), m_width(textureWidth), m_height(textureHeight) {}
    // 격자: 왼쪽 위부터 행 우선. margin · spacing 픽셀
    [[nodiscard]] static Result<SpriteSheet> grid(u64 textureId, u32 textureWidth, u32 textureHeight, u32 cellWidth,
                                                  u32 cellHeight, u32 count = 0, u32 margin = 0, u32 spacing = 0);
    u32 addRegion(Rect pixels, Vec2 pivot = {0.5f, 0.5f});
    [[nodiscard]] u64 texture() const noexcept { return m_texture; }
    [[nodiscard]] u32 regionCount() const noexcept { return static_cast<u32>(m_regions.size()); }
    [[nodiscard]] const SpriteRegion& region(u32 i) const noexcept { return m_regions[i]; }

private:
    u64 m_texture = 0;
    u32 m_width = 0;
    u32 m_height = 0;
    std::vector<SpriteRegion> m_regions;
};

struct SpriteFrame {
    u32 region = 0;
    f32 duration = 0.1f; // 초
};

// 상태 없는 샘플링 결과
struct SpriteSample {
    u32 frame = 0;    // 프레임 번호 (방향 무관)
    bool ended = false; // Once 클립이 끝났다 (Loop · PingPong 은 항상 false)
    u64 cycle = 0;    // 지난 반복 수 (Loop · PingPong)
};

// 방향: 0 = 오른쪽 (+X), 반시계로 directionCount 등분 (4 방향: 오른 · 위 · 왼 · 아래)
class SpriteClip {
public:
    SpriteClip() = default;
    SpriteClip(std::string name, std::vector<SpriteFrame> frames, LoopMode loop = LoopMode::Loop);
    // 같은 길이의 프레임 묶음 (fps)
    [[nodiscard]] static SpriteClip fromRange(std::string name, u32 firstRegion, u32 count, f32 fps,
                                              LoopMode loop = LoopMode::Loop);
    // 같은 길이의 프레임 (fps) — 영역 번호 목록 (시트의 아무 칸 차례)
    [[nodiscard]] static SpriteClip fromRegions(std::string name, std::vector<u32> regions, f32 fps,
                                                LoopMode loop = LoopMode::Loop);
    // 방향별 프레임 (directions[d] = 프레임 목록). 모든 방향의 프레임 수 · 길이가 같아야 한다
    [[nodiscard]] static Result<SpriteClip> directional(std::string name, std::vector<std::vector<SpriteFrame>> directions,
                                                        LoopMode loop = LoopMode::Loop);

    void addEvent(const AnimationEvent& e) { m_events.add(e); }
    [[nodiscard]] Status validate(const SpriteSheet* sheet = nullptr) const;

    [[nodiscard]] const std::string& name() const noexcept { return m_name; }
    [[nodiscard]] NameId id() const noexcept { return m_id; }
    [[nodiscard]] LoopMode loopMode() const noexcept { return m_loop; }
    [[nodiscard]] f32 duration() const noexcept { return m_duration; }
    [[nodiscard]] u32 frameCount() const noexcept { return m_frameCount; }
    [[nodiscard]] u32 directionCount() const noexcept { return m_directions; }
    [[nodiscard]] const EventTrack& events() const noexcept { return m_events; }
    // 시각 → 프레임 번호 (방향 무관, 반복을 감지 않는다 — 감은 시각을 넘긴다. Animator 가 쓴다)
    [[nodiscard]] u32 frameAt(f32 time) const noexcept;
    // 상태 없는 샘플링: 클립 시작 후 ticks 틱 (tickRate 틱/초) 이 지났을 때. 반복 (Loop · PingPong) 을 감고, Once 는 마지막
    // 프레임에 멈춘다 (ended). 같은 길이 프레임 클립 (fromRange · fromRegions) 은 floor(ticks × fps ÷ tickRate) 를 f64 로 바로
    // 계산한다 — 프레임 경계가 누적 오차 없이 틱에 정확히 맞고, 오래 돌아도 정밀도를 잃지 않는다. 그 밖은 f64 누적 시각.
    // ticks < 0 은 0. tickRate ≤ 0 이면 1 (ticks 를 초로 본다).
    [[nodiscard]] SpriteSample sampleAtTick(f64 ticks, f64 tickRate) const noexcept;
    [[nodiscard]] SpriteSample sampleAt(f64 seconds) const noexcept { return sampleAtTick(seconds, 1.0); }
    // 같은 길이 프레임 클립의 fps (아니면 0)
    [[nodiscard]] f32 uniformFps() const noexcept { return m_fps; }
    [[nodiscard]] const SpriteFrame& frame(u32 index, u32 direction = 0) const noexcept;

private:
    void finish();
    std::string m_name;
    NameId m_id{};
    std::vector<SpriteFrame> m_frames; // [direction][frame]
    std::vector<f32> m_starts;         // 프레임 시작 시각 (방향 0 기준)
    u32 m_frameCount = 0;
    u32 m_directions = 1;
    f32 m_duration = 0.f;
    f32 m_fps = 0.f; // fromRange · fromRegions 만
    LoopMode m_loop = LoopMode::Loop;
    EventTrack m_events;
};

// 지금 그릴 것
struct SpriteDrawState {
    u32 region = 0;
    u32 frame = 0;
    u32 direction = 0;
    bool flipX = false;
    bool flipY = false;
};

class SpriteAnimator {
public:
    void play(std::shared_ptr<const SpriteClip> clip, bool restartIfSame = false);
    void stop() noexcept { m_playhead.stop(); }
    void pause() noexcept { m_playhead.pause(); }
    void resume() noexcept { m_playhead.resume(); }
    void setSpeed(f32 s) noexcept { m_playhead.setSpeed(s); }
    void seek(f32 t) noexcept { m_playhead.seek(t); }

    void setFlip(bool x, bool y) noexcept {
        m_state.flipX = x;
        m_state.flipY = y;
    }
    // 속도 x 부호로 좌우 뒤집기 (|vx| < deadZone 이면 유지). 원본이 오른쪽을 본다고 가정 (facesLeft 로 반대)
    void flipWithVelocity(Vec2 velocity, f32 deadZone = 1e-3f, bool facesLeft = false) noexcept;
    // 방향 선택 (방향 클립): 이동 방향 벡터 → 가장 가까운 방향 (|v| < deadZone 이면 유지)
    void setDirectionFromVector(Vec2 dir, f32 deadZone = 1e-3f) noexcept;
    void setDirection(u32 d) noexcept { m_state.direction = d; }

    // 진행 + 이벤트 (source = 인자). 반환: 이번에 끝났는가
    bool update(f32 dt, EventQueue* events = nullptr, u32 source = 0);

    [[nodiscard]] const SpriteClip* clip() const noexcept { return m_clip.get(); }
    [[nodiscard]] SpriteDrawState drawState() const noexcept;
    [[nodiscard]] f32 time() const noexcept { return static_cast<f32>(m_playhead.time()); }
    [[nodiscard]] bool finished() const noexcept { return m_playhead.state() == PlaybackState::Finished; }

private:
    std::shared_ptr<const SpriteClip> m_clip;
    Playhead m_playhead;
    SpriteDrawState m_state{};
};

// ---- 상태 전환 (Sandbox 호환) -----------------------------------------------------------------------------------
enum class SpriteCondition : u8 {
    Always,  // 즉시
    Moving,  // |속도| > 임계
    Still,   // |속도| ≤ 임계
    End,     // 현재 클립이 끝났다 (Once)
    Trigger, // 이름 있는 트리거가 켜졌다 (소비된다)
};

struct SpriteTransition {
    u32 from = kInvalidIndex; // kInvalidIndex = 아무 상태 (Any)
    u32 to = 0;
    SpriteCondition condition = SpriteCondition::Always;
    NameId trigger{};
};

// 상태 없는 전환 선택 — 정의 차례로 처음 맞는 전환의 대상 상태 (없으면 kInvalidIndex). 한 번 부를 때 전환 하나.
//   - from 이 current 이거나 Any (kInvalidIndex) 인 전환만. 대상이 current 인 전환은 건너뛴다 (자기 전환 없음).
//   - Moving = speed ≥ movingThreshold, Still = speed < movingThreshold (경계값은 Moving — SpriteController 와 다르다:
//     그쪽은 > 임계). End = currentEnded (보통 sampleAtTick(...).ended). Trigger = triggers 에 그 이름이 있다.
[[nodiscard]] u32 selectSpriteTransition(std::span<const SpriteTransition> transitions, u32 current, f32 speed,
                                         f32 movingThreshold, bool currentEnded,
                                         std::span<const NameId> triggers = {}) noexcept;

class SpriteController {
public:
    u32 addState(std::string name, std::shared_ptr<const SpriteClip> clip);
    void addTransition(const SpriteTransition& t) { m_transitions.push_back(t); }
    void setMovingThreshold(f32 v) noexcept { m_threshold = v; }
    [[nodiscard]] Status validate() const;
    void start(u32 state = 0);

    void setTrigger(NameId t) { m_triggers.push_back(t); }
    // 전환 검사 (한 갱신에 최대 maxTransitions 번 — 무한 전환 방지) → 애니메이터 갱신
    bool update(f32 dt, Vec2 velocity, EventQueue* events = nullptr, u32 maxTransitions = 4);

    [[nodiscard]] u32 state() const noexcept { return m_current; }
    [[nodiscard]] const std::string& stateName(u32 s) const noexcept { return m_states[s].name; }
    [[nodiscard]] SpriteAnimator& animator() noexcept { return m_animator; }
    [[nodiscard]] const SpriteAnimator& animator() const noexcept { return m_animator; }

private:
    struct State {
        std::string name;
        std::shared_ptr<const SpriteClip> clip;
    };
    bool conditionMet(const SpriteTransition& t, f32 speed) noexcept;
    std::vector<State> m_states;
    std::vector<SpriteTransition> m_transitions;
    std::vector<NameId> m_triggers;
    SpriteAnimator m_animator;
    u32 m_current = kInvalidIndex;
    f32 m_threshold = 1e-3f;
};

} // namespace kinetoryta
