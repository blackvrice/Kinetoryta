#pragma once
// 애니메이션 상태 머신 (Graph 모듈). docs/STATE_MACHINE.md
//
// 편집 데이터 (StateMachineDef: 이름 기반, 직렬화 가능) → compileStateMachine (검증 · 이름 해석 · 정렬) →
// 불변 CompiledStateMachine (여러 인스턴스가 공유) → StateMachineInstance (인스턴스마다 현재 상태 · 시간 · 전환).
//
// 상태 머신은 포즈를 만들지 않는다: 매 갱신 "활성 상태 + 가중치 + 정규화 시간" 목록 (StateMachineOutput) 을 낸다.
// AnimationGraph 의 StateMachine 노드가 이 출력으로 입력 포즈를 섞는다. 그래프 없이 AnimationPlayer 와 써도 된다.
//
// 전환 규칙
//   - 조건은 모두 만족해야 한다 (AND). OR 는 전환을 여러 개 둔다.
//   - 평가 순서: Any State 전환 → 현재 상태 전환, 각각 priority 큰 것 먼저 (같으면 정의 순서).
//   - hasExitTime: 현재 상태의 정규화 시간 ≥ exitTime 이어야 한다 (루프 상태는 주기마다 소수부로 판단).
//   - 조건도 exitTime 도 없는 전환 = 자동 전환 (즉시). Any State 의 자동 전환은 무한 전환이라 컴파일 오류.
//   - 전환 중 interruptible 이 아니면 새 전환을 평가하지 않는다. 끊으면 두 상태 중 무게가 큰 쪽에서 새로 섞는다
//     (세 상태 동시 혼합은 하지 않는다 — 끊는 순간 작은 튐이 있을 수 있다).
//   - 트리거는 전환이 쓰면 소비된다 (그 갱신에서 쓰이지 않으면 유지 — consumeUnusedTriggers 로 매 갱신 지울 수 있다).
//   - 한 갱신에서 최대 maxTransitionsPerUpdate 번 (기본 4) 전환 — 시간 없는 전환이 이어지는 무한 루프를 막는다.
//     조건 없는 자동 전환만으로 된 순환은 컴파일 오류.
//     Any State 전환은 갱신마다 첫 단계에서만 평가한다 (0 초 Any 전환끼리 서로 뺏지 않도록).
//   - Exit 상태: 하위 상태 머신이 Exit 로 가면 부모 상태는 "완료" (정규화 시간 1) 로 본다.
//
// 이벤트 (EventQueue): 상태 진입 · 이탈 · 전환 시작 · 끝을 이름 kStateEnterEvent … 으로, payload.tag = 상태 이름.
// 콜백: setCallbacks (상태 진입 · 이탈). 콜백 안에서 인스턴스를 바꾸지 않는다.
//
// 스레드 안전: CompiledStateMachine 은 불변 (공유 가능). 인스턴스는 한 스레드.

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <kinetoryta/core/Name.hpp>
#include <kinetoryta/core/Types.hpp>
#include <kinetoryta/curve/Easing.hpp>
#include <kinetoryta/event/Event.hpp>
#include <kinetoryta/math/Math.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// ---- 매개변수 -----------------------------------------------------------------------------------------------------
enum class ParameterType : u8 { Bool, Int, Float, Trigger, Vector3 };

struct ParameterDef {
    std::string name;
    ParameterType type = ParameterType::Float;
    f32 defaultFloat = 0.f;
    i32 defaultInt = 0;
    bool defaultBool = false;
    Vec3 defaultVector{};
};

class ParameterSet;

// 이름 → 번호. 그래프와 상태 머신이 공유한다 (불변)
class ParameterLayout {
public:
    [[nodiscard]] static Result<std::shared_ptr<const ParameterLayout>> create(std::vector<ParameterDef> defs);
    [[nodiscard]] std::span<const ParameterDef> parameters() const noexcept { return m_defs; }
    [[nodiscard]] u32 find(std::string_view name) const noexcept; // 없으면 kInvalidIndex
    [[nodiscard]] u32 count() const noexcept { return static_cast<u32>(m_defs.size()); }

private:
    std::vector<ParameterDef> m_defs;
    std::vector<NameId> m_ids;
};

