#pragma once
// 스키닝 데이터 계산 (Skinning 모듈). docs/SKELETAL.md 7장
//
// 단계 분리: 포즈 → 모델 행렬 (pose/Pose.hpp) → 스키닝 팔레트 (여기) → 정점 변형 (CPU) 또는 GPU 버퍼 (상위).
// Kinetoryta 는 GPU 버퍼 생성 · 셰이더 실행 · 렌더링을 하지 않는다. GPU 가 읽을 데이터 배치만 만든다
// (GpuPaletteLayout · packInfluencesForGpu). DirectX 12 · Vulkan · Metal 에 의존하지 않는다.
//
// 영향 (Influence)
//   SkinInfluences4  정점마다 뼈 4 개 (u16 관절 + f32 가중치) — 기본, SIMD 경로
//   SkinInfluences8  정점마다 8 개 (선택) — 스칼라 경로 (두 번의 4-영향 누적)
//   SkinInfluencesVar 가변 (CSR: offsets[v]..offsets[v+1]) — 가져오기 원본 · 축소 전 데이터
//   normalizeWeights · validateInfluences · reduceInfluences (가변 → 4/8, 큰 가중치 우선, 다시 정규화)
//
// 선형 혼합 스키닝 (LBS): v' = Σ wᵢ Mᵢ v. 법선은 Mᵢ 의 3x3 로 변환 후 정규화 (균일 크기 전제 —
//   비균일 크기에서 법선은 역전치가 필요하다. skinNormalsInverseTranspose 옵션으로 정확히 계산한다).
// 이중 쿼터니언 스키닝 (DQS): 부피 보존 (팔꿈치 꺾임의 "사탕 껍질" 현상 없음). 제한:
//   - 크기를 표현하지 못한다. 뼈 행렬에 비균일 · 음수 크기 (det < 0) 가 있으면 그 뼈는 "DQS 불가" 로 분류되고,
//     그 뼈의 영향을 받는 정점은 LBS 로 계산한다 (DualQuatPalette::bonesNeedingLinear 로 보고).
//   - 균일 양수 크기는 DQS 결과에 크기를 따로 곱한다 (정점마다 가중 평균 크기).
//
// 스레드 안전: 함수는 재진입 가능. 정점 범위를 나눠 여러 스레드에서 skin* 을 불러도 된다 (출력이 겹치지 않으면).

#include <span>
#include <vector>

#include <kinetoryta/core/Executor.hpp>
#include <kinetoryta/core/Simd.hpp>
#include <kinetoryta/math/DualQuat.hpp>
#include <kinetoryta/pose/Pose.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct SkinInfluences4 {
    std::vector<u16> joints;  // 4 × vertexCount
    std::vector<f32> weights; // 4 × vertexCount
    [[nodiscard]] usize vertexCount() const noexcept { return weights.size() / 4; }
};

struct SkinInfluences8 {
    std::vector<u16> joints;  // 8 × vertexCount
    std::vector<f32> weights; // 8 × vertexCount
    [[nodiscard]] usize vertexCount() const noexcept { return weights.size() / 8; }
};

struct SkinInfluencesVar {
    std::vector<u32> offsets{0}; // vertexCount + 1
    std::vector<u16> joints;
    std::vector<f32> weights;
    [[nodiscard]] usize vertexCount() const noexcept { return offsets.empty() ? 0 : offsets.size() - 1; }
    void addVertex(std::span<const u16> j, std::span<const f32> w);
};

// 가중치 합을 1 로. 합이 0 인 정점은 (관절 0, 가중치 1) 로 — 반환값 = 그런 정점 수
u32 normalizeWeights(std::span<f32> weights, usize perVertex) noexcept;
u32 normalizeWeights(SkinInfluencesVar& inf) noexcept;
// 관절 번호 범위 · 가중치 유한 · 음수 · 합 (tolerance) 검사
[[nodiscard]] ValidationReport validateInfluences(std::span<const u16> joints, std::span<const f32> weights,
                                                  usize perVertex, u32 paletteSize, f32 sumTolerance = 1e-3f);
// 가변 → 고정 (큰 가중치 우선, 다시 정규화). 잘린 가중치 합의 최댓값을 돌려준다 (품질 지표)
f32 reduceInfluences(const SkinInfluencesVar& in, SkinInfluences4& out);
f32 reduceInfluences(const SkinInfluencesVar& in, SkinInfluences8& out);

// ---- 팔레트 ----------------------------------------------------------------------------------------------------
// palette[i] = model[joint[i]] * inverseBind[i]. jointToBone 이 비어 있으면 관절 i = 뼈 i
// 메시 관절 순서가 골격 순서와 다르면 jointToBone 으로 잇는다 (glTF skin.joints).
struct SkinBinding {
    std::vector<BoneIndex> jointToBone;
    std::vector<Mat4> inverseBind; // 비어 있으면 골격의 inverse bind
};

