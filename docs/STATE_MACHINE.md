# 애니메이션 상태 머신

```text
StateMachineDef (이름 기반, 직렬화)  ──compileStateMachine()──►  CompiledStateMachine (불변, 공유)
                                                                      │
                                                    StateMachineInstance (현재 상태 · 시간 · 전환, 인스턴스마다)
```

상태 머신은 포즈를 직접 만들지 않습니다. 대신 매 갱신마다 **활성 상태 + 가중치 + 정규화 시간** 목록(`StateMachineOutput`)을 냅니다. AnimationGraph의 StateMachine 노드가 이 목록으로 입력 포즈를 섞습니다. 그래프 없이 `AnimationPlayer`와 함께 써도 됩니다.

## 구성 요소

- **State.** 길이(또는 연결된 모션의 길이)와 반복 여부를 가집니다. 하위 상태 머신(Sub State Machine)이 될 수도 있습니다.
- **특수 상태.** Entry, Exit, Any State가 있습니다.
- **매개변수.** Bool, Int, Float, Trigger가 있습니다(`ParameterSet`).
- **Transition.**
  - 조건 목록(AND): `Greater`, `Less`, `GreaterEqual`, `LessEqual`, `Equal`, `NotEqual`, `IsTrue`, `IsFalse`, `Triggered`
  - 우선순위, 길이, 이징
  - `hasExitTime`/`exitTime`
  - `interruptible`
  - 전환 시 목적지 시작 오프셋

## 전환 규칙

- **조건 결합.** 조건은 모두 만족해야 합니다(AND). OR가 필요하면 전환을 여러 개 둡니다.
- **평가 순서.** Any State 전환을 먼저, 현재 상태의 전환을 나중에 봅니다. 각각 priority가 큰 것부터 보고, priority가 같으면 정의한 순서를 따릅니다.
- **exitTime.** 정규화 시간이 exitTime 이상이어야 전환합니다. 반복 상태는 주기마다 소수부로 판단합니다.
- **자동 전환.** 조건도 exitTime도 없는 전환은 즉시 일어납니다.
- **전환 중단.** 전환이 `interruptible`이 아니면 진행 중에는 새 전환을 평가하지 않습니다. 중단할 때는 두 상태 중 가중치가 큰 쪽에서 새로 섞습니다. 세 상태를 동시에 섞지는 않으므로 중단하는 순간 작은 튐이 있을 수 있습니다.
- **트리거 소비.** 트리거는 그것을 쓴 전환이 소비합니다. 매 갱신마다 쓰지 않은 트리거를 지우려면 `consumeUnusedTriggers`를 켭니다.
- **Exit 상태.** 하위 상태 머신이 Exit에 도달하면 부모 상태는 완료(정규화 시간 1)로 봅니다.

## 무한 전환 · 잘못된 참조 방지

- **컴파일 오류가 나는 경우:**
  - 없는 상태나 매개변수를 참조함
  - 매개변수 타입이 맞지 않음
  - Entry가 없음
  - Any State에 자동 전환이 있음(무한 전환이 됨)
  - 조건 없는 자동 전환만으로 이루어진 순환
  - 하위 상태 머신 중첩 순환
- **실행 중 제한:**
  - 한 갱신에서 최대 `maxTransitionsPerUpdate`번(기본 4) 전환합니다.
  - Any State 전환은 갱신마다 첫 단계에서만 평가합니다.

## 이벤트와 콜백

- **이벤트.** `kStateEnterEvent`, `kStateExitEvent`, `kTransitionBeginEvent`, `kTransitionEndEvent`를 냅니다(`payload.tag` = 상태 이름).
- **콜백.** `setCallbacks`로 상태 진입과 이탈 콜백을 등록합니다. 콜백 안에서 인스턴스를 수정하면 안 됩니다.

예시는 `examples/08_state_machine.cpp`(Idle/Walk/Run/Jump/Fall/Land/Attack/Hit/Death)에 있습니다. 시험은 `tests/test_state_machine.cpp`입니다.
