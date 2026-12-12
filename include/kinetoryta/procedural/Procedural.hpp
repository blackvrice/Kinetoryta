#pragma once
// 절차적 애니메이션 (Procedural 모듈). docs/PROCEDURAL.md
//
// 가벼운 절차적 움직임 — 포즈 · 카메라 · 무기 변환에 더하는 오프셋을 만든다.
// 물리 기반 충돌 · 강체 시뮬레이션은 Dynamoryta 의 책임이다 (여기의 스프링 · 2차 움직임은 충돌 없는 근사).
// 결정성: 난수는 시드 고정 (SplitMix64) — 같은 시드 · 같은 Δt 열이면 같은 결과 (같은 플랫폼 기준).
//
// 스레드 안전: 인스턴스마다 한 스레드. 함수는 재진입 가능.

#include <array>
#include <span>
#include <vector>

#include <kinetoryta/constraint/Constraint.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// ---- 난수 · 잡음 ------------------------------------------------------------------------------------------------
class Random {
public:
    explicit Random(u64 seed = 0x9E3779B97F4A7C15ull) noexcept : m_state(seed) {}
    u64 next() noexcept;
    f32 uniform() noexcept; // [0, 1)
    f32 range(f32 lo, f32 hi) noexcept { return lo + (hi - lo) * uniform(); }

private:
    u64 m_state;
};

// 1D 값 잡음 [-1, 1] (매끄러운 보간). 같은 seed · x → 같은 값
[[nodiscard]] f32 valueNoise1D(f32 x, u32 seed = 0) noexcept;
// 프랙탈 (옥타브 합) [-1, 1] 근사
[[nodiscard]] f32 fractalNoise1D(f32 x, u32 seed = 0, u32 octaves = 3, f32 lacunarity = 2.f, f32 gain = 0.5f) noexcept;
[[nodiscard]] Vec3 noise3(f32 t, u32 seed, f32 frequency) noexcept; // 축마다 다른 시드

// ---- 파형 -------------------------------------------------------------------------------------------------------
struct SineWave {
    f32 amplitude = 1.f;
    f32 frequency = 1.f; // Hz
    f32 phase = 0.f;     // 라디안
    f32 offset = 0.f;
    [[nodiscard]] f32 evaluate(f32 t) const noexcept;
};

// 감쇠 진동 (충격 후 흔들림): amplitude · e^(−decay t) · sin(2π f t)
struct DampedOscillation {
    f32 amplitude = 1.f;
    f32 frequency = 4.f;
    f32 decay = 4.f;
    [[nodiscard]] f32 evaluate(f32 t) const noexcept;
};

// ---- 스프링 (경량, 절차적 포즈용) --------------------------------------------------------------------------------
struct SpringDamper {
    f32 stiffness = 100.f; // k
    f32 damping = 20.f;    // c (임계 감쇠 = 2√k)
    static SpringDamper critical(f32 frequencyHz) noexcept;
};
// 고정 부분 단계 (≤ 1/120 s) 반암시적 오일러 — 큰 Δt 에서도 안정
void stepSpring(const SpringDamper& p, Vec3& value, Vec3& velocity, Vec3 target, f32 dt) noexcept;
void stepSpring(const SpringDamper& p, f32& value, f32& velocity, f32 target, f32 dt) noexcept;

// ---- 2차 움직임 (흔들리는 뼈: 머리카락 · 꼬리 · 장신구) -------------------------------------------------------------
struct SecondaryMotionSettings {
    SpringDamper spring{60.f, 8.f};
    Vec3 gravity{0, -9.81f, 0};
    f32 gravityScale = 0.f;
    f32 maxAngle = 1.2f; // 원래 방향에서 벗어날 수 있는 최대 각 (라디안)
};

// 사슬의 각 뼈 끝점을 스프링 입자로 시뮬레이션하고 뼈를 입자 쪽으로 돌린다 (충돌 없음)
class SecondaryMotion {
public:
    Status initialize(const Skeleton& s, const IkChain& chain, const SecondaryMotionSettings& settings = {});
    void reset(const Skeleton& s, const Pose& pose);
    // 애니메이션 포즈 위에 2차 움직임을 더한다. modelRoot: 캐릭터 월드 변환 (관성 계산용)
    void update(const Skeleton& s, Pose& pose, f32 dt, const Transform& modelRoot = {});
    [[nodiscard]] std::span<const Vec3> particles() const noexcept { return m_pos; }

private:
    IkChain m_chain;
    SecondaryMotionSettings m_settings;
    std::vector<Vec3> m_pos; // 월드 공간 입자 (뼈 i 의 자식 끝점)
    std::vector<Vec3> m_vel;
    bool m_initialized = false;
    bool m_hasState = false;
};

// ---- 따라가기 · 바라보기 -----------------------------------------------------------------------------------------
// 지수 평활 (프레임 속도 무관): value += (target - value) * (1 - e^(-dt/timeConstant))
[[nodiscard]] Vec3 followSmooth(Vec3 value, Vec3 target, f32 timeConstant, f32 dt) noexcept;
[[nodiscard]] Quat followSmooth(Quat value, Quat target, f32 timeConstant, f32 dt) noexcept;

