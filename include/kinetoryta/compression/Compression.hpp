#pragma once
// 애니메이션 압축 (Compression 모듈). docs/COMPRESSION.md
//
// 파이프라인 (오프라인 · 도구 시점)
//   1) 균일 재샘플링: 뼈 트랙을 클립 sampleRate 로 프레임 0..N 에서 샘플링 (원래 키 시각과 무관한 임의 접근 구조)
//   2) 채널 분류: 기본 자세와 같으면 제거 (Rest) · 모든 프레임이 허용 오차 안이면 상수 (Constant, f32 원값 저장)
//   3) 키프레임 축소 (Redundant Key Removal): 선형 · nlerp 보간으로 허용 오차 안에서 다시 만들 수 있는 프레임 제거
//   4) 양자화 (Variable Bit Rate): 이동 · 크기는 트랙별 범위 [min, min+extent] 로 성분당 1..24 비트,
//      회전은 smallest-three (가장 큰 성분 생략 + 2 비트 번호, 나머지 셋 ±1/√2 범위) 성분당 4..20 비트.
//      트랙마다 오차를 넘지 않는 가장 작은 비트 수를 찾는다.
//   5) 오차 검증 (Error Threshold): 모델 공간에서 뼈마다 가상 정점 (shellDistance 떨어진 점) 의 위치 오차를 재고,
//      maxPoseError 를 넘는 뼈가 있으면 그 뼈와 조상들의 허용 오차를 반으로 줄여 다시 압축한다 (최대 8 회).
//      끝내 못 맞추면 오류가 아니라 stats.thresholdMet = false 로 알린다.
//
// 런타임
//   - 임의 접근 샘플링 (Random Access Sampling): 채널마다 키 프레임 번호 배열 (이진 탐색 + 커서 캐시) 과 고정 폭 비트열.
//     키 하나의 위치 = bitOffset + k × keyBits → O(1) 해독. 메모리 할당 없음.
//   - 전체 해제 (Runtime Decompression): decompress() → AnimationClip (도구 · 편집용).
//   - 이벤트 · 마커 · f32 채널 · 루트 모션 설정 · 메타데이터는 압축하지 않은 "껍데기 클립" (shell) 에 그대로 둔다.
//
// 파일 저장: Serialization 모듈이 CompressedClipData 를 청크로 쓴다 (델타 인코딩 · varint 는 거기서).
// 스레드 안전: CompressedClip 은 불변 (공유). 샘플링 캐시는 인스턴스마다.

#include <memory>
#include <span>
#include <string>
#include <vector>

#include <kinetoryta/clip/AnimationClip.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct CompressionSettings {
    f32 translationTolerance = 1e-4f; // 미터 (로컬)
    f32 rotationTolerance = 2e-4f;    // 라디안 (로컬)
    f32 scaleTolerance = 1e-4f;
    f32 maxPoseError = 1e-3f;         // 미터 — 모델 공간 가상 정점 오차 목표
    f32 shellDistance = 0.1f;         // 가상 정점 거리 (뼈 기준). 캐릭터 크기에 맞춘다
    bool keyReduction = true;
    bool removeRestChannels = true;   // 기본 자세와 같은 채널 제거 (샘플링 시 out 의 값 유지 — 보통 rest)
    u32 maxIterations = 8;
};

enum class ChannelKind : u8 { Rest, Constant, Animated };
enum class ChannelType : u8 { Translation, Rotation, Scale };

struct CompressedChannel {
    ChannelKind kind = ChannelKind::Rest;
    u8 bits = 0;          // 성분당 비트 (Animated)
    u32 firstKey = 0;     // keyFrames 안 시작
    u32 keyCount = 0;
    u64 bitOffset = 0;    // bitstream 안 시작 비트
    Vec4 constant{};      // Constant: 값 (회전은 xyzw)
    Vec3 rangeMin{};      // Animated 이동 · 크기
    Vec3 rangeExtent{};
};

struct CompressedTrack {
    std::string bone;
    NameId boneId{};
    CompressedChannel channels[3]; // ChannelType 순서
};

