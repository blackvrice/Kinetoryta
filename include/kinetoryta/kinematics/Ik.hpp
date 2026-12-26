#pragma once
// 순운동학 · 역운동학 (Kinematics 모듈). docs/KINEMATICS.md
//
// 모든 IK 는 로컬 Pose 의 회전만 바꾼다 (이동 · 크기는 그대로 — 뼈 길이 유지). 목표 · 극 벡터는 모델 공간.
// 결과 IkResult: reachable (도달 가능한 거리인가), converged (허용 오차 안에 들었나), iterations, error (끝점 거리).
// 도달 불가능한 목표: 사슬을 목표 방향으로 쭉 편다 (튀지 않는다). 수렴 실패: 마지막 근사를 남기고 converged = false.
// 실패해도 NaN 을 만들지 않는다 (퇴화 축은 대체 축으로).
//
// 해법
//   solveTwoBone   해석적 (코사인 법칙) + 극 벡터 (무릎 · 팔꿈치 방향)
//   solveCcd       Cyclic Coordinate Descent (관절 제한 지원)
//   solveFabrik    Forward And Backward Reaching (위치 기반, 끝에 회전으로 변환, 관절 제한은 변환 후 적용)
//   solveJacobian  자코비안 전치 · 감쇠 최소제곱 (DLS) — 확장 인터페이스 (IkSolver) 로도 제공
//   solveMultiChain 여러 사슬을 우선순위 순으로 (공유 뼈는 뒤 사슬이 이긴다) 반복
// 가중치: weight < 1 이면 원래 회전과 nlerp (IK Blending).
//
// 로봇 · 기계 장비의 운동학 시뮬레이션에 쓸 수 있지만 실제 하드웨어 제어 · 안전 제어는 범위 밖이다.
// 스레드 안전: 함수는 재진입 가능. 서로 다른 Pose 에 대해 병렬로 불러도 된다.

#include <span>
#include <vector>

#include <kinetoryta/pose/Pose.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// 뿌리 → 끝. 각 뼈의 부모가 바로 앞 뼈여야 한다
struct IkChain {
    std::vector<BoneIndex> bones;
    [[nodiscard]] u32 size() const noexcept { return static_cast<u32>(bones.size()); }
};
[[nodiscard]] Result<IkChain> makeIkChain(const Skeleton& skeleton, BoneIndex root, BoneIndex tip);
[[nodiscard]] Result<IkChain> makeIkChain(const Skeleton& skeleton, std::string_view root, std::string_view tip);

// ---- 관절 제한 (로컬, rest 회전 기준) ---------------------------------------------------------------------------
enum class JointLimitType : u8 { None, Hinge, Cone };
struct JointLimit {
    JointLimitType type = JointLimitType::None;
    Vec3 axis{1, 0, 0};  // Hinge: 회전축, Cone: 비틀림 축 (뼈 방향)
    f32 minAngle = -kPi; // Hinge 각 · Cone 비틀림 범위
    f32 maxAngle = kPi;
    f32 maxSwing = kPi;  // Cone 흔들림 최대 각
};
// local = rest * rel 로 보고 rel 을 제한한다
[[nodiscard]] Quat applyJointLimit(const JointLimit& limit, Quat local, Quat rest) noexcept;

struct PositionLimit {
    Vec3 min{-1e30f, -1e30f, -1e30f};
    Vec3 max{1e30f, 1e30f, 1e30f};
    [[nodiscard]] Vec3 clamp(Vec3 p) const noexcept { return minv(maxv(p, min), max); }
};

struct IkSettings {
    u32 maxIterations = 16;
    f32 tolerance = 1e-3f;   // 끝점 거리 (미터)
    f32 weight = 1.f;
    std::span<const JointLimit> limits{}; // 사슬 순서. 비어 있으면 제한 없음
    const PositionLimit* targetLimit = nullptr; // 목표 위치 제한 (작업 공간)
    f32 damping = 0.1f;      // Jacobian DLS λ
};

struct IkResult {
    bool reachable = true;
    bool converged = false;
    u32 iterations = 0;
    f32 error = 0.f;
};

// ---- 순운동학 ---------------------------------------------------------------------------------------------------
// 사슬 각 뼈의 모델 공간 변환 (out.size() ≥ chain.size())
void chainModelTransforms(const Skeleton& s, const Pose& pose, const IkChain& chain, std::span<Transform> out) noexcept;
// 끝점 (마지막 뼈) 의 모델 변환
[[nodiscard]] Transform endEffector(const Skeleton& s, const Pose& pose, const IkChain& chain) noexcept;

// ---- 역운동학 ---------------------------------------------------------------------------------------------------
// upper → mid → end 세 뼈 (부모 관계여야 한다). pole: 모델 공간 점 (usePole = false 면 현재 굽힘 유지)
IkResult solveTwoBone(const Skeleton& s, Pose& pose, BoneIndex upper, BoneIndex mid, BoneIndex end, Vec3 target,
                      Vec3 pole, bool usePole, f32 weight = 1.f, f32 tolerance = 1e-3f);
IkResult solveCcd(const Skeleton& s, Pose& pose, const IkChain& chain, Vec3 target, const IkSettings& settings = {});
IkResult solveFabrik(const Skeleton& s, Pose& pose, const IkChain& chain, Vec3 target, const IkSettings& settings = {});

enum class JacobianMethod : u8 { Transpose, DampedLeastSquares };
IkResult solveJacobian(const Skeleton& s, Pose& pose, const IkChain& chain, Vec3 target, const IkSettings& settings = {},
                       JacobianMethod method = JacobianMethod::DampedLeastSquares);

// 끝 뼈의 회전도 목표 방향으로 (손 · 발 정렬)
void alignEndRotation(const Skeleton& s, Pose& pose, BoneIndex bone, Quat targetModelRotation, f32 weight = 1.f) noexcept;

// 확장 인터페이스 (사용자 해법)
class IkSolver {
public:
    virtual ~IkSolver() = default;
    virtual IkResult solve(const Skeleton& s, Pose& pose, const IkChain& chain, Vec3 target, const IkSettings& settings) = 0;
};
enum class IkAlgorithm : u8 { Ccd, Fabrik, JacobianTranspose, JacobianDls };
[[nodiscard]] IkResult solveIk(IkAlgorithm algorithm, const Skeleton& s, Pose& pose, const IkChain& chain, Vec3 target,
                               const IkSettings& settings = {});

// ---- 다중 사슬 --------------------------------------------------------------------------------------------------
struct IkTask {
    const IkChain* chain = nullptr;
    Vec3 target{};
    IkAlgorithm algorithm = IkAlgorithm::Fabrik;
    f32 weight = 1.f;
    i32 priority = 0; // 큰 것이 나중 (이긴다)
    std::span<const JointLimit> limits{};
};
struct MultiChainResult {
    u32 rounds = 0;
    u32 converged = 0; // 수렴한 사슬 수
};
// rounds 번 반복 (공유 뼈가 있는 사슬끼리 서로 맞춘다)
MultiChainResult solveMultiChain(const Skeleton& s, Pose& pose, std::span<IkTask> tasks, u32 rounds = 4,
                                 const IkSettings& base = {});

} // namespace kinetoryta
