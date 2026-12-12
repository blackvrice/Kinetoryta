#pragma once
// Kinetoryta 네이티브 애니메이션 형식 (.knta) — Serialization 모듈. 형식 명세: docs/FORMAT.md
//
// 구성: 머리 (64 바이트) + 청크 표 + 청크들 (8 바이트 정렬). 모든 정수 · 실수는 리틀 엔디언 (바이트 순서와 무관하게 쓴다).
//   머리: 매직 "KNTA" · 형식 버전 (major.minor) · 엔디언 표식 0x01020304 · 청크 수 · 파일 크기 ·
//         쓴 SDK 버전 · ABI 버전 (정보) · 청크 표 CRC-32 · 머리 CRC-32
//   청크 표 항목 (32 바이트): 종류 (FourCC) · 청크 버전 · 압축 정보 · 오프셋 · 크기 · CRC-32 · 원소 수
// 청크 종류: META (문서 메타데이터) · SKEL · CLIP · CCLP (압축 클립, 키 프레임 번호 델타 + varint) · SMDF (상태 머신) ·
//           GRPH (그래프) · TMLN (타임라인) · RMAP (리타깃 사상) · CURV (f32 곡선)
// 형식 버전과 SDK ABI 버전은 따로 관리한다: 형식 major 가 다르면 VersionMismatch, minor 가 더 크면 아는 청크만 읽는다
// (모르는 청크 종류는 건너뛰고 report 에 경고). 청크 버전이 지원보다 크면 Unsupported.
//
// 신뢰할 수 없는 파일: 크기 · 오프셋 · CRC · 원소 수 · 문자열 길이 · 중첩 깊이 · 열거값 · 유한 실수 · 참조 번호를 모두 검사하고,
// 읽은 골격 · 클립 · 압축 클립은 각 빌더 · fromData 의 검증을 다시 거친다. 실패는 오류 (부분 결과 없음).
//
// 그래프 자원 중 함수 (procedurals · customNodes) 와 리타기터는 저장할 수 없다 — 개수만 저장하고 읽을 때 빈 칸 (nullptr)
// 으로 만든다. 응용이 채운 뒤 compileGraph 한다. 제약 스택은 정의를 저장하고 읽을 때 문서의 첫 골격으로 compile 한다
// (골격이 없으면 compile 하지 않은 스택).

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <kinetoryta/compression/Compression.hpp>
#include <kinetoryta/graph/AnimationGraph.hpp>
#include <kinetoryta/serialization/Binary.hpp>
#include <kinetoryta/timeline/Timeline.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

inline constexpr u16 kFormatVersionMajor = 1;
inline constexpr u16 kFormatVersionMinor = 0;

struct RetargetMapDef {
    struct Entry {
        std::string target;
        std::string source;
        Quat rotationOffset{};
        TranslationMode mode = TranslationMode::Skeleton;
    };
    std::string name;
    std::vector<Entry> entries;
    std::string translationBone;
};
[[nodiscard]] RetargetMapDef toRetargetMapDef(const RetargetMap& map, const Skeleton& source, const Skeleton& target,
                                              std::string name = {});
// 이름으로 다시 사상. 없는 뼈는 오류
[[nodiscard]] Result<RetargetMap> fromRetargetMapDef(const RetargetMapDef& def, const Skeleton& source,
                                                     const Skeleton& target);

struct NamedCurve {
    std::string name;
    Curve<f32> curve;
};

struct AnimationDocument {
    std::vector<std::pair<std::string, std::string>> metadata;
    std::vector<std::shared_ptr<const Skeleton>> skeletons;
    std::vector<std::shared_ptr<const AnimationClip>> clips;
    std::vector<std::shared_ptr<const CompressedClip>> compressedClips;
    std::vector<StateMachineDef> stateMachines;
    std::vector<GraphDef> graphs;          // resources.clips 는 이 문서의 clips 를 가리켜야 한다 (같은 포인터)
    std::vector<TimelineDef> timelines;
    std::vector<RetargetMapDef> retargetMaps;
    std::vector<NamedCurve> curves;
};

struct WriteOptions {
    bool includeCrc = true; // false 면 CRC 칸이 0 (검사 생략 — 디버깅용)
};

struct ReadOptions {
    ReadLimits limits{};
    bool verifyCrc = true;
};

struct ReadReport {
    u16 formatMajor = 0, formatMinor = 0;
    u32 writerSdkVersion = 0;
    std::vector<std::string> warnings;
};

[[nodiscard]] Result<std::vector<u8>> writeDocument(const AnimationDocument& doc, const WriteOptions& options = {});
[[nodiscard]] Result<AnimationDocument> readDocument(std::span<const u8> bytes, const ReadOptions& options = {},
                                                     ReadReport* report = nullptr);
[[nodiscard]] Status saveDocument(const std::filesystem::path& path, const AnimationDocument& doc,
                                  const WriteOptions& options = {});
[[nodiscard]] Result<AnimationDocument> loadDocument(const std::filesystem::path& path, const ReadOptions& options = {},
                                                     ReadReport* report = nullptr);

} // namespace kinetoryta
