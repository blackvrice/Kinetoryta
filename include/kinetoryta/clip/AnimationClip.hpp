#pragma once
// 애니메이션 클립 (Clip 모듈). docs/SKELETAL.md
//
// AnimationClip 은 불변 데이터 (std::shared_ptr<const AnimationClip>) — 여러 캐릭터가 복사 없이 공유한다.
// 재생 상태 (시간 · 캐시) 는 인스턴스 쪽 (AnimationPlayer · SamplingCache) 에 둔다.
//
// 채널: 뼈마다 이동 · 회전 · 크기 키 (각 채널의 키 시각은 따로), 이름 있는 f32 채널 (모프 가중치 · 사용자 곡선).
// 회전 키는 build() 가 정규화하고 앞 키와 같은 반구로 맞춘다 (보간 불연속 방지).
// 뼈 이름으로 저장한다 — 골격에 묶는 것은 ClipBinding (골격마다 한 번, 공유 가능).
//
// 스레드 안전: AnimationClip · ClipBinding 은 불변 (동시 읽기 안전). SamplingCache 는 인스턴스마다.
//
//   ClipBuilder b("Walk");
//   b.setDuration(1.f);
//   b.addRotationKey("hip", 0.f, q0);  b.addRotationKey("hip", 1.f, q1);
//   b.addEvent({NameId::of("Footstep"), 0.5f});
//   auto clip = b.build();
//   auto binding = ClipBinding::create(*skeleton, **clip);
//   Pose pose(*skeleton);  SamplingCache cache;
//   sampleClip(**clip, *binding, 0.25f, pose, &cache);

#include <algorithm>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <kinetoryta/event/Event.hpp>
#include <kinetoryta/pose/Pose.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

template <class T>
struct TrackKeys {
    std::vector<f32> times;
    std::vector<T> values;
    [[nodiscard]] bool empty() const noexcept { return times.empty(); }
    [[nodiscard]] usize size() const noexcept { return times.size(); }
};

struct BoneTrack {
    std::string bone;
    NameId boneId{};
    TrackKeys<Vec3> translation;
    TrackKeys<Quat> rotation;
    TrackKeys<Vec3> scale;
};

struct FloatTrack {
    std::string name;
    NameId id{};
    TrackKeys<f32> keys;
};

struct ClipMarker {
    std::string name;
    NameId id{};
    f32 time = 0.f;
};

enum class RotationSampling : u8 { Nlerp, Slerp };

struct RootMotionSettings {
    std::string rootBone;            // 비어 있으면 루트 모션 없음
    bool extractTranslationXZ = true; // 수평 이동
    bool extractTranslationY = false; // 수직 이동 (점프 등)
    bool extractYaw = true;           // Y 축 회전
    bool inPlace = true;              // 추출한 성분을 포즈에서 지운다 (제자리 애니메이션)
};

class AnimationClip {
public:
    [[nodiscard]] const std::string& name() const noexcept { return m_name; }
    [[nodiscard]] NameId nameId() const noexcept { return m_nameId; }
    [[nodiscard]] f32 duration() const noexcept { return m_duration; }
    [[nodiscard]] f32 sampleRate() const noexcept { return m_sampleRate; }
    [[nodiscard]] bool looping() const noexcept { return m_looping; }
    [[nodiscard]] bool additive() const noexcept { return m_additive; }
    [[nodiscard]] u32 version() const noexcept { return m_version; }
    [[nodiscard]] RotationSampling rotationSampling() const noexcept { return m_rotationSampling; }
    [[nodiscard]] std::span<const BoneTrack> boneTracks() const noexcept { return m_boneTracks; }
    [[nodiscard]] std::span<const FloatTrack> floatTracks() const noexcept { return m_floatTracks; }
    [[nodiscard]] const EventTrack& events() const noexcept { return m_events; }
    [[nodiscard]] std::span<const ClipMarker> markers() const noexcept { return m_markers; }
    [[nodiscard]] const RootMotionSettings& rootMotion() const noexcept { return m_rootMotion; }
    [[nodiscard]] std::span<const std::pair<std::string, std::string>> metadata() const noexcept { return m_metadata; }
    [[nodiscard]] const FloatTrack* findFloatTrack(NameId id) const noexcept;
    [[nodiscard]] const BoneTrack* findBoneTrack(NameId id) const noexcept;
    [[nodiscard]] usize keyCount() const noexcept;     // 모든 채널의 키 수
    [[nodiscard]] usize memoryBytes() const noexcept;  // 키 데이터 바이트 (근사)

private:
    friend class ClipBuilder;
    std::string m_name;
    NameId m_nameId{};
    f32 m_duration = 0.f;
    f32 m_sampleRate = 30.f;
    bool m_looping = false;
    bool m_additive = false;
    u32 m_version = 1;
    RotationSampling m_rotationSampling = RotationSampling::Nlerp;
    std::vector<BoneTrack> m_boneTracks;
    std::vector<FloatTrack> m_floatTracks;
    EventTrack m_events;
    std::vector<ClipMarker> m_markers;
    RootMotionSettings m_rootMotion;
    std::vector<std::pair<std::string, std::string>> m_metadata;
};