// 매개변수 값 (인스턴스마다). 알 수 없는 이름 · 타입 불일치는 false 를 돌려준다 (값은 그대로)
class ParameterSet {
public:
    ParameterSet() = default;
    explicit ParameterSet(std::shared_ptr<const ParameterLayout> layout);
    [[nodiscard]] const ParameterLayout* layout() const noexcept { return m_layout.get(); }
    void reset();

    bool setFloat(std::string_view name, f32 v) noexcept;
    bool setInt(std::string_view name, i32 v) noexcept;
    bool setBool(std::string_view name, bool v) noexcept;
    bool setTrigger(std::string_view name) noexcept;
    bool resetTrigger(std::string_view name) noexcept;
    bool setVector(std::string_view name, Vec3 v) noexcept;

    // 번호로 (빠른 경로)
    void setFloat(u32 i, f32 v) noexcept;
    void setInt(u32 i, i32 v) noexcept;
    void setBool(u32 i, bool v) noexcept; // Bool · Trigger
    void setVector(u32 i, Vec3 v) noexcept;
    [[nodiscard]] f32 getFloat(u32 i) const noexcept;  // Int · Bool 도 수로 변환
    [[nodiscard]] i32 getInt(u32 i) const noexcept;
    [[nodiscard]] bool getBool(u32 i) const noexcept;  // Bool · Trigger · (수 ≠ 0)
    [[nodiscard]] Vec3 getVector(u32 i) const noexcept;
    [[nodiscard]] f32 getFloat(std::string_view name) const noexcept;
    [[nodiscard]] bool getBool(std::string_view name) const noexcept;
    void clearTriggers() noexcept;

private:
    std::shared_ptr<const ParameterLayout> m_layout;
    std::vector<Vec4> m_values; // x = float/int/bool, xyz = vector
};

// ---- 정의 ---------------------------------------------------------------------------------------------------------
enum class ConditionOp : u8 { Greater, Less, GreaterEqual, LessEqual, Equal, NotEqual, IsTrue, IsFalse, Triggered };

struct TransitionConditionDef {
    std::string parameter;
    ConditionOp op = ConditionOp::IsTrue;
    f32 value = 0.f; // Int 는 반올림해 비교
};

inline constexpr u32 kAnyState = 0xFFFF'FFFEu;
inline constexpr u32 kExitState = 0xFFFF'FFFDu;

struct TransitionDef {
    std::string from;      // 상태 이름, "Any" = Any State
    std::string to;        // 상태 이름, "Exit" = Exit
    std::vector<TransitionConditionDef> conditions;
    f32 duration = 0.2f;   // 혼합 시간 (초). normalizedDuration 이면 원래 상태 길이 비율
    bool normalizedDuration = false;
    bool hasExitTime = false;
    f32 exitTime = 1.f;    // 정규화 (0..1, 1 이상이면 여러 주기 뒤)
    i32 priority = 0;
    bool interruptible = true;
    bool canTransitionToSelf = false; // Any State 전환이 현재 상태로 다시 들어가도 되나
    f32 targetOffset = 0.f;           // 대상 상태 시작 정규화 시간
    Ease ease = Easing::Linear;
};

struct StateDef {
    std::string name;
    u32 motion = kInvalidIndex; // 응용 · 그래프가 정한 동작 번호 (그래프: StateMachine 노드 입력 핀)
    f32 duration = 1.f;         // 정규화 시간 계산용 동작 길이 (그래프는 입력 노드 길이로 덮는다)
    f32 speed = 1.f;
    std::string speedParameter{}; // 비어 있지 않으면 speed × 이 매개변수
    bool loop = true;
    u32 subMachine = kInvalidIndex; // StateMachineDef::subMachines 번호 (하위 상태 머신 상태)
    std::string tag{};                // 응용 정의 (예: "Locomotion")
};

struct StateMachineDef {
    std::string name;
    std::vector<StateDef> states;
    std::vector<TransitionDef> transitions;
    std::string entry;                       // 비면 첫 상태
    std::vector<StateMachineDef> subMachines;
};

