#pragma once
// 형태 변환 (Morph 모듈) — 모프 타깃 · 블렌드 셰이프 · 얼굴 표정 · 립싱크 · 정점 애니메이션. docs/SKELETAL.md 8장
//
// 가중치 계산과 정점 처리를 분리한다.
//   MorphWeights      이름 있는 가중치 배열 (클립의 f32 채널 · 립싱크 · 사용자 입력이 쓴다)
//   CorrectiveMorph   다른 타깃 가중치의 곱으로 정해지는 보정 타깃 (예: smile × jawOpen)
//   MorphTargetSet    정점 델타 (희소: 정점 번호 + 위치 · 법선 델타) — CPU 적용 applyMorphTargets
//   GPU: buildDenseMorphBuffer 가 [타깃][정점] 조밀 델타 배열을 만든다. 버퍼 생성 · 셰이더는 상위가 한다.
//
// 스레드 안전: MorphTargetSet 은 만든 뒤 불변. 적용 함수는 재진입 가능.

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <kinetoryta/clip/AnimationClip.hpp>
#include <kinetoryta/core/Name.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct MorphTarget {
    std::string name;
    NameId id{};
    std::vector<u32> indices;     // 희소: 바뀌는 정점 번호 (오름차순)
    std::vector<Vec3> positionDeltas;
    std::vector<Vec3> normalDeltas; // 비어 있어도 된다
};

struct CorrectiveMorph {
    u32 target = 0;              // 이 타깃의 가중치를
    std::vector<u32> drivers;    // 이 타깃들 가중치의 곱으로 정한다
};

class MorphTargetSet {
public:
    // 조밀 델타에서 만든다 (|δ| ≤ threshold 인 정점은 생략)
    u32 addTargetDense(std::string name, std::span<const Vec3> positionDeltas,
                       std::span<const Vec3> normalDeltas = {}, f32 threshold = 1e-6f);
    u32 addTarget(MorphTarget target);
    void addCorrective(CorrectiveMorph c) { m_correctives.push_back(std::move(c)); }
    void setVertexCount(u32 n) noexcept { m_vertexCount = n; }

    [[nodiscard]] Status validate() const;
    [[nodiscard]] u32 targetCount() const noexcept { return static_cast<u32>(m_targets.size()); }
    [[nodiscard]] u32 vertexCount() const noexcept { return m_vertexCount; }
    [[nodiscard]] const MorphTarget& target(u32 i) const noexcept { return m_targets[i]; }
    [[nodiscard]] std::span<const MorphTarget> targets() const noexcept { return m_targets; }
    [[nodiscard]] std::span<const CorrectiveMorph> correctives() const noexcept { return m_correctives; }
    [[nodiscard]] u32 findTarget(NameId id) const noexcept; // 없으면 kInvalidIndex
    [[nodiscard]] usize memoryBytes() const noexcept;

private:
    std::vector<MorphTarget> m_targets;
    std::vector<CorrectiveMorph> m_correctives;
    u32 m_vertexCount = 0;
};

// 가중치 (타깃 순서와 같다)
class MorphWeights {
public:
    MorphWeights() = default;
    explicit MorphWeights(u32 count) : m_weights(count, 0.f) {}
    void resize(u32 count) { m_weights.assign(count, 0.f); }
    void clear() noexcept { std::fill(m_weights.begin(), m_weights.end(), 0.f); }
    void set(u32 i, f32 w) noexcept { m_weights[i] = w; }
    [[nodiscard]] f32 operator[](u32 i) const noexcept { return m_weights[i]; }
    [[nodiscard]] std::span<f32> data() noexcept { return m_weights; }
    [[nodiscard]] std::span<const f32> data() const noexcept { return m_weights; }
    [[nodiscard]] u32 size() const noexcept { return static_cast<u32>(m_weights.size()); }

private:
    std::vector<f32> m_weights;
};

// 혼합: out = lerp(a, b, w)
void blendMorphWeights(const MorphWeights& a, const MorphWeights& b, f32 w, MorphWeights& out) noexcept;
// 보정 타깃 가중치 갱신 (drivers 의 곱, [0,1] 로 고정)
void applyCorrectives(const MorphTargetSet& set, MorphWeights& weights) noexcept;

// 클립의 f32 채널 → 가중치 (채널 이름 = 타깃 이름). 클립 · 타깃 집합마다 한 번 만들어 공유한다
class MorphChannelBinding {
public:
    MorphChannelBinding() = default;
    MorphChannelBinding(const AnimationClip& clip, const MorphTargetSet& set);
    // 채널이 있는 타깃만 덮어쓴다
    void sample(const AnimationClip& clip, f32 time, MorphWeights& out) const noexcept;
    [[nodiscard]] u32 boundCount() const noexcept { return static_cast<u32>(m_pairs.size()); }

private:
    std::vector<std::pair<u32, u32>> m_pairs; // (floatTrack, target)
};

// 립싱크: 음소 (viseme) 가중치 → 타깃 가중치 (사상 표, 한 viseme 이 여러 타깃에 기여 가능)
struct VisemeMapping {
    NameId viseme{};
    u32 target = 0;
    f32 scale = 1.f;
};
void applyVisemes(std::span<const VisemeMapping> map, std::span<const std::pair<NameId, f32>> visemeWeights,
                  MorphWeights& out) noexcept;

// CPU 적용: out = base + Σ wᵢ δᵢ (법선은 더한 뒤 정규화). |w| < epsilon 인 타깃은 건너뛴다
void applyMorphTargets(const MorphTargetSet& set, const MorphWeights& weights, std::span<const Vec3> basePositions,
                       std::span<const Vec3> baseNormals, std::span<Vec3> outPositions, std::span<Vec3> outNormals,
                       f32 epsilon = 1e-5f) noexcept;

// GPU 용 조밀 델타 [target][vertex] (xyz). out.size() = targets × vertices × 3
usize buildDenseMorphBuffer(const MorphTargetSet& set, std::span<f32> out) noexcept;
// GPU 로 보낼 활성 타깃 목록 (가중치 큰 순 maxActive 개) — 셰이더 루프 길이 줄이기
u32 selectActiveMorphs(const MorphWeights& weights, u32 maxActive, std::span<u32> outTargets,
                       std::span<f32> outWeights, f32 epsilon = 1e-5f) noexcept;

// ---- 정점 애니메이션 (프레임별 정점 위치) ----------------------------------------------------------------------
class VertexAnimationClip {
public:
    // frames[f] = 정점 위치 배열 (모든 프레임 길이가 같아야 한다)
    [[nodiscard]] static Result<VertexAnimationClip> create(u32 vertexCount, f32 frameRate,
                                                            std::vector<std::vector<Vec3>> frames, bool looping);
    [[nodiscard]] u32 frameCount() const noexcept { return m_frames; }
    [[nodiscard]] u32 vertexCount() const noexcept { return m_vertices; }
    [[nodiscard]] f32 duration() const noexcept;
    // 두 프레임 사이 선형 보간
    void sample(f32 time, std::span<Vec3> out) const noexcept;

private:
    std::vector<Vec3> m_data; // frame-major
    u32 m_frames = 0;
    u32 m_vertices = 0;
    f32 m_rate = 30.f;
    bool m_looping = false;
};

} // namespace kinetoryta