void computeSkinningPalette(const Skeleton& skeleton, std::span<const Mat4> modelMatrices, std::span<Mat4> palette,
                            const SkinBinding* binding = nullptr) noexcept;

// ---- CPU 스키닝 ------------------------------------------------------------------------------------------------
struct SkinMeshInput {
    std::span<const Vec3> positions;
    std::span<const Vec3> normals; // 비어 있어도 된다
    std::span<const Vec4> tangents; // xyz + w (손잡이) — 비어 있어도 된다
};
struct SkinMeshOutput {
    std::span<Vec3> positions;
    std::span<Vec3> normals;
    std::span<Vec4> tangents;
};

struct SkinOptions {
    bool normalsInverseTranspose = false; // 비균일 크기에서 정확한 법선 (느리다)
    SimdPath forcePath = SimdPath::Scalar;
    bool useActivePath = true; // false 면 forcePath (시험 · 벤치마크)
};

// 4 영향 LBS. vertexBegin..vertexEnd 범위만 (병렬 분할용). end = 0 이면 전체
void skinLinear(const SkinMeshInput& in, const SkinInfluences4& inf, std::span<const Mat4> palette,
                const SkinMeshOutput& out, const SkinOptions& options = {}, usize vertexBegin = 0,
                usize vertexEnd = 0) noexcept;
void skinLinear(const SkinMeshInput& in, const SkinInfluences8& inf, std::span<const Mat4> palette,
                const SkinMeshOutput& out, usize vertexBegin = 0, usize vertexEnd = 0) noexcept;
void skinLinear(const SkinMeshInput& in, const SkinInfluencesVar& inf, std::span<const Mat4> palette,
                const SkinMeshOutput& out, usize vertexBegin = 0, usize vertexEnd = 0) noexcept;
// 정점 범위를 executor 로 나눠 병렬 실행
void skinLinearParallel(Executor& executor, const SkinMeshInput& in, const SkinInfluences4& inf,
                        std::span<const Mat4> palette, const SkinMeshOutput& out, usize grain = 1024);

// ---- Dual Quaternion -----------------------------------------------------------------------------------------
enum class DqsBoneClass : u8 { Rigid, UniformScale, NeedsLinear };

struct DualQuatPalette {
    std::vector<DualQuat> dq;
    std::vector<f32> uniformScale;   // 뼈마다 균일 크기 (Rigid = 1)
    std::vector<DqsBoneClass> classes;
    u32 bonesNeedingLinear = 0;      // 비균일 · 음수 크기 → LBS 로 대체한 뼈 수
};

// 팔레트 행렬에서 만든다. scaleTolerance: 세 축 크기의 상대 차이가 이보다 작으면 균일로 본다
void buildDualQuatPalette(std::span<const Mat4> palette, DualQuatPalette& out, f32 scaleTolerance = 1e-3f);
// 영향 뼈 중 NeedsLinear 가 하나라도 있는 정점은 LBS 로 계산한다 (palette 필요)
void skinDualQuat(const SkinMeshInput& in, const SkinInfluences4& inf, const DualQuatPalette& dqPalette,
                  std::span<const Mat4> palette, const SkinMeshOutput& out, usize vertexBegin = 0,
                  usize vertexEnd = 0) noexcept;

// ---- GPU 데이터 배치 -------------------------------------------------------------------------------------------
enum class GpuPaletteLayout : u8 {
    Mat4ColumnMajor, // 16 f32 / 관절
    Mat3x4RowMajor,  // 12 f32 / 관절 (아핀 행렬의 위 3 행 — 상수 버퍼 절약)
    DualQuat,        // 8 f32 / 관절 (real xyzw, dual xyzw) + 크기 없음
};
[[nodiscard]] usize gpuPaletteFloatsPerJoint(GpuPaletteLayout layout) noexcept;
// out.size() ≥ joints × floatsPerJoint 이어야 한다. 쓴 f32 수를 돌려준다
usize writeGpuPalette(std::span<const Mat4> palette, GpuPaletteLayout layout, std::span<f32> out) noexcept;

// 정점 영향을 GPU 정점 속성으로: 관절 u16×4 (또는 u8×4) + 가중치 unorm8×4 / f32×4
struct GpuInfluenceFormat {
    bool joints8bit = false;  // 관절 ≤ 256 이면 u8
    bool weightsUnorm8 = true; // false 면 f32
};
// 반환: 정점당 바이트. out 은 vertexCount × stride 이상. 관절 범위 초과 · 크기 부족이면 0
usize packInfluencesForGpu(const SkinInfluences4& inf, const GpuInfluenceFormat& fmt, std::span<u8> out) noexcept;

// ---- 스키닝 LOD ------------------------------------------------------------------------------------------------
// 정점 영향 수를 줄인다 (4 → 2 / 1). 영향 수 줄인 사본을 만든다 (런타임 LOD 메시용)
void reduceInfluenceCount(const SkinInfluences4& in, u32 maxInfluences, SkinInfluences4& out);

} // namespace kinetoryta