// ---- 컴파일 결과 --------------------------------------------------------------------------------------------------
struct CompiledCondition {
    u32 parameter = kInvalidIndex;
    ParameterType type = ParameterType::Float;
    ConditionOp op = ConditionOp::IsTrue;
    f32 value = 0.f;
};

struct CompiledTransition {
    u32 from = 0; // 상태 번호 또는 kAnyState
    u32 to = 0;   // 상태 번호 또는 kExitState
    u32 firstCondition = 0;
    u32 conditionCount = 0;
    f32 duration = 0.f;
    bool normalizedDuration = false;
    bool hasExitTime = false;
    f32 exitTime = 1.f;
    bool interruptible = true;
    bool canTransitionToSelf = false;
    f32 targetOffset = 0.f;
    Ease ease = Easing::Linear;
    u32 definitionIndex = 0;
};

struct CompiledState {
    NameId name{};
    std::string nameString;
    u32 motion = kInvalidIndex;
    f32 duration = 1.f;
    f32 speed = 1.f;
    u32 speedParameter = kInvalidIndex;
    bool loop = true;
    u32 subMachine = kInvalidIndex;
    u32 firstTransition = 0; // transitions() 안 범위 (priority 순)
    u32 transitionCount = 0;
};

class CompiledStateMachine {
public:
    [[nodiscard]] const std::string& name() const noexcept { return m_name; }
    [[nodiscard]] std::span<const CompiledState> states() const noexcept { return m_states; }
    [[nodiscard]] std::span<const CompiledTransition> transitions() const noexcept { return m_transitions; }
    [[nodiscard]] std::span<const CompiledTransition> anyTransitions() const noexcept { return m_any; }
    [[nodiscard]] std::span<const CompiledCondition> conditions() const noexcept { return m_conditions; }
    [[nodiscard]] u32 entry() const noexcept { return m_entry; }
    [[nodiscard]] u32 findState(std::string_view name) const noexcept;
    [[nodiscard]] std::span<const std::shared_ptr<const CompiledStateMachine>> subMachines() const noexcept {
        return m_sub;
    }
    [[nodiscard]] const ParameterLayout& parameters() const noexcept { return *m_params; }
    // 모든 단계 (하위 포함) 의 최대 motion + 1
    [[nodiscard]] u32 motionCount() const noexcept { return m_motionCount; }

private:
    friend Result<std::shared_ptr<const CompiledStateMachine>> compileStateMachine(
        const StateMachineDef&, std::shared_ptr<const ParameterLayout>);
    static Result<std::shared_ptr<const CompiledStateMachine>> compile(const StateMachineDef& def,
                                                                       std::shared_ptr<const ParameterLayout> params,
                                                                       u32 depth);
    std::string m_name;
    std::vector<CompiledState> m_states;
    std::vector<CompiledTransition> m_transitions;
    std::vector<CompiledTransition> m_any;
    std::vector<CompiledCondition> m_conditions;
    std::vector<std::shared_ptr<const CompiledStateMachine>> m_sub;
    std::shared_ptr<const ParameterLayout> m_params;
    u32 m_entry = 0;
    u32 m_motionCount = 0;
};

// 하위 상태 머신 깊이 ≤ 8
[[nodiscard]] Result<std::shared_ptr<const CompiledStateMachine>> compileStateMachine(
    const StateMachineDef& def, std::shared_ptr<const ParameterLayout> parameters);

// ---- 인스턴스 -----------------------------------------------------------------------------------------------------
inline constexpr NameId kStateEnterEvent = NameId::of("kinetoryta.state.enter");
inline constexpr NameId kStateExitEvent = NameId::of("kinetoryta.state.exit");
inline constexpr NameId kTransitionBeginEvent = NameId::of("kinetoryta.transition.begin");
inline constexpr NameId kTransitionEndEvent = NameId::of("kinetoryta.transition.end");

