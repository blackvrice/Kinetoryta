#pragma once
// Kinetoryta ↔ Cytoryta 어댑터 — 애니메이션 Component · System. Kinetoryta 자체는 ECS 없이 동작한다 (이 파일은 선택).
//
// Component (모두 엔티티별 런타임 상태 — 클립 · 골격 · 컴파일된 그래프는 shared_ptr<const> 로 공유, 복사 없음)
//   SkeletonComponent          공유 골격
//   AnimationPlayerComponent   AnimationPlayer (클립 재생 · 교차 페이드)
//   AnimationGraphComponent    GraphInstance (상태 머신 · 블렌드 트리) — 플레이어 대신
//   PoseComponent              로컬 포즈 + 모델 행렬
//   SkinningPaletteComponent   스키닝 팔레트 (GPU 버퍼는 Graphics SDK · 응용 몫)
//   RootMotionComponent        이번 틱 델타 + 누적 (실제 이동 · 충돌은 상위 시스템)
//   AnimationEventsComponent   이번 틱 이벤트 (발소리 · 공격 타이밍 — 판정은 게임 로직이)
//   AnimationLODComponent      갱신 간격 (외부가 거리 · 가시성으로 정한다). 건너뛴 시간은 다음 갱신에 합쳐 이벤트 누락 없음
//   IKComponent                Two-Bone IK 목표 (모델 공간)
//   MorphComponent             모프 가중치 (메시 변형은 렌더러)
//
// System (registerAnimationSystems)
//   kinetoryta.animation.update    Update      플레이어 · 그래프 갱신 + 포즈 평가 (엔티티별 독립 → parallelEach)
//   kinetoryta.animation.ik        Update      after update
//   kinetoryta.animation.skinning  PostUpdate  모델 행렬 · 팔레트
// 결정론: 같은 입력 · 같은 틱 순서면 같은 결과 (같은 플랫폼). parallelEach 는 엔티티끼리 공유 상태가 없어 Worker 수와 무관.
// 이 Component 들은 Hashed · Persistent 가 아니다 (런타임 캐시) — 저장 · 복제는 클립 이름 · 재생 시간 같은 게임 상태로 한다.
#include <memory>
#include <vector>

#include <kinetoryta/event/Event.hpp>
#include <kinetoryta/graph/AnimationGraph.hpp>
#include <kinetoryta/kinematics/Ik.hpp>
#include <kinetoryta/morph/Morph.hpp>
#include <kinetoryta/player/AnimationPlayer.hpp>
#include <kinetoryta/skeletal/RootMotion.hpp>

#include <cytoryta/component/Component.hpp>
#include <cytoryta/scheduler/Scheduler.hpp>
#include <cytoryta/world/World.hpp>

namespace kinetoryta::integration::cytoryta {

struct SkeletonComponent {
    std::shared_ptr<const Skeleton> skeleton;
};
struct AnimationPlayerComponent {
    AnimationPlayer player;
};
struct AnimationGraphComponent {
    GraphInstance instance;
};
struct PoseComponent {
    Pose pose;
    std::vector<Mat4> model; // 모델 공간 (skinning 시스템이 채운다)
};
struct SkinningPaletteComponent {
    std::vector<Mat4> palette;
};
struct RootMotionComponent {
    RootMotionDelta delta;           // 이번 갱신
    RootMotionAccumulator accumulated;
};
struct AnimationEventsComponent {
    EventQueue events;               // 매 갱신 전에 비운다
};
struct AnimationLODComponent {
    u32 updateInterval = 1;          // 1 = 매 틱. N = N 틱마다 (건너뛴 dt 를 모아 한 번에)
    u32 phase = 0;                   // 엔티티마다 다르게 주면 부하가 고르게 퍼진다
    bool evaluatePose = true;        // false = 이벤트 · 루트 모션만 (보이지 않는 캐릭터)
    const BoneMask* boneMask = nullptr; // 뼈 LOD
    f32 pendingDt = 0.f;             // 내부
};
struct TwoBoneIkGoal {
    BoneIndex upper = kInvalidIndex, mid = kInvalidIndex, end = kInvalidIndex;
    Vec3 target{};                   // 모델 공간
    Vec3 pole{};                     // 모델 공간
    f32 weight = 1.f;
    bool usePole = true;
    bool enabled = true;
    IkResult lastResult{};
};
struct IKComponent {
    std::vector<TwoBoneIkGoal> goals;
};
struct MorphComponent {
    MorphWeights weights;
};

struct AnimationSystemOptions {
    ::cytoryta::PhaseId updatePhase = ::cytoryta::phase::Update;
    ::cytoryta::PhaseId skinningPhase = ::cytoryta::phase::PostUpdate;
    usize minEntitiesPerChunk = 8;   // parallelEach 조각 크기
    bool skinning = true;
    bool ik = true;
};

// 세 System 을 등록한다 (이름은 위 표). 다른 System 은 이 이름으로 before/after 를 걸 수 있다.
[[nodiscard]] Status registerAnimationSystems(::cytoryta::Scheduler& scheduler, const AnimationSystemOptions& options = {});

// 편의: 플레이어 기반 캐릭터에 필요한 Component 를 한꺼번에 붙인다 (구조 잠금이 없을 때)
AnimationPlayerComponent& addAnimatedCharacter(::cytoryta::World& world, ::cytoryta::EntityId entity,
                                               std::shared_ptr<const Skeleton> skeleton, bool skinning = true);
// 그래프 기반
AnimationGraphComponent& addGraphCharacter(::cytoryta::World& world, ::cytoryta::EntityId entity,
                                           std::shared_ptr<const CompiledGraph> graph, bool skinning = true);

inline constexpr const char* kUpdateSystem = "kinetoryta.animation.update";
inline constexpr const char* kIkSystem = "kinetoryta.animation.ik";
inline constexpr const char* kSkinningSystem = "kinetoryta.animation.skinning";

} // namespace kinetoryta::integration::cytoryta

CYTORYTA_COMPONENT(kinetoryta::integration::cytoryta::SkeletonComponent, "kinetoryta.skeleton", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(kinetoryta::integration::cytoryta::AnimationPlayerComponent, "kinetoryta.animation_player", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(kinetoryta::integration::cytoryta::AnimationGraphComponent, "kinetoryta.animation_graph", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(kinetoryta::integration::cytoryta::PoseComponent, "kinetoryta.pose", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(kinetoryta::integration::cytoryta::SkinningPaletteComponent, "kinetoryta.skinning_palette", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(kinetoryta::integration::cytoryta::RootMotionComponent, "kinetoryta.root_motion", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(kinetoryta::integration::cytoryta::AnimationEventsComponent, "kinetoryta.animation_events", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(kinetoryta::integration::cytoryta::AnimationLODComponent, "kinetoryta.animation_lod", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(kinetoryta::integration::cytoryta::IKComponent, "kinetoryta.ik", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(kinetoryta::integration::cytoryta::MorphComponent, "kinetoryta.morph", 1, cytoryta::ComponentFlags::None);
