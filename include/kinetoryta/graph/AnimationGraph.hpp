#pragma once
// 노드 기반 애니메이션 그래프 (Graph 모듈). docs/GRAPH.md
//
// 세 단계
//   GraphDef        편집용 데이터 — 노드 (종류 · 이름 · 입력 연결 · 속성 가방) + 매개변수 + 자원. 직렬화 · 에디터용.
//                   에디터는 nodeMetadata() 로 노드 종류별 입력 핀 · 속성 이름 · 기본값을 얻는다 (GUI 는 SDK 밖).
//   compileGraph    검증 (연결 · 입력 수 · 자원 번호 · 매개변수 타입 · 뼈 이름) · 순환 검출 · 출력에서 닿지 않는 노드 제거 ·
//                   실행 순서 (의존 먼저) · 포즈 버퍼 재사용 배정 · 클립 바인딩 생성 → CompiledGraph (불변, 공유)
//   GraphInstance   캐릭터마다. 매개변수 값 · 노드 상태 (시간 · 상태 머신 · 선택) · 포즈 버퍼. 재생 중 힙 할당 없음.
//
// 갱신 (update): 출력에서 입력 쪽으로 가중치를 전파한다 (상태 머신 · 선택 노드는 이때 갱신된다). 가중치가 0 인
// 노드는 시간을 진행하지 않고 평가도 하지 않는다 (relevancy). 클립 노드는 이벤트 (가중치 포함) · 루트 모션을 낸다.
// 평가 (evaluate): 실행 순서대로 관련 노드만 포즈를 계산한다.
// 상태 진입 · 선택 전환 시 해당 입력 아래 노드들의 시간을 처음으로 되돌린다 (resetOnEnter).
//
// 스레드 안전: CompiledGraph 불변. GraphInstance 는 한 스레드 (서로 다른 인스턴스는 병렬 가능).

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include <kinetoryta/blend/Blend.hpp>
#include <kinetoryta/constraint/Constraint.hpp>
#include <kinetoryta/diagnostics/Profiler.hpp>
#include <kinetoryta/kinematics/Ik.hpp>
#include <kinetoryta/retargeting/Retarget.hpp>
#include <kinetoryta/skeletal/RootMotion.hpp>
#include <kinetoryta/state_machine/StateMachine.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

enum class NodeType : u8 {
    Output,
    ClipPlayer,
    Blend,
    AdditiveBlend,
    LayerBlend,
    BlendSpace1D,
    BlendSpace2D,
    StateMachine,
    Sequence,
    Selector,
    PoseCache,
    BoneMask,
    IK,
    Constraint,
    Retarget,
    Procedural,
    Custom,
    Count
};

using PropertyValue = std::variant<f32, i32, bool, std::string, Vec2, Vec3>;
enum class PropertyKind : u8 { Float, Int, Bool, String, Vector2, Vector3 };

struct NodeProperty {
    std::string name;
    PropertyValue value;
};

struct NodeDef {
    NodeType type = NodeType::Output;
    std::string name;
    std::vector<u32> inputs; // 입력 노드 번호 (핀 순서)
    std::vector<NodeProperty> properties;
    Vec2 editorPosition{};   // 에디터 전용 (런타임은 무시)

    NodeDef& set(std::string name, PropertyValue value);
    [[nodiscard]] const PropertyValue* find(std::string_view name) const noexcept;
    [[nodiscard]] f32 getFloat(std::string_view name, f32 fallback) const noexcept;
    [[nodiscard]] i32 getInt(std::string_view name, i32 fallback) const noexcept;
    [[nodiscard]] bool getBool(std::string_view name, bool fallback) const noexcept;
    [[nodiscard]] std::string_view getString(std::string_view name) const noexcept;
    [[nodiscard]] Vec2 getVec2(std::string_view name, Vec2 fallback) const noexcept;
};

// ---- 노드 메타데이터 (에디터 · 검증) ---------------------------------------------------------------------------------
struct PropertyMeta {
    const char* name;
    PropertyKind kind;
    const char* description;
};
struct NodeMetadata {
    NodeType type;
    const char* name;
    const char* category;
    const char* description;
    u32 minInputs;
    u32 maxInputs; // kUnbounded = 제한 없음
    std::span<const char* const> inputNames; // 고정 핀 이름 (가변 입력은 마지막 이름 + 번호)
    std::span<const PropertyMeta> properties; // "{i}" 가 든 이름은 입력 · 샘플 번호마다 반복
};
inline constexpr u32 kUnbounded = 0xFFFF'FFFFu;
[[nodiscard]] const NodeMetadata& nodeMetadata(NodeType type) noexcept;
[[nodiscard]] const char* nodeTypeName(NodeType type) noexcept;