// 시선: 여러 뼈 (허리 → 목 → 머리) 에 회전을 나눠 대상 쪽으로. 각도 제한 · 부드러운 전환
struct LookAtSettings {
    std::vector<BoneIndex> bones;     // 뿌리 → 머리
    std::vector<f32> distribution;    // 뼈별 몫 (합 1). 비우면 균등
    Vec3 forwardAxis{0, 0, -1};       // 머리 뼈 로컬 앞
    f32 maxAngle = 1.2f;              // 머리 앞 방향 기준 최대 회전
    f32 timeConstant = 0.15f;
};
class LookAtController {
public:
    void setSettings(LookAtSettings s) { m_settings = std::move(s); }
    // target 이 없으면 (std::nullopt 대신 enabled=false) 원래 자세로 돌아온다
    void update(const Skeleton& s, Pose& pose, Vec3 targetModel, bool enabled, f32 dt);
    [[nodiscard]] f32 currentWeight() const noexcept { return m_weight; }

private:
    LookAtSettings m_settings;
    Quat m_applied{};
    f32 m_weight = 0.f;
};

// ---- 숨쉬기 · 대기 변형 -----------------------------------------------------------------------------------------
struct BreathingSettings {
    BoneIndex chest = kInvalidIndex;
    BoneIndex shoulders[2] = {kInvalidIndex, kInvalidIndex};
    f32 rate = 0.25f;      // Hz (분당 15 회)
    f32 chestScale = 0.02f;
    f32 chestPitch = 0.02f; // 라디안
    f32 shoulderLift = 0.005f;
};
void applyBreathing(const BreathingSettings& b, Pose& pose, f32 time, f32 weight = 1.f) noexcept;

// 대기 변형: 정해진 범위의 무작위 간격으로 변형 번호를 고른다 (0 = 기본 대기)
class IdleVariation {
public:
    IdleVariation(u32 variantCount, f32 minInterval, f32 maxInterval, u64 seed) noexcept;
    // 새 변형을 시작해야 하면 그 번호, 아니면 kInvalidIndex
    u32 update(f32 dt) noexcept;
    void notifyFinished() noexcept { m_playing = false; } // 변형 클립이 끝나면 부른다

private:
    Random m_rng;
    u32 m_count;
    f32 m_min, m_max;
    f32 m_timer;
    u32 m_last = 0;
    bool m_playing = false;
};

// ---- 카메라 흔들림 · 무기 --------------------------------------------------------------------------------------------
struct CameraShakeSettings {
    Vec3 maxTranslation{0.05f, 0.05f, 0.02f};
    Vec3 maxRotation{0.03f, 0.03f, 0.05f}; // 라디안 (pitch, yaw, roll)
    f32 frequency = 18.f;
    f32 traumaDecay = 1.5f; // 초당
};
// 트라우마 모델: 흔들림 = trauma² × 잡음
class CameraShake {
public:
    explicit CameraShake(const CameraShakeSettings& s = {}, u32 seed = 1) : m_settings(s), m_seed(seed) {}
    void addTrauma(f32 amount) noexcept { m_trauma = std::min(1.f, m_trauma + amount); }
    Transform update(f32 dt) noexcept; // 카메라 로컬 오프셋
    [[nodiscard]] f32 trauma() const noexcept { return m_trauma; }

private:
    CameraShakeSettings m_settings;
    u32 m_seed;
    f32 m_trauma = 0.f;
    f32 m_time = 0.f;
};

struct WeaponSwaySettings {
    f32 rotationPerInput = 0.02f; // 시점 입력 1 단위당 회전
    f32 maxRotation = 0.08f;
    f32 positionPerVelocity = 0.01f;
    f32 maxOffset = 0.03f;
    SpringDamper spring = SpringDamper::critical(6.f);
};
class WeaponSway {
public:
    explicit WeaponSway(const WeaponSwaySettings& s = {}) : m_settings(s) {}
    // lookDelta: 이번 프레임 시점 회전 입력 (x = yaw, y = pitch). moveVelocity: 로컬 이동 속도
    Transform update(Vec2 lookDelta, Vec3 moveVelocity, f32 dt) noexcept;

private:
    WeaponSwaySettings m_settings;
    Vec3 m_rot{}, m_rotVel{};
    Vec3 m_pos{}, m_posVel{};
};

struct RecoilSettings {
    Vec3 kickTranslation{0, 0, 0.04f}; // 뒤로
    Vec3 kickRotation{0.06f, 0.f, 0.f}; // 위로 (pitch)
    f32 randomYaw = 0.01f;
    SpringDamper recovery = SpringDamper::critical(5.f);
};
class WeaponRecoil {
public:
    explicit WeaponRecoil(const RecoilSettings& s = {}, u64 seed = 7) : m_settings(s), m_rng(seed) {}
    void fire() noexcept;
    Transform update(f32 dt) noexcept;

private:
    RecoilSettings m_settings;
    Random m_rng;
    Vec3 m_pos{}, m_posVel{};
    Vec3 m_rot{}, m_rotVel{};
};

// ---- 절차적 이동 (확장 인터페이스) ---------------------------------------------------------------------------------
// 발 위치 계획 · 보폭 조정 같은 절차적 이동은 게임마다 달라 인터페이스만 둔다 (구현 예: examples/procedural).
struct LocomotionInput {
    Vec3 velocity{};      // 모델 공간
    f32 turnRate = 0.f;   // rad/s
    f32 dt = 0.f;
};
class ProceduralLocomotion {
public:
    virtual ~ProceduralLocomotion() = default;
    virtual void evaluate(const Skeleton& s, const LocomotionInput& input, Pose& pose) = 0;
};

} // namespace kinetoryta
