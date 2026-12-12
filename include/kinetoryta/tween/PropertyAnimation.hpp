#pragma once
// GUI 속성 애니메이션 (Tween 모듈) — CSS 와 같은 의미의 Transition · Keyframe Animation · Spring.
//
// 역할 분리 (docs/INTEGRATION.md "Genesyra")
//   Kinetoryta : 시간에 따른 속성 값 계산 (전이 · 키프레임 · 스프링 · 재지정 · 이벤트)
//   Genesyra   : GXML/GCSS 파싱 → TransitionSpec · KeyframeAnimationSpec 생성, 위젯 속성에 값 적용 (changes())
// 위젯 종류를 모른다. 대상 = TargetId (u64, 호스트가 정한다) + LifetimeToken (위젯이 사라지면 자동 제거 — 해제 후 사용 없음).
//
// 의미 (CSS 와 같게)
//   - Transition: setValue 로 값이 바뀌면, 그 속성의 TransitionSpec 이 있으면 "지금 보이는 값" 에서 새 값으로 전이한다
//     (진행 중 재지정 시 튀지 않는다). spec 이 없으면 즉시 바뀐다.
//   - Keyframe animation: offset [0,1] 의 정지점, 정지점마다 이징, iterationCount (무한 가능), direction
//     (normal · reverse · alternate · alternate-reverse), fill-mode (none · forwards · backwards · both).
//     애니메이션 값이 Transition · 기본값보다 우선한다.
//   - 이산 값 (bool 가시성 · i32): 가시성은 전이 중 "어느 한쪽이 보이면 보인다" (CSS visibility), 그 밖은 끝에서 바뀐다.
//   - Spring transition: duration 대신 스프링으로 (f32 · Vec2 · Vec3 · Vec4 · Color · Rect).
//
// 스레드 안전: 한 애니메이터를 UI 스레드 하나에서.
//
//   PropertyAnimator anim;
//   const PropertyId opacity = PropertyId::of("opacity");
//   anim.addTarget(widgetId, widget.life.token());
//   anim.setTransition(widgetId, {opacity, 0.2f, 0.f, Easing::EaseOut});
//   anim.setValue(widgetId, opacity, 1.f, /*animate*/ false);
//   anim.setValue(widgetId, opacity, 0.f);         // hover 해제 → 0.2 초 동안
//   anim.update(dt);
//   for (const PropertyChange& c : anim.changes()) host.apply(c.target, c.property, c.value);

#include <optional>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include <kinetoryta/core/Lifetime.hpp>
#include <kinetoryta/core/Name.hpp>
#include <kinetoryta/curve/Easing.hpp>
#include <kinetoryta/tween/Spring.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

using PropertyId = NameId;
using TargetId = u64;

using PropertyValue = std::variant<f32, Vec2, Vec3, Vec4, Color, Rect, Transform, i32, bool>;

// 같은 타입 사이 보간 (다르면 t < 1 이면 a)
[[nodiscard]] PropertyValue interpolate(const PropertyValue& a, const PropertyValue& b, f32 t);

struct TransitionSpec {
    PropertyId property{};
    f32 duration = 0.f;
    f32 delay = 0.f;
    Ease ease = Easing::EaseInOut; // CSS 기본 "ease" 에 가까운 값 — 정확히 원하면 Ease::cubicBezier(.25,.1,.25,1)
    bool spring = false;           // true 면 duration 대신 스프링
    SpringParams springParams{};
};

enum class AnimationDirection : u8 { Normal, Reverse, Alternate, AlternateReverse };
enum class FillMode : u8 { None, Forwards, Backwards, Both };

struct KeyframeStop {
    f32 offset = 0.f; // [0, 1]
    std::vector<std::pair<PropertyId, PropertyValue>> values;
    Ease ease = Easing::Linear; // 이 정지점에서 다음 정지점까지
};

struct KeyframeAnimationSpec {
    NameId name{};
    std::vector<KeyframeStop> stops; // offset 순 (아니면 play 가 정렬)
    f32 duration = 1.f;
    f32 delay = 0.f;
    f32 iterationCount = 1.f; // 무한 = std::numeric_limits<f32>::infinity()
    AnimationDirection direction = AnimationDirection::Normal;
    FillMode fillMode = FillMode::None;
};