class ClipBuilder {
public:
    explicit ClipBuilder(std::string name = {}) : m_name(std::move(name)) {}
    ClipBuilder& setName(std::string name) {
        m_name = std::move(name);
        return *this;
    }
    // 지정하지 않으면 마지막 키 시각
    ClipBuilder& setDuration(f32 seconds) {
        m_duration = seconds;
        return *this;
    }
    ClipBuilder& setSampleRate(f32 hz) {
        m_sampleRate = hz;
        return *this;
    }
    ClipBuilder& setLooping(bool loop) {
        m_looping = loop;
        return *this;
    }
    ClipBuilder& setAdditive(bool additive) {
        m_additive = additive;
        return *this;
    }
    ClipBuilder& setVersion(u32 v) {
        m_version = v;
        return *this;
    }
    ClipBuilder& setRotationSampling(RotationSampling s) {
        m_rotationSampling = s;
        return *this;
    }
    ClipBuilder& setRootMotion(RootMotionSettings s) {
        m_rootMotion = std::move(s);
        return *this;
    }
    ClipBuilder& setMetadata(std::string key, std::string value);

    // 키는 아무 순서로 넣어도 된다 (build 가 정렬). 같은 시각이면 나중 값
    ClipBuilder& addTranslationKey(std::string_view bone, f32 time, Vec3 v);
    ClipBuilder& addRotationKey(std::string_view bone, f32 time, Quat q);
    ClipBuilder& addScaleKey(std::string_view bone, f32 time, Vec3 s);
    ClipBuilder& addFloatKey(std::string_view channel, f32 time, f32 v);
    ClipBuilder& addEvent(const AnimationEvent& e);
    ClipBuilder& addMarker(std::string name, f32 time);
    // 트랙을 통째로 (가져오기 · 압축 해제 · 기록)
    ClipBuilder& addBoneTrack(BoneTrack track);
    ClipBuilder& addFloatTrack(FloatTrack track);

    [[nodiscard]] Result<std::shared_ptr<const AnimationClip>> build() const;

private:
    BoneTrack& track(std::string_view bone);
    FloatTrack& floatTrack(std::string_view name);
    std::string m_name;
    f32 m_duration = -1.f;
    f32 m_sampleRate = 30.f;
    bool m_looping = false;
    bool m_additive = false;
    u32 m_version = 1;
    RotationSampling m_rotationSampling = RotationSampling::Nlerp;
    RootMotionSettings m_rootMotion;
    std::vector<BoneTrack> m_tracks;
    std::vector<FloatTrack> m_floats;
    std::vector<AnimationEvent> m_events;
    std::vector<ClipMarker> m_markers;
    std::vector<std::pair<std::string, std::string>> m_metadata;
};

// 클립 트랙 → 골격 뼈 번호. 골격에 없는 뼈의 트랙은 kInvalidIndex (경고로 보고).
class ClipBinding {
public:
    [[nodiscard]] static Result<std::shared_ptr<const ClipBinding>> create(const Skeleton& skeleton,
                                                                          const AnimationClip& clip);
    [[nodiscard]] std::span<const BoneIndex> trackBones() const noexcept { return m_trackBones; }
    [[nodiscard]] u32 unboundTracks() const noexcept { return m_unbound; }
    [[nodiscard]] u64 skeletonId() const noexcept { return m_skeletonId; }
    [[nodiscard]] u32 boneCount() const noexcept { return m_boneCount; }
    [[nodiscard]] BoneIndex rootMotionBone() const noexcept { return m_rootBone; }

private:
    std::vector<BoneIndex> m_trackBones;
    u32 m_unbound = 0;
    u32 m_boneCount = 0;
    u64 m_skeletonId = 0;
    BoneIndex m_rootBone = kInvalidIndex;
};

// 키 검색 캐시 (인스턴스마다). 순차 재생이면 검색이 O(1)
struct SamplingCache {
    std::vector<u32> cursors; // 트랙마다 이동 · 회전 · 크기 (3 칸)
    std::vector<u32> floatCursors;
    void reset() noexcept {
        std::fill(cursors.begin(), cursors.end(), 0u);
        std::fill(floatCursors.begin(), floatCursors.end(), 0u);
    }
};

// time 의 포즈를 out 에 쓴다. 트랙이 없는 뼈는 out 의 값을 그대로 둔다 (보통 rest pose 로 미리 채운다).
// lodMask 가 있으면 가중치 0 인 뼈는 샘플링하지 않는다 (뼈 LOD — 값은 그대로).
void sampleClip(const AnimationClip& clip, const ClipBinding& binding, f32 time, Pose& out,
                SamplingCache* cache = nullptr, const BoneMask* lodMask = nullptr) noexcept;
// 이름 있는 f32 채널 하나
[[nodiscard]] f32 sampleFloatTrack(const FloatTrack& track, f32 time, u32* cursor = nullptr) noexcept;
// 뼈 하나의 로컬 변환 (트랙이 없으면 fallback)
[[nodiscard]] Transform sampleBone(const BoneTrack& track, f32 time, const Transform& fallback,
                                   RotationSampling rs = RotationSampling::Nlerp) noexcept;

// 키 검색 (정렬된 시각 배열에서 times[i] ≤ t < times[i+1] 인 i). cursor 를 먼저 확인
[[nodiscard]] u32 findKey(std::span<const f32> times, f32 t, u32 cursor) noexcept;

} // namespace kinetoryta
