# 시간 · 고정 틱 · 이벤트

## 1. 시간

| 개념 | API | 비고 |
|---|---|---|
| Delta Time · Variable Δt | `update(dt)` | 모든 인스턴스 |
| Fixed Δt · Fixed Tick | `FixedTicker(1/60.)` → `advance(frameDt)` 틱 수 · `fixedDelta()` · `alpha()` | 틱 시각 = `tick × dt`이므로 누적 오차가 없습니다. 한 번에 처리할 틱 수에 상한(`maxTicksPerAdvance`)이 있어 지연이 나선처럼 커지지 않습니다. 버린 틱은 `droppedTicks()`로 셉니다. |
| Render Interpolation | `blendPoses(prev, cur, alpha)` | 이벤트를 만들지 않습니다. |
| Animation Clock · Global Pause · Time Scale | `AnimationClock`(일시정지 · 배율 · 누적 시간) | |
| Instance Pause · Speed | `player.pause()` · `setSpeed()` · Tween · Timeline 공통 | 음수 속도는 역재생입니다. |
| Normalized Time · Absolute Time | `normalizedTime()` · `time()` | 절대 시간은 `f64`입니다. |
| Manual Evaluation | `seek()` + `evaluate()` · `sampleClip(t)` | 도구 · 스크러빙용 |

예시: `examples/19_fixed_tick.cpp`를 보세요. 렌더 주기를 144, 30, 50 Hz로 바꿔도 이벤트 수와 루트 모션 위치가 비트 단위로 같았습니다(Windows x64에서 확인).

## 2. Playhead 구간 규칙

`Playhead::advance(dt)`는 이번 갱신에서 지나간 **시간 구간 목록**을 돌려줍니다. 이벤트 수집기와 루트 모션은 이 구간만 봅니다.

| 상황 | 구간 |
|---|---|
| 정방향 | `(from, to]`. 재생 시작과 반복의 0 지점은 `[from, to]`(includeStart) |
| 역방향 | `[to, from)`. 시작이면 `[to, from]` |
| Loop | 끝에 닿으면 `[…, duration]`, 이어서 `[0, …]`. 0의 이벤트는 반복마다 한 번 |
| Ping-Pong | 끝에서 방향을 바꿉니다. 꺾이는 지점의 이벤트는 한 번만(되돌아오는 구간은 includeStart = false) |
| 큰 Δt | 최대 `kMaxSegments`개 구간까지 만들고, 나머지 주기는 `skippedCycles`에 셉니다(이벤트 폭주 방지). |
| Seek | 구간을 만들지 않습니다(이벤트 없음). 다음 advance는 seek 위치를 포함하지 않습니다. `EventPolicy`로 바꿀 수 있습니다. |

## 3. 이벤트 정책

- **점 이벤트**(duration = 0): 구간이 그 시각을 지나면 `Fire`를 한 번 냅니다.
- **범위 이벤트**(duration > 0): 시작을 지나면 `Begin`, 끝을 지나면 `End`를 냅니다. 한 구간이 범위 전체를 덮으면 둘 다 냅니다.
- **순서:** 한 구간 안에서는 진행 방향의 시각 순서를 따르고, 시각이 같으면 트랙에 넣은 순서를 따릅니다. 구간은 차례대로, 소스끼리는 수집 호출 순서대로 처리합니다.
- **교차 페이드:** 슬롯마다 실효 가중치 `wᵢ · Π_{j>i}(1 − wⱼ)`를 계산합니다. `EventPolicy::minWeight` 미만인 소스의 이벤트는 거릅니다. 기본값 0은 모든 이벤트를 내고, 보통 0.5로 두면 주도 클립의 이벤트만 냅니다.
- **완료와 반복:** `kAnimationCompleteEvent`(Once가 끝났을 때 · 반복 횟수를 다 썼을 때), `kAnimationLoopEvent`(주기가 끝날 때)를 냅니다.
- **상태 머신:** 상태 진입 · 이탈 · 전환 시작 · 전환 끝 이벤트를 냅니다(`kStateEnterEvent` 등, `payload.tag` = 상태 이름).
- **고정 틱:** 틱마다 수집합니다. 렌더 보간은 이벤트를 만들지 않습니다.
- **LOD:** 포즈 평가를 건너뛰어도 `update`(시간 · 이벤트 · 루트 모션)는 진행합니다. Cytoryta 어댑터처럼 갱신 주기를 N 틱으로 늘리면 건너뛴 Δt를 다음 갱신에 합쳐 진행하므로 이벤트가 빠지지 않습니다. 이 동작은 시험 `Cytoryta: LOD skips evaluation but keeps every event`로 확인했습니다.
- **필터와 큐:** `EventQueue`(갱신마다 비움) · 이름 필터 · `payload`(tag · int · float · vec3)

## 4. 책임 분리

애니메이션 이벤트는 표현을 위한 알림입니다(발소리, 이펙트, 효과음, UI, 카메라). 네트워크 게임의 권위 판정(공격 적중 등)을 이벤트가 직접 실행하지 않습니다. 게임 로직이 서버 시뮬레이션의 틱 시간과 자기 규칙으로 판정하며, 이벤트는 참고값으로만 씁니다.

## 5. 검증

- `tests/test_time_events.cpp`: Loop · Ping-Pong · 역재생 · 큰 Δt · seek에서 이벤트가 빠지지 않고, 중복되지 않고, 순서가 맞는지 확인합니다.
- `tests/test_player.cpp`: 교차 페이드 가중치 필터와 완료 이벤트를 확인합니다.
