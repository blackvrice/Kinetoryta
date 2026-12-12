#include <kinetoryta/skeleton/Skeleton.hpp>

#include <algorithm>
#include <atomic>
#include <unordered_map>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {
namespace {
std::atomic<u64>& nextSkeletonId() noexcept {
    static std::atomic<u64> id{1};
    return id;
}
constexpr u32 kUnresolved = kInvalidIndex - 1;
} // namespace

std::optional<BoneIndex> Skeleton::findBone(std::string_view name) const noexcept {
    const auto r = findBone(NameId::of(name));
    if (r && m_names[*r] == name) {
        return r;
    }
    // 해시 충돌 대비: 선형 확인
    for (BoneIndex i = 0; i < boneCount(); ++i) {
        if (m_names[i] == name) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<BoneIndex> Skeleton::findBone(NameId id) const noexcept {
    auto it = std::lower_bound(m_sortedIds.begin(), m_sortedIds.end(), id,
                               [](const auto& p, NameId v) { return p.first < v; });
    if (it != m_sortedIds.end() && it->first == id) {
        return it->second;
    }
    return std::nullopt;
}

bool Skeleton::isAncestorOf(BoneIndex a, BoneIndex b) const noexcept {
    while (b != kNoParent && b < boneCount()) {
        if (a == b) {
            return true;
        }
        b = m_parents[b];
    }
    return false;
}

const Socket* Skeleton::findSocket(std::string_view name) const noexcept {
    for (const Socket& s : m_sockets) {
        if (s.name == name) {
            return &s;
        }
    }
    return nullptr;
}

std::string_view Skeleton::metadata(std::string_view key) const noexcept {
    for (const auto& [k, v] : m_metadata) {
        if (k == key) {
            return v;
        }
    }
    return {};
}

void Skeleton::finalize() {
    const u32 n = boneCount();
    m_nameIds.resize(n);
    m_depth.assign(n, 0);
    m_restModel.resize(n);
    m_sortedIds.clear();
    u64 h = 1469598103934665603ull;
    for (u32 i = 0; i < n; ++i) {
        m_nameIds[i] = NameId::of(m_names[i]);
        m_sortedIds.emplace_back(m_nameIds[i], i);
        if (m_parents[i] != kNoParent) {
            m_depth[i] = m_depth[m_parents[i]] + 1;
        }
        for (char c : m_names[i]) {
            h = (h ^ static_cast<u8>(c)) * 1099511628211ull;
        }
        h = (h ^ (m_parents[i] & 0xFFu)) * 1099511628211ull;
        h = (h ^ ((m_parents[i] >> 8) & 0xFFu)) * 1099511628211ull;
    }
    m_structureHash = h;
    std::sort(m_sortedIds.begin(), m_sortedIds.end());
    // 모델 공간 rest 행렬
    std::vector<Mat4> local(n);
    for (u32 i = 0; i < n; ++i) {
        local[i] = toMat4(m_rest[i]);
    }
    propagateMatrices(local.data(), m_parents.data(), n, m_restModel.data());
    // 자식 CSR
    m_childOffsets.assign(n + 1, 0);
    for (u32 i = 0; i < n; ++i) {
        if (m_parents[i] != kNoParent) {
            ++m_childOffsets[m_parents[i] + 1];
        }
    }
    for (u32 i = 0; i < n; ++i) {
        m_childOffsets[i + 1] += m_childOffsets[i];
    }
    m_children.assign(m_childOffsets[n], 0);
    std::vector<u32> fill(m_childOffsets.begin(), m_childOffsets.end() - 1);
    for (u32 i = 0; i < n; ++i) {
        if (m_parents[i] != kNoParent) {
            m_children[fill[m_parents[i]]++] = i;
        }
    }
    m_id = nextSkeletonId().fetch_add(1, std::memory_order_relaxed);
}

// ---- Builder -----------------------------------------------------------------------------------------------------
u32 SkeletonBuilder::addBone(std::string name, std::string parent, const Transform& rest) {
    Bone b;
    b.name = std::move(name);
    b.parentName = std::move(parent);
    b.rest = rest;
    m_bones.push_back(std::move(b));
    return static_cast<u32>(m_bones.size() - 1);
}

u32 SkeletonBuilder::addBone(std::string name, u32 parentBuilderIndex, const Transform& rest) {
    Bone b;
    b.name = std::move(name);
    b.parentIndex = parentBuilderIndex;
    b.parentByIndex = true;
    b.rest = rest;
    m_bones.push_back(std::move(b));
    return static_cast<u32>(m_bones.size() - 1);
}

void SkeletonBuilder::setInverseBind(u32 i, const Mat4& m) {
    if (i < m_bones.size()) {
        m_bones[i].inverseBind = m;
    }
}

void SkeletonBuilder::addSocket(std::string name, std::string bone, const Transform& offset) {
    m_sockets.push_back({std::move(name), std::move(bone), offset});
}

void SkeletonBuilder::setMetadata(std::string key, std::string value) {
    for (auto& [k, v] : m_metadata) {
        if (k == key) {
            v = std::move(value);
            return;
        }
    }
    m_metadata.emplace_back(std::move(key), std::move(value));
}

std::vector<u32> SkeletonBuilder::resolveParents(ValidationReport& report) const {
    const u32 n = static_cast<u32>(m_bones.size());
    std::unordered_map<std::string_view, u32> byName;
    byName.reserve(n);
    for (u32 i = 0; i < n; ++i) {
        if (m_bones[i].name.empty()) {
            report.error(i, "bone has an empty name");
        } else if (!byName.emplace(m_bones[i].name, i).second) {
            report.error(i, "duplicate bone name '" + m_bones[i].name + "'", ErrorCode::AlreadyExists);
        }
    }
    std::vector<u32> parents(n, kNoParent);
    for (u32 i = 0; i < n; ++i) {
        const Bone& b = m_bones[i];
        if (b.parentByIndex) {
            if (b.parentIndex != kNoParent && b.parentIndex >= n) {
                report.error(i, "parent index out of range", ErrorCode::OutOfRange);
                parents[i] = kUnresolved;
            } else if (b.parentIndex == i) {
                report.error(i, "bone is its own parent");
                parents[i] = kUnresolved;
            } else {
                parents[i] = b.parentIndex;
            }
        } else if (!b.parentName.empty()) {
            auto it = byName.find(b.parentName);
            if (it == byName.end()) {
                report.error(i, "parent '" + b.parentName + "' not found", ErrorCode::NotFound);
                parents[i] = kUnresolved;
            } else if (it->second == i) {
                report.error(i, "bone is its own parent");
                parents[i] = kUnresolved;
            } else {
                parents[i] = it->second;
            }
        }
    }
    return parents;
}

ValidationReport SkeletonBuilder::validate() const {
    ValidationReport report;
    const u32 n = static_cast<u32>(m_bones.size());
    if (n == 0) {
        report.error(kInvalidIndex, "skeleton has no bones");
        return report;
    }
    if (n > kMaxBones) {
        report.error(kInvalidIndex, "too many bones (max 65535)", ErrorCode::OutOfRange);
        return report;
    }
    const std::vector<u32> parents = resolveParents(report);
    // 순환 검사: 부모를 따라가며 색칠 (0 = 미방문, 1 = 진행 중, 2 = 완료)
    std::vector<u8> color(n, 0);
    for (u32 i = 0; i < n; ++i) {
        u32 cur = i;
        std::vector<u32> path;
        while (cur != kNoParent && cur != kUnresolved && color[cur] == 0) {
            color[cur] = 1;
            path.push_back(cur);
            cur = parents[cur];
        }
        if (cur != kNoParent && cur != kUnresolved && color[cur] == 1) {
            report.error(cur, "cycle in bone hierarchy at '" + m_bones[cur].name + "'");
        }
        for (u32 p : path) {
            color[p] = 2;
        }
    }
    for (u32 i = 0; i < n; ++i) {
        if (!isFinite(m_bones[i].rest) || !isNormalized(m_bones[i].rest.rotation, 1e-2f)) {
            report.error(i, "rest transform of '" + m_bones[i].name + "' is not finite or rotation not normalized");
        }
    }
    bool hasRoot = false;
    for (u32 p : parents) {
        hasRoot = hasRoot || p == kNoParent;
    }
    if (!hasRoot) {
        report.error(kInvalidIndex, "skeleton has no root bone");
    }
    std::vector<std::string_view> socketNames;
    for (const SocketDesc& s : m_sockets) {
        bool found = false;
        for (const Bone& b : m_bones) {
            found = found || b.name == s.bone;
        }
        if (!found) {
            report.error(kInvalidIndex, "socket '" + s.name + "' refers to unknown bone '" + s.bone + "'",
                         ErrorCode::NotFound);
        }
        if (std::find(socketNames.begin(), socketNames.end(), s.name) != socketNames.end()) {
            report.error(kInvalidIndex, "duplicate socket name '" + s.name + "'", ErrorCode::AlreadyExists);
        }
        socketNames.push_back(s.name);
    }
    return report;
}

Result<std::shared_ptr<const Skeleton>> SkeletonBuilder::build() const {
    ValidationReport report = validate();
    if (!report.ok()) {
        return std::unexpected(report.toStatus("Skeleton").error());
    }
    const u32 n = static_cast<u32>(m_bones.size());
    std::vector<u32> parents = resolveParents(report);
    // 위상 정렬 (뿌리부터 BFS, 같은 깊이는 빌더 순서) — 안정적이고 결정적
    std::vector<std::vector<u32>> kids(n);
    std::vector<u32> roots;
    for (u32 i = 0; i < n; ++i) {
        (parents[i] == kNoParent ? roots : kids[parents[i]]).push_back(i);
    }
    std::vector<u32> order;
    order.reserve(n);
    // 깊이 우선 (부모 → 자식 차례) — 사지 하나가 메모리에서 이어진다 (캐시 · 체인 순회)
    std::vector<u32> stack(roots.rbegin(), roots.rend());
    while (!stack.empty()) {
        const u32 b = stack.back();
        stack.pop_back();
        order.push_back(b);
        for (auto it = kids[b].rbegin(); it != kids[b].rend(); ++it) {
            stack.push_back(*it);
        }
    }
    std::vector<u32> remap(n);
    for (u32 i = 0; i < n; ++i) {
        remap[order[i]] = i;
    }
    auto skel = std::shared_ptr<Skeleton>(new Skeleton());
    skel->m_parents.resize(n);
    skel->m_rest.resize(n);
    skel->m_names.resize(n);
    for (u32 i = 0; i < n; ++i) {
        const u32 src = order[i];
        skel->m_parents[i] = parents[src] == kNoParent ? kNoParent : remap[parents[src]];
        skel->m_rest[i] = m_bones[src].rest;
        skel->m_rest[i].rotation = normalize(skel->m_rest[i].rotation);
        skel->m_names[i] = m_bones[src].name;
    }
    skel->m_builderToBone = remap;
    skel->m_metadata = m_metadata;
    skel->finalize();
    skel->m_inverseBind.resize(n);
    for (u32 i = 0; i < n; ++i) {
        const u32 src = order[i];
        if (m_bones[src].inverseBind) {
            skel->m_inverseBind[i] = *m_bones[src].inverseBind;
        } else {
            const auto inv = inverseAffine(skel->m_restModel[i]);
            if (!inv) {
                return makeError(ErrorCode::ValidationFailed, "rest pose of bone is singular (zero scale)",
                                 skel->m_names[i]);
            }
            skel->m_inverseBind[i] = *inv;
        }
    }
    for (const SocketDesc& s : m_sockets) {
        Socket so;
        so.name = s.name;
        so.id = NameId::of(s.name);
        so.bone = *skel->findBone(s.bone);
        so.offset = s.offset;
        skel->m_sockets.push_back(std::move(so));
    }
    return std::shared_ptr<const Skeleton>(std::move(skel));
}

} // namespace kinetoryta