struct ActiveMotion {
    u32 motion = kInvalidIndex;
    f32 weight = 0.f;
    f32 normalizedTime = 0.f; // 주기 소수부 (루프) 또는 [0, 1]
    f32 time = 0.f;           // 초 (상태 진입 후 경과, 속도 반영)
    bool entered = false;     // 이번 갱신에 진입 (그래프가 하위 노드를 초기화)
    u32 depth = 0;
};

struct StateMachineOutput {
    std::vector<ActiveMotion> motions; // 가중치 합 1 (재생 중 할당 없음 — 용량 유지)
};

struct StateMachineCallbacks {
    std::function<void(u32 depth, u32 state, std::string_view name)> onEnter;
    std::function<void(u32 depth, u32 state, std::string_view name)> onExit;
};

class StateMachineInstance {
public:
    StateMachineInstance() = default;
    explicit StateMachineInstance(std::shared_ptr<const CompiledStateMachine> machine);
    void setMachine(std::shared_ptr<const CompiledStateMachine> machine);
    [[nodiscard]] const CompiledStateMachine* machine() const noexcept { return m_machine.get(); }

    // 동작 길이 (그래프가 입력 노드 길이로 채운다). 0 이하면 상태 정의 값
    void setMotionDuration(u32 motion, f32 seconds);
    void setCallbacks(StateMachineCallbacks cb) { m_callbacks = std::move(cb); }
    void setMaxTransitionsPerUpdate(u32 n) noexcept { m_maxTransitions = std::max(1u, n); }
    void setConsumeUnusedTriggers(bool v) noexcept { m_consumeUnused = v; }

    void reset();                         // 진입 상태로
    void forceState(std::string_view name, f32 normalizedTime = 0.f);
    void update(f32 dt, ParameterSet& params, EventQueue* events = nullptr);

    [[nodiscard]] const StateMachineOutput& output() const noexcept { return m_output; }
    [[nodiscard]] u32 currentState() const noexcept { return m_current; }
    [[nodiscard]] std::string_view currentStateName() const noexcept;
    [[nodiscard]] bool inTransition() const noexcept { return m_prev != kInvalidIndex; }
    [[nodiscard]] f32 transitionProgress() const noexcept;
    [[nodiscard]] bool exited() const noexcept { return m_exited; }
    [[nodiscard]] f32 stateNormalizedTime() const noexcept;
    [[nodiscard]] const StateMachineInstance* subInstance(u32 state) const noexcept;
    [[nodiscard]] u32 transitionsLastUpdate() const noexcept { return m_transitionsLastUpdate; }

private:
    struct StateTime {
        f32 time = 0.f;
        f32 prevTime = 0.f;
        bool entered = false;
    };
    void enter(u32 state, f32 normalizedOffset, EventQueue* events);
    bool tryTransitions(std::span<const CompiledTransition> list, ParameterSet& params, EventQueue* events,
                        bool anyState);
    bool conditionsPass(const CompiledTransition& t, const ParameterSet& params) const noexcept;
    void startTransition(const CompiledTransition& t, ParameterSet& params, EventQueue* events);
    [[nodiscard]] f32 stateDuration(u32 state) const noexcept;
    [[nodiscard]] f32 stateSpeed(u32 state, const ParameterSet& params) const noexcept;
    [[nodiscard]] f32 normalized(u32 state, f32 time) const noexcept;
    void emit(EventQueue* events, NameId name, u32 state) const;
    void buildOutput();

    std::shared_ptr<const CompiledStateMachine> m_machine;
    StateMachineCallbacks m_callbacks;
    std::vector<f32> m_motionDurations;
    std::vector<StateTime> m_times;
    std::vector<std::unique_ptr<StateMachineInstance>> m_subs; // 상태마다 (하위 상태 머신이면)
    StateMachineOutput m_output;
    u32 m_current = 0;
    u32 m_prev = kInvalidIndex;
    const CompiledTransition* m_transition = nullptr;
    f32 m_transitionTime = 0.f;
    f32 m_transitionDuration = 0.f;
    u32 m_maxTransitions = 4;
    u32 m_transitionsLastUpdate = 0;
    u32 m_depth = 0;
    bool m_exited = false;
    bool m_consumeUnused = false;
    bool m_started = false;
};

} // namespace kinetoryta