// 직렬화 · 검증 경계 (Serialization 모듈이 그대로 읽고 쓴다)
struct CompressedClipData {
    u32 frameCount = 0;              // 프레임 0..frameCount-1
    f32 sampleRate = 30.f;
    std::vector<CompressedTrack> tracks;
    std::vector<u16> keyFrames;      // 채널별 키 프레임 번호 (오름차순, 첫 키 0 · 마지막 키 frameCount-1)
    std::vector<u8> bitstream;       // 끝에 8 바이트 여유 (64 비트 읽기)
    std::shared_ptr<const AnimationClip> shell; // 뼈 트랙 없는 클립 (이름 · 길이 · 이벤트 …)
};

struct CompressionStats {
    usize originalBytes = 0;    // 원래 클립 키 데이터
    usize compressedBytes = 0;  // 압축 결과 (비트열 + 키 번호 + 채널 머리)
    f64 ratio = 0.0;            // original / compressed
    f64 compressSeconds = 0.0;
    u32 restChannels = 0, constantChannels = 0, animatedChannels = 0;
    u64 keptKeys = 0, totalFrames = 0; // 애니메이션 채널의 남은 키 · 전체 프레임
    f32 maxTranslationError = 0.f;  // 로컬 (미터)
    f32 maxRotationError = 0.f;     // 로컬 (라디안)
    f32 maxPoseError = 0.f;         // 모델 공간 가상 정점 (미터)
    u32 iterations = 0;
    bool thresholdMet = true;
};

class CompressedClip;

struct CompressedSamplingCache {
    std::vector<u32> cursors; // 채널마다
};

class CompressedClip {
public:
    [[nodiscard]] static Result<std::shared_ptr<const CompressedClip>> compress(const AnimationClip& clip,
                                                                              const Skeleton& skeleton,
                                                                              const CompressionSettings& settings = {},
                                                                              CompressionStats* stats = nullptr);
    // 신뢰할 수 없는 데이터 (파일) 검증 후 만든다
    [[nodiscard]] static Result<std::shared_ptr<const CompressedClip>> fromData(CompressedClipData data);

    [[nodiscard]] const CompressedClipData& data() const noexcept { return m_data; }
    [[nodiscard]] const AnimationClip& shell() const noexcept { return *m_data.shell; }
    [[nodiscard]] f32 duration() const noexcept { return m_data.shell->duration(); }
    [[nodiscard]] usize memoryBytes() const noexcept;

    // 골격 뼈 번호 (트랙 순서). 없는 뼈는 kInvalidIndex
    [[nodiscard]] std::vector<BoneIndex> bind(const Skeleton& skeleton) const;
    // ClipBinding · sampleClip 과 같은 규칙: 트랙 없는 뼈 · Rest 채널은 out 의 값을 둔다
    void sample(std::span<const BoneIndex> binding, f32 time, Pose& out, CompressedSamplingCache* cache = nullptr,
                const BoneMask* lodMask = nullptr) const noexcept;
    // 전체 해제 (키 축소된 키만)
    [[nodiscard]] Result<std::shared_ptr<const AnimationClip>> decompress(const Skeleton& skeleton) const;

private:
    CompressedClipData m_data;
};

// 원래 클립과 압축 클립을 같은 시각들에서 비교 (모델 공간). samplesPerSecond ≤ 0 이면 클립 sampleRate × 2
struct CompressionError {
    f32 maxTranslation = 0.f, maxRotation = 0.f, maxPose = 0.f;
    f32 meanPose = 0.f;
    BoneIndex worstBone = kInvalidIndex;
    f32 worstTime = 0.f;
};
[[nodiscard]] CompressionError measureCompressionError(const AnimationClip& original, const CompressedClip& compressed,
                                                       const Skeleton& skeleton, f32 shellDistance = 0.1f,
                                                       f32 samplesPerSecond = 0.f);
// 뼈별 최대 가상 정점 오차도 (perBone 크기 = 뼈 수)
[[nodiscard]] CompressionError measureCompressionErrorPerBone(const AnimationClip& original,
                                                              const CompressedClip& compressed,
                                                              const Skeleton& skeleton, f32 shellDistance,
                                                              f32 samplesPerSecond, std::vector<f32>* perBone);

// 원래 클립의 키 데이터 바이트 (비교용)
[[nodiscard]] usize clipKeyBytes(const AnimationClip& clip) noexcept;

} // namespace kinetoryta
