#pragma once
// 포즈 혼합 (Blend 모듈). docs/SKELETAL.md 4장
//
// 규칙
//   선형 혼합      이동 · 크기는 선형, 회전은 nlerp (최단 경로 — 반구 보정). SIMD 커널 (core/Simd.hpp) 을 쓴다.
//   가중 혼합      PoseAccumulator: Σ wᵢ·poseᵢ / Σ wᵢ. 회전은 첫 포즈의 반구에 맞춰 더한 뒤 정규화.
//                  가중치 합이 0 이면 결과는 바뀌지 않는다 (호출자가 넣은 기본 포즈 유지).
//   덧셈 (additive) additive = inverse(reference) ∘ source (뼈 로컬). 적용: base ∘ (additive^w).
//                  이동 = base.t + w·Δt, 회전 = base.r * slerp(I, Δr, w), 크기 = base.s ⊙ lerp(1, Δs, w).
//                  기준 자세 (reference) 는 보통 클립의 첫 프레임 또는 rest pose — makeAdditivePose 에 명시한다.
//   덮어쓰기       override = lerp(base, layer, w)
//   마스크         뼈마다 가중치 × 레이어 가중치 (BoneMask)
//
// 1D · 2D 블렌드 스페이스는 샘플 위치 → 가중치만 계산한다 (클립 샘플링 · 시간 동기화는 BlendSpacePlayer 가).
// 2D 는 들로네 삼각분할 + 무게중심 좌표. 볼록 껍질 밖의 입력은 가장 가까운 껍질 위의 점으로 투영한다.
//
// 스레드 안전: 함수는 재진입 가능. 객체는 인스턴스마다.

#include <memory>
#include <span>
#include <vector>

#include <kinetoryta/clip/AnimationClip.hpp>
#include <kinetoryta/pose/Pose.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// out = lerp(a, b, w). out 이 a 또는 b 와 같아도 된다.
void blendPoses(const Pose& a, const Pose& b, f32 w, Pose& out) noexcept;
// 뼈마다 w × mask[i]
void blendPosesMasked(const Pose& a, const Pose& b, f32 w, const BoneMask& mask, Pose& out) noexcept;

class PoseAccumulator {
public:
    void begin(u32 boneCount);
    // 가중치 ≤ 0 은 무시. mask 가 있으면 뼈마다 w × mask
    void add(const Pose& pose, f32 weight, const BoneMask* mask = nullptr);
    // 누적이 없는 뼈 (가중치 합 0) 는 out 의 값을 유지한다
    void finish(Pose& out) const;
    [[nodiscard]] f32 totalWeight() const noexcept { return m_total; }

private:
    std::vector<Vec3> m_t;
    std::vector<Quat> m_r;
    std::vector<Vec3> m_s;
    std::vector<f32> m_w;
    std::vector<Quat> m_ref;
    bool m_hasRef = false;
    bool m_uniform = true; // 마스크 없이만 더했으면 뼈마다 가중치가 같다
    f32 m_total = 0.f;
};

// additive = inverse(reference) ∘ source (뼈 로컬)
void makeAdditivePose(const Pose& source, const Pose& reference, Pose& additive) noexcept;
// base ← base ∘ additive^weight (mask 가 있으면 뼈마다 weight × mask)
void applyAdditivePose(Pose& base, const Pose& additive, f32 weight, const BoneMask* mask = nullptr) noexcept;
// 덧셈 클립 만들기: 모든 키에서 reference 포즈 (보통 클립의 0 초 프레임) 를 뺀다
[[nodiscard]] Result<std::shared_ptr<const AnimationClip>> makeAdditiveClip(const AnimationClip& source,
                                                                           const Skeleton& skeleton,
                                                                           f32 referenceTime = 0.f);
[[nodiscard]] Result<std::shared_ptr<const AnimationClip>> makeAdditiveClip(const AnimationClip& source,
                                                                           const Skeleton& skeleton,
                                                                           const Pose& reference);

// ---- 레이어 ---------------------------------------------------------------------------------------------------
enum class LayerBlendMode : u8 { Override, Additive };

struct PoseLayer {
    const Pose* pose = nullptr;
    f32 weight = 1.f;
    LayerBlendMode mode = LayerBlendMode::Override;
    const BoneMask* mask = nullptr; // 상체 · 하체 등
};

// base 위에 레이어를 차례로 쌓는다 (앞 레이어가 아래)
void applyLayers(Pose& base, std::span<const PoseLayer> layers) noexcept;

// ---- 블렌드 스페이스 -------------------------------------------------------------------------------------------
struct BlendSample {
    u32 index = 0; // 샘플 번호
    f32 weight = 0.f;
};

// 1D: 위치 순으로 정렬. 입력은 양 끝으로 고정. 결과는 최대 2 개
class BlendSpace1D {
public:
    void clear() noexcept { m_positions.clear(); m_order.clear(); }
    u32 addSample(f32 position);
    // 같은 위치의 샘플이 있으면 InvalidArgument
    [[nodiscard]] Status build();
    // out 은 최대 2 칸. 쓴 개수를 돌려준다
    u32 evaluate(f32 x, std::span<BlendSample> out) const noexcept;
    [[nodiscard]] u32 sampleCount() const noexcept { return static_cast<u32>(m_positions.size()); }
    [[nodiscard]] f32 position(u32 i) const noexcept { return m_positions[i]; }

private:
    std::vector<f32> m_positions;
    std::vector<u32> m_order;
};

// 2D: 들로네 삼각분할 (build). 샘플 3 개 미만 · 모두 한 직선 위면 가장 가까운 선분 · 점으로 대체한다.
class BlendSpace2D {
public:
    struct Triangle {
        u32 a = 0, b = 0, c = 0;
    };
    void clear() noexcept { m_points.clear(); m_tris.clear(); m_hull.clear(); }
    u32 addSample(Vec2 position);
    [[nodiscard]] Status build(); // 겹치는 점이면 InvalidArgument
    // out 은 최대 3 칸
    u32 evaluate(Vec2 p, std::span<BlendSample> out) const noexcept;
    [[nodiscard]] std::span<const Triangle> triangles() const noexcept { return m_tris; }
    [[nodiscard]] u32 sampleCount() const noexcept { return static_cast<u32>(m_points.size()); }
    [[nodiscard]] Vec2 position(u32 i) const noexcept { return m_points[i]; }

private:
    u32 evaluateSegment(Vec2 p, u32 a, u32 b, std::span<BlendSample> out) const noexcept;
    std::vector<Vec2> m_points;
    std::vector<Triangle> m_tris;
    std::vector<std::pair<u32, u32>> m_hull; // 볼록 껍질 변
    bool m_collinear = false;
};

// 가중치에 따른 동기화된 재생 길이 (보행 주기 맞춤): Σ wᵢ·durationᵢ
[[nodiscard]] f32 syncedDuration(std::span<const BlendSample> samples, std::span<const f32> durations) noexcept;

// 블렌드 스페이스 샘플 클립들을 정규화 시간으로 동기화해 샘플링 · 혼합한다.
// scratch 는 호출자가 재사용 (재생 중 할당 없음).
struct BlendSpaceClip {
    const AnimationClip* clip = nullptr;
    const ClipBinding* binding = nullptr;
};
void sampleBlendSpace(std::span<const BlendSpaceClip> clips, std::span<const BlendSample> weights,
                      f32 normalizedTime, const Skeleton& skeleton, Pose& scratch, PoseAccumulator& acc,
                      Pose& out);

} // namespace kinetoryta