// ---- 사용자 노드 · 절차적 콜백 --------------------------------------------------------------------------------------
struct GraphContext {
    const Skeleton* skeleton = nullptr;
    ParameterSet* parameters = nullptr;
    f32 dt = 0.f;
    f32 weight = 1.f; // 이 노드의 전파된 가중치
};

// Custom 노드: 인스턴스마다 하나 (팩토리로 만든다)
class AnimNode {
public:
    virtual ~AnimNode() = default;
    virtual void reset() {}
    virtual void update(const GraphContext& ctx) = 0;
    // inputs: 입력 포즈 (가중치 0 으로 평가 안 된 입력은 nullptr)
    virtual void evaluate(const GraphContext& ctx, std::span<const Pose* const> inputs, Pose& out) = 0;
    // 입력 i 의 가중치 (기본: 모두 1)
    [[nodiscard]] virtual f32 inputWeight(u32 input) const { return input == 0 ? 1.f : 0.f; }
    [[nodiscard]] virtual f32 duration() const { return 0.f; }
};
using AnimNodeFactory = std::function<std::unique_ptr<AnimNode>()>;

// Procedural 노드: pose (입력 포즈) 를 고친다. time = 노드 누적 시간
using ProceduralFn = std::function<void(const GraphContext& ctx, f32 time, Pose& pose)>;

struct GraphResources {
    std::vector<std::shared_ptr<const AnimationClip>> clips;
    std::vector<BoneMask> masks;
    std::vector<StateMachineDef> stateMachines;
    std::vector<std::shared_ptr<const ConstraintStack>> constraints; // compile() 된 것
    std::vector<std::shared_ptr<const Retargeter>> retargeters;
    std::vector<ProceduralFn> procedurals;
    std::vector<AnimNodeFactory> customNodes;
};

struct GraphDef {
    std::string name;
    u32 version = 1;
    std::vector<ParameterDef> parameters;
    std::vector<NodeDef> nodes;
    u32 output = kInvalidIndex; // Output 노드 번호
    GraphResources resources;

    u32 addNode(NodeType type, std::string name, std::vector<u32> inputs = {});
    [[nodiscard]] u32 findNode(std::string_view name) const noexcept;
};

// ---- 컴파일 결과 --------------------------------------------------------------------------------------------------
struct CompiledNode {
    NodeType type = NodeType::Output;
    std::string name;
    u32 definitionIndex = 0;          // GraphDef::nodes 번호 (디버깅 · 에디터 연동)
    std::vector<u32> inputs;          // 컴파일된 노드 번호
    u32 buffer = kInvalidIndex;       // 포즈 버퍼
    f32 duration = 0.f;               // 정적 길이 (상태 머신 정규화 시간 · 시퀀스)
    // 공통 속성
    f32 weight = 1.f;
    u32 weightParam = kInvalidIndex;
    f32 speed = 1.f;
    u32 speedParam = kInvalidIndex;
    bool loop = true;
    bool rootMotion = true;
    f32 startTime = 0.f;
    u32 resource = kInvalidIndex;     // 클립 · 마스크 · 상태 머신 · 제약 · 리타기터 · 절차 · 사용자 노드
    u32 resource2 = kInvalidIndex;    // Retarget: 소스 클립
    // 종류별
    std::vector<u32> clips;           // 블렌드 스페이스 샘플 클립
    std::vector<std::shared_ptr<const ClipBinding>> bindings;
    BlendSpace1D space1D;
    BlendSpace2D space2D;
    u32 xParam = kInvalidIndex, yParam = kInvalidIndex;
    std::vector<f32> layerWeights;
    std::vector<u32> layerWeightParams;
    std::vector<u32> layerMasks;
    std::vector<LayerBlendMode> layerModes;
    u32 indexParam = kInvalidIndex;   // Selector
    i32 index = 0;
    f32 fade = 0.f;
    bool resetOnSwitch = true;
    IkChain chain;                    // IK
    IkAlgorithm algorithm = IkAlgorithm::Fabrik;
    bool twoBone = false;
    u32 targetParam = kInvalidIndex;
    u32 poleParam = kInvalidIndex;
    u32 iterations = 16;
    f32 tolerance = 1e-3f;
    std::shared_ptr<const CompiledStateMachine> machine;
};

