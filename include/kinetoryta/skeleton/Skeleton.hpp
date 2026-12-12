#pragma once
// 골격 (Skeleton 모듈). docs/SKELETAL.md
//
// Skeleton 은 만든 뒤 바뀌지 않는다 (std::shared_ptr<const Skeleton>) — 여러 인스턴스 · 스레드가 복사 없이 공유한다.
// SkeletonBuilder::build() 가 검증한다: 이름 중복 · 빈 이름 · 잘못된 부모 · 순환 · 뿌리 없음 · 유한하지 않은 값.
// 그리고 부모가 항상 자식보다 앞에 오도록 (위상 순서) 뼈를 다시 줄 세운다 — 계층 평가가 한 번의 선형 순회가 된다.
// 빌더에 넣은 순서 → 최종 번호는 builderToBone() 으로 알 수 있다.
//
// 용어
//   rest pose   뼈의 기본 로컬 변환 (애니메이션이 없는 뼈가 쓰는 값)
//   bind pose   스킨을 붙일 때의 모델 공간 자세. inverse bind matrix = bind 모델 행렬의 역. 주지 않으면 rest pose 로 계산
//   socket      뼈에 붙은 이름 있는 부착점 (무기 · 이펙트) — 뼈 기준 오프셋
//
// 스레드 안전: Skeleton 은 불변 — 동시 읽기 안전. SkeletonBuilder 는 한 스레드에서.
//
//   SkeletonBuilder b;
//   b.addBone("root", "", {});
//   b.addBone("spine", "root", Transform::fromTranslation({0, 1, 0}));
//   auto skel = b.build();          // Result<std::shared_ptr<const Skeleton>>
//   if (!skel) report(skel.error());

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <kinetoryta/core/Name.hpp>
#include <kinetoryta/core/Validation.hpp>
#include <kinetoryta/math/Transform.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

using BoneIndex = u32;
inline constexpr BoneIndex kNoParent = kInvalidIndex;
inline constexpr u32 kMaxBones = 65535; // 스키닝 관절 번호가 u16

class Skeleton;

// 어느 골격의 몇 번 뼈인지 (다른 골격의 번호를 잘못 쓰는 것을 잡는다)
struct BoneHandle {
    u64 skeletonId = 0;
    BoneIndex index = kInvalidIndex;
    [[nodiscard]] constexpr bool valid() const noexcept { return index != kInvalidIndex; }
    friend constexpr bool operator==(BoneHandle, BoneHandle) noexcept = default;
};

struct Socket {
    std::string name;
    NameId id{};
    BoneIndex bone = kInvalidIndex;
    Transform offset{};
};

class Skeleton {
public:
    [[nodiscard]] u32 boneCount() const noexcept { return static_cast<u32>(m_parents.size()); }
    [[nodiscard]] std::span<const BoneIndex> parents() const noexcept { return m_parents; }
    [[nodiscard]] BoneIndex parent(BoneIndex i) const noexcept { return m_parents[i]; }
    [[nodiscard]] std::span<const Transform> restPose() const noexcept { return m_rest; }
    [[nodiscard]] std::span<const Mat4> restModelMatrices() const noexcept { return m_restModel; }
    [[nodiscard]] std::span<const Mat4> inverseBindMatrices() const noexcept { return m_inverseBind; }
    [[nodiscard]] std::string_view boneName(BoneIndex i) const noexcept { return m_names[i]; }
    [[nodiscard]] NameId boneId(BoneIndex i) const noexcept { return m_nameIds[i]; }
    [[nodiscard]] u32 depth(BoneIndex i) const noexcept { return m_depth[i]; }
    // 자식 목록 (CSR)
    [[nodiscard]] std::span<const BoneIndex> children(BoneIndex i) const noexcept {
        return {m_children.data() + m_childOffsets[i], m_childOffsets[i + 1] - m_childOffsets[i]};
    }
    [[nodiscard]] std::optional<BoneIndex> findBone(std::string_view name) const noexcept;
    [[nodiscard]] std::optional<BoneIndex> findBone(NameId id) const noexcept;
    // a 가 b 의 조상인가 (자기 자신 포함)
    [[nodiscard]] bool isAncestorOf(BoneIndex a, BoneIndex b) const noexcept;

