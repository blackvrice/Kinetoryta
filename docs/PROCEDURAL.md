# 절차적 애니메이션 · Tween · GUI 애니메이션

## 1. 절차적 애니메이션(Kinematics 모듈의 `procedural/`)

가벼운 움직임 오프셋을 만듭니다. 충돌이나 강체가 필요하면 Dynamoryta를 쓰세요. 난수는 시드가 고정된 `Random`(SplitMix64)을 쓰므로, 같은 시드와 같은 Δt 열을 주면 같은 결과가 나옵니다(같은 플랫폼 기준).

| 기능 | API |
|---|---|
| Noise | `valueNoise1D` · `fractalNoise1D` · `noise3` |
| Sine Wave · Oscillation | `SineWave` · `DampedOscillation` |
| Spring | `SpringDamper`(스칼라 · 벡터) · `tween/Spring.hpp`의 `Spring<T>` |
| Secondary Motion · Follow | `SecondaryMotion`(꼬리 · 머리카락 · 안테나 사슬, 강성 · 감쇠 · 중력) |
| Look At | `LookAtController`(최대 각도 · 속도 제한 · 가중치) |
| Breathing · Idle Variation | `BreathingSettings` · `IdleVariation` |
| Camera Shake | `CameraShake`(트라우마² 방식 · 잡음 · 감쇠) |
| Weapon Sway · Recoil | `WeaponSway` · `WeaponRecoil` |
| Procedural Locomotion | `ProceduralLocomotion` 인터페이스(확장 지점 · 0.1에는 구현체 없음) |

## 2. Tween(Tween 모듈)

```cpp
Tween<f32> tween;
tween.from(0.f).to(1.f).duration(0.25f).ease(Easing::CubicOut)
     .onUpdate([&](f32 v) { opacity = v; });
tween.play();
tween.update(dt);
```

- **자료형:** f32 · f64 · i32(반올림) · Vec2/3/4 · Quat(slerp) · Color · Rect · Transform · bool(끝에서 전환) · 사용자 타입(`TweenLerp<T>` 특수화)
- **기능:**
  - 재생 제어: duration · delay · loop/repeat · reverse · ping-pong · pause · resume · cancel · restart · seek · speed
  - 콜백: 완료 콜백 · 사용자 이징 · 수명 토큰(`bind`)
- **조합:** `TweenGroup`(Sequence · Parallel, 중첩 가능)
- **대량 처리:** `TweenManager`(핸들 · 세대 번호, 해제 후 사용 방지) · `FloatTweenBatch`(SoA로 대량 f32 갱신)
- **이징:** Linear · Quad · Cubic · Quart · Quint · Sine · Expo · Circ · Elastic · Bounce · Back의 In/Out/InOut, CSS `steps()`(`StepsEase`), CSS `cubic-bezier`(`Ease::cubicBezier`), 사용자 곡선

## 3. Spring

- **적분:** 반암시적 오일러를 고정 하위 단계(1/240초)로 돌립니다. 그래서 Δt를 어떻게 나누든 총 시간이 같으면 결과가 같습니다(같은 플랫폼 기준).
- **기본값:** stiffness 170, damping 26, mass 1. `SpringParams::fromDampingRatio(zeta, omega)`로 감쇠비와 고유 진동수를 지정할 수도 있습니다.

## 4. GUI 애니메이션(`PropertyAnimator`, Genesyra용)

| 역할 | 담당 |
|---|---|
| 시간에 따른 속성 값 계산(Transition · Keyframes · Spring · 재지정 · 이벤트) | **Kinetoryta** |
| GXML/GCSS 파싱 → `TransitionSpec` · `KeyframeAnimationSpec` 생성, `changes()`를 위젯에 적용 | **Genesyra** |

- **대상 식별.** 대상은 `TargetId`(u64, 호스트가 정함)와 `LifetimeToken`으로 구분합니다. 위젯이 파괴되면 다음 `update`에서 콜백 없이 자동으로 제거되므로 해제 후 사용이 생기지 않습니다. 예제 20과 `tests/test_tween.cpp`로 확인했습니다.
- **CSS와 같은 의미:**
  - Transition은 "지금 보이는 값"에서 출발하므로 진행 중에 값을 다시 지정해도 튀지 않습니다.
  - Keyframes는 offset별 이징, iterationCount(무한 포함), direction, fill-mode를 지원합니다.
  - 애니메이션 값이 Transition과 기본값보다 우선합니다.
  - 가시성은 CSS `visibility` 규칙을 따릅니다.
- **지원 속성 예:** opacity · position · size · scale · rotation · color · border(width · color) · border-radius · transform · visibility · layout(Rect) · scroll. 값 타입(`PropertyValue`)과 이름(`PropertyId`)만 있으면 됩니다.
- **활용 예:** hover · click, 메뉴 · 팝업 · 모달, 툴팁, 탭 · 페이지 전환, Fade In/Out, 리스트 항목 추가 · 제거(레이아웃 Rect 전이), 차트 값 변화, 진행 바, 창 크기 변경. 모두 Transition, Keyframes, Spring의 조합으로 표현합니다.