class CompiledGraph {
public:
    [[nodiscard]] const std::string& name() const noexcept { return m_name; }
    [[nodiscard]] std::span<const CompiledNode> nodes() const noexcept { return m_nodes; }
    [[nodiscard]] std::span<const u32> executionOrder() const noexcept { return m_order; } // 의존 먼저, 출력 마지막
    [[nodiscard]] u32 outputNode() const noexcept { return m_output; }
    [[nodiscard]] u32 poseBufferCount() const noexcept { return m_bufferCount; }
    [[nodiscard]] const std::shared_ptr<const ParameterLayout>& parameters() const noexcept { return m_params; }
    [[nodiscard]] const std::shared_ptr<const Skeleton>& skeleton() const noexcept { return m_skeleton; }
    [[nodiscard]] const GraphResources& resources() const noexcept { return m_resources; }
    [[nodiscard]] const ValidationReport& report() const noexcept { return m_report; } // 경고 (닿지 않는 노드 등)
    // 정의 노드 번호 → 컴파일된 번호 (제거된 노드는 kInvalidIndex)
    [[nodiscard]] u32 compiledIndex(u32 definitionIndex) const noexcept;
    // 의존 분석: node 가 (직 · 간접으로) 의존하는 노드들
    [[nodiscard]] std::vector<u32> dependencies(u32 node) const;

private:
    friend Result<std::shared_ptr<const CompiledGraph>> compileGraph(const GraphDef&, std::shared_ptr<const Skeleton>);
    std::string m_name;
    std::vector<CompiledNode> m_nodes;
    std::vector<u32> m_order;
    std::vector<u32> m_defToCompiled;
    u32 m_output = kInvalidIndex;
    u32 m_bufferCount = 0;
    std::shared_ptr<const ParameterLayout> m_params;
    std::shared_ptr<const Skeleton> m_skeleton;
    GraphResources m_resources;
    ValidationReport m_report;
};

[[nodiscard]] Result<std::shared_ptr<const CompiledGraph>> compileGraph(const GraphDef& def,
                                                                       std::shared_ptr<const Skeleton> skeleton);

// ---- 인스턴스 -----------------------------------------------------------------------------------------------------
struct NodeDebugInfo {
    f32 weight = 0.f;
    f32 time = 0.f;
    f32 normalizedTime = 0.f;
    bool evaluated = false;
    u64 nanoseconds = 0;   // 프로파일링이 켜져 있으면 마지막 평가 시간
    u32 activeInput = kInvalidIndex; // Selector · Sequence · StateMachine (가장 무거운 입력)
};

class GraphInstance {
public:
    explicit GraphInstance(std::shared_ptr<const CompiledGraph> graph);
    ~GraphInstance();
    GraphInstance(GraphInstance&&) noexcept;
    GraphInstance& operator=(GraphInstance&&) noexcept;

    [[nodiscard]] ParameterSet& parameters() noexcept { return m_params; }
    [[nodiscard]] const CompiledGraph& graph() const noexcept { return *m_graph; }
    void setEventPolicy(const EventPolicy& p) noexcept { m_policy = p; }
    void setProfiling(bool enabled) noexcept { m_profiling = enabled; }

    void reset();
    void update(f32 dt, EventQueue* events = nullptr);
    // 로컬 포즈 (out 은 골격 크기로 맞춘다). lodMask: 뼈 LOD
    void evaluate(Pose& out, const BoneMask* lodMask = nullptr);

    [[nodiscard]] const RootMotionDelta& rootMotionDelta() const noexcept { return m_rootMotion; }
    [[nodiscard]] std::span<const NodeDebugInfo> debugInfo() const noexcept { return m_debug; }
    [[nodiscard]] const StateMachineInstance* stateMachine(u32 compiledNode) const noexcept;
    [[nodiscard]] u64 lastEvaluateNanoseconds() const noexcept { return m_lastEvalNs; }
    [[nodiscard]] usize memoryBytes() const noexcept;

private:
    struct NodeState;
    void resetSubtree(u32 node);
    void propagate(f32 dt);
    void advance(u32 node, f32 dt, EventQueue* events);
    void evaluateNode(u32 node, const BoneMask* lodMask);

    std::shared_ptr<const CompiledGraph> m_graph;
    ParameterSet m_params;
    std::vector<NodeState> m_state;
    std::vector<Pose> m_buffers;
    std::vector<f32> m_weights;
    std::vector<u8> m_resetFlags;
    std::vector<NodeDebugInfo> m_debug;
    std::vector<const Pose*> m_inputScratch;
    PoseAccumulator m_acc;
    Pose m_scratch;
    Retargeter::Scratch m_retargetScratch;
    ConstraintStack::Scratch m_constraintScratch;
    RootMotionDelta m_rootMotion;
    f32 m_rootWeight = 0.f;
    EventPolicy m_policy;
    bool m_profiling = false;
    u64 m_lastEvalNs = 0;
};

} // namespace kinetoryta