struct PropertyChange {
    TargetId target = 0;
    PropertyId property{};
    PropertyValue value;
};

struct AnimationNotification {
    enum class Kind : u8 { TransitionStart, TransitionEnd, AnimationStart, AnimationIteration, AnimationEnd };
    Kind kind = Kind::TransitionStart;
    TargetId target = 0;
    NameId name{}; // 속성 (전이) 또는 애니메이션 이름
};

class PropertyAnimator {
public:
    // 대상 등록. token 이 만료되면 다음 update 에서 지운다 (콜백 · 변경 알림 없음)
    void addTarget(TargetId target, LifetimeToken token = {});
    void removeTarget(TargetId target);
    [[nodiscard]] bool hasTarget(TargetId target) const noexcept { return m_targets.contains(target); }
    [[nodiscard]] usize targetCount() const noexcept { return m_targets.size(); }

    void setTransition(TargetId target, const TransitionSpec& spec);
    void clearTransition(TargetId target, PropertyId property);
    // 기본 값을 바꾼다. animate = true 이고 전이 spec 이 있으면 지금 보이는 값에서 전이
    void setValue(TargetId target, PropertyId property, const PropertyValue& value, bool animate = true);

    // 키프레임 애니메이션 (대상마다 이름으로 여러 개 — 같은 속성이면 나중에 시작한 것이 이긴다)
    void play(TargetId target, const KeyframeAnimationSpec& spec);
    void stop(TargetId target, NameId animation);
    void pause(TargetId target, NameId animation, bool paused = true);

    void update(f32 dt);

    // 지금 보이는 값
    [[nodiscard]] std::optional<PropertyValue> value(TargetId target, PropertyId property) const;
    // 이번 update 에서 바뀐 값 (호스트가 위젯에 적용)
    [[nodiscard]] const std::vector<PropertyChange>& changes() const noexcept { return m_changes; }
    [[nodiscard]] const std::vector<AnimationNotification>& notifications() const noexcept { return m_notes; }
    // 진행 중인 전이 · 애니메이션이 있는가 (없으면 호스트가 프레임 갱신을 멈춰도 된다)
    [[nodiscard]] bool active() const noexcept;

private:
    struct Transition {
        PropertyValue from;
        PropertyValue to;
        f32 elapsed = 0.f;
        f32 duration = 0.f;
        f32 delay = 0.f;
        Ease ease{};
        bool spring = false;
        std::vector<Spring<f32>> springs; // 성분별
    };
    struct Property {
        PropertyId id{};
        PropertyValue base;
        PropertyValue shown;
        std::optional<Transition> transition;
        bool hasBase = false;
    };
    struct Animation {
        KeyframeAnimationSpec spec;
        f32 time = 0.f;
        bool paused = false;
        bool finished = false;
        u32 lastIteration = 0;
    };
    struct Target {
        LifetimeToken token;
        std::vector<Property> properties;
        std::vector<TransitionSpec> transitions;
        std::vector<Animation> animations;
    };
    Property& property(Target& t, PropertyId id);
    const TransitionSpec* transitionFor(const Target& t, PropertyId id) const noexcept;
    void startTransition(TargetId id, Property& p, const TransitionSpec& spec, const PropertyValue& from,
                         const PropertyValue& to);
    // 애니메이션의 이 시각 값 (속성 하나). 적용되지 않으면 nullopt
    static std::optional<PropertyValue> sampleAnimation(const Animation& a, PropertyId id, bool& active);

    std::unordered_map<TargetId, Target> m_targets;
    std::vector<PropertyChange> m_changes;
    std::vector<AnimationNotification> m_notes;
};

// 성분 배열 변환 (스프링 · 사용자 보간용). 성분 수를 돌려준다 (Transform 은 10: t3 · r4 · s3)
usize propertyComponents(const PropertyValue& v, f32 out[10]) noexcept;
void setPropertyComponents(PropertyValue& v, const f32 in[10]) noexcept;

} // namespace kinetoryta
