#pragma once
// 애니메이션 LOD · 대량 평가 (Skeletal 모듈). docs/SKELETAL.md 9장
//
// 입력 (거리 · 가시성 · 중요도) 은 응용이 넘긴다 — Kinetoryta 는 카메라를 모른다.
// 정책
//   - 시간 · 이벤트는 LOD 와 무관하게 매 갱신 진행한다 (AnimationPlayer::update). 게임 플레이 이벤트가 빠지지 않는다.
//   - LOD 는 "포즈 평가" 만 줄인다: 갱신 주기 (N 프레임마다), 뼈 LOD (깊이 · 마스크), IK · 제약 단순화 플래그.
//   - 보이지 않는 캐릭터는 invisibleUpdate 정책을 따른다 (포즈 갱신 안 함 / 낮은 주기 / 항상).
//   - 예산: 프레임당 평가할 수 있는 캐릭터 수가 정해지면 우선순위 (중요도 · 거리 · 마지막 평가 후 지난 프레임) 순으로 고른다.
//     밀린 캐릭터는 이전 포즈를 재사용한다 (Pose Reuse).
//
// 스레드 안전: decideLod · selectByBudget 은 순수 함수. evaluateBatch 는 executor 로 캐릭터를 나눠 병렬 평가한다 —
// 캐릭터끼리 데이터를 공유하지 않아야 한다 (클립 · 골격 공유는 읽기 전용이라 괜찮다).

#include <span>
#include <vector>

#include <kinetoryta/core/Executor.hpp>
#include <kinetoryta/player/AnimationPlayer.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

enum class InvisibleUpdate : u8 { Skip, Reduced, Always };

struct LodLevel {
    f32 maxDistance = 0.f;     // 이 거리까지 이 단계
    u32 updateInterval = 1;    // N 프레임마다 포즈 평가
    u32 maxBoneDepth = 0xFFFF; // 뼈 LOD (깊이 제한)
    bool simplifiedIk = false;
    bool skipConstraints = false;
};

struct LodSettings {
    std::vector<LodLevel> levels;          // 거리 오름차순. 비어 있으면 항상 단계 0 · 매 프레임
    InvisibleUpdate invisible = InvisibleUpdate::Reduced;
    u32 invisibleInterval = 8;
};

struct LodInput {
    f32 distance = 0.f;
    bool visible = true;
    f32 importance = 1.f; // 우선순위 (플레이어 캐릭터 = 크게)
};

struct LodDecision {
    u32 level = 0;
    u32 updateInterval = 1;
    u32 maxBoneDepth = 0xFFFF;
    bool evaluatePose = true; // 이번 프레임에 포즈를 평가하는가 (frameIndex + phase 기준)
    bool simplifiedIk = false;
    bool skipConstraints = false;
};

// phase: 캐릭터마다 다른 값 (보통 번호) — 같은 간격의 캐릭터들이 한 프레임에 몰리지 않게 엇갈린다
[[nodiscard]] LodDecision decideLod(const LodSettings& settings, const LodInput& input, u64 frameIndex,
                                    u32 phase) noexcept;

// 예산: 평가하려는 캐릭터 (wants[i] = true) 중 최대 budget 개를 고른다.
// 우선순위 = importance × (1 + framesSinceEval) / (1 + distance). 결과 순서 = 우선순위 순
u32 selectByBudget(std::span<const LodInput> inputs, std::span<const u8> wants, std::span<const u32> framesSinceEval,
                   u32 budget, std::vector<u32>& selected);

// ---- 대량 평가 ------------------------------------------------------------------------------------------------
struct CharacterInstance {
    AnimationPlayer* player = nullptr;
    Pose* pose = nullptr;               // 로컬 포즈 (출력)
    std::span<Mat4> modelMatrices;      // 비어 있지 않으면 계층 변환까지
    std::span<Mat4> skinningPalette;    // 비어 있지 않으면 스키닝 팔레트까지
    const BoneMask* lodMask = nullptr;  // 뼈 LOD
    bool evaluatePose = true;           // false 면 update 만 (이벤트 · 루트 모션)
};

struct BatchStats {
    u32 updated = 0;
    u32 evaluated = 0;
};

// 1) 모든 캐릭터 update (dt)  2) evaluatePose 인 캐릭터만 포즈 · 행렬 · 팔레트
// 이벤트는 캐릭터마다 eventQueues[i] (비어 있으면 수집 안 함) — 스레드끼리 큐를 공유하지 않는다
BatchStats evaluateBatch(Executor& executor, std::span<CharacterInstance> characters, f32 dt,
                         std::span<EventQueue> eventQueues = {}, usize grain = 8);

} // namespace kinetoryta