    [[nodiscard]] std::span<const Socket> sockets() const noexcept { return m_sockets; }
    [[nodiscard]] const Socket* findSocket(std::string_view name) const noexcept;
    [[nodiscard]] std::span<const std::pair<std::string, std::string>> metadata() const noexcept { return m_metadata; }
    [[nodiscard]] std::string_view metadata(std::string_view key) const noexcept;

    // 같은 프로세스 안에서 유일한 번호 (핸들 검증)
    [[nodiscard]] u64 id() const noexcept { return m_id; }
    [[nodiscard]] BoneHandle handle(BoneIndex i) const noexcept {
        return i < boneCount() ? BoneHandle{m_id, i} : BoneHandle{};
    }
    [[nodiscard]] bool owns(BoneHandle h) const noexcept { return h.skeletonId == m_id && h.index < boneCount(); }
    // 빌더 순서 → 최종 번호
    [[nodiscard]] std::span<const BoneIndex> builderToBone() const noexcept { return m_builderToBone; }
    // 골격 구조 해시 (이름 · 부모) — 직렬화 · 바인딩 캐시 확인
    [[nodiscard]] u64 structureHash() const noexcept { return m_structureHash; }

private:
    friend class SkeletonBuilder;
    Skeleton() = default;
    void finalize();

    std::vector<BoneIndex> m_parents;
    std::vector<Transform> m_rest;
    std::vector<Mat4> m_restModel;
    std::vector<Mat4> m_inverseBind;
    std::vector<std::string> m_names;
    std::vector<NameId> m_nameIds;
    std::vector<u32> m_depth;
    std::vector<u32> m_childOffsets;
    std::vector<BoneIndex> m_children;
    std::vector<std::pair<NameId, BoneIndex>> m_sortedIds; // 이름 해시 정렬 (검색)
    std::vector<Socket> m_sockets;
    std::vector<std::pair<std::string, std::string>> m_metadata;
    std::vector<BoneIndex> m_builderToBone;
    u64 m_id = 0;
    u64 m_structureHash = 0;
};

class SkeletonBuilder {
public:
    // parent 가 빈 문자열이면 뿌리. 번호 = 빌더 순서 (build 후 바뀔 수 있다 — builderToBone)
    u32 addBone(std::string name, std::string parent, const Transform& rest = {});
    // 부모를 빌더 번호로 (kNoParent = 뿌리)
    u32 addBone(std::string name, u32 parentBuilderIndex, const Transform& rest = {});
    void setInverseBind(u32 builderIndex, const Mat4& inverseBind);
    void addSocket(std::string name, std::string bone, const Transform& offset = {});
    void setMetadata(std::string key, std::string value);
    [[nodiscard]] u32 boneCount() const noexcept { return static_cast<u32>(m_bones.size()); }

    [[nodiscard]] ValidationReport validate() const;
    [[nodiscard]] Result<std::shared_ptr<const Skeleton>> build() const;

private:
    struct Bone {
        std::string name;
        std::string parentName;
        u32 parentIndex = kNoParent;
        bool parentByIndex = false;
        Transform rest{};
        std::optional<Mat4> inverseBind;
    };
    struct SocketDesc {
        std::string name;
        std::string bone;
        Transform offset;
    };
    // 부모 번호 (빌더 기준) 해석. 실패하면 kInvalidIndex - 1
    std::vector<u32> resolveParents(ValidationReport& report) const;
    std::vector<Bone> m_bones;
    std::vector<SocketDesc> m_sockets;
    std::vector<std::pair<std::string, std::string>> m_metadata;
};

} // namespace kinetoryta
