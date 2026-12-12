# 아키텍처

## 1. 목표와 원칙

Kinetoryta는 "시간에 따라 바뀌는 상태"를 계산하는 범용 애니메이션 SDK입니다. 게임 클라이언트, 스튜디오 도구, GUI, ECS, 물리, 영상 편집, 모델링, 로봇 운동학 시뮬레이션에서 함께 쓰는 것을 목표로 합니다.

1. **엔진 무관성.** 렌더러, GUI 위젯, 엔티티, 파일 시스템을 모릅니다. 입력은 시간, 매개변수, 데이터이고 출력은 값, 포즈, 행렬, 이벤트입니다.
2. **불변 데이터와 인스턴스 상태 분리.** Skeleton, AnimationClip, CompiledGraph, CompiledTimeline, CompiledStateMachine, CompressedClip은 `shared_ptr<const T>`로 공유합니다. 재생 위치나 캐시 같은 상태는 Player, Instance 쪽에 둡니다. 같은 클립을 쓰는 캐릭터가 1만 개여도 클립 데이터는 복사되지 않습니다.
3. **편집 데이터와 런타임 분리.** `*Def` 값 타입(에디터가 직접 수정)을 `compile*()`로 검증하고 해석해 불변 런타임 객체로 만듭니다. Timeline, StateMachine, Graph, ConstraintStack이 이 방식을 따릅니다.
4. **단계 분리.** 샘플링과 혼합으로 로컬 포즈를 만들고, 계층 변환으로 모델 행렬을, 스키닝으로 팔레트를 만듭니다. 정점 변형과 GPU 업로드는 상위 계층이 합니다.
5. **예외 없는 오류.** 모든 실패는 `Result<T>`(Axiontela `std::expected<T, Error>`)로 돌려줍니다. C ABI 경계에서는 예외를 잡아 오류 코드로 바꿉니다.
6. **재생 중 힙 할당 최소화.** 크로스 페이드 바인딩을 처음 만들 때를 빼면, 정상 재생 중에는 할당이 없습니다. 벤치마크의 `alloc/call` 열로 확인합니다.
7. **검증과 구현 상태 구분.** 문서와 ROADMAP은 "구현"과 "실제로 실행해 검증"을 따로 표시합니다.

## 2. 모듈과 의존성

```text
                 Axiontela (Base · Math · Task)          ← 필수 외부 의존성
                            │
                          Core  (math · time · curve · event · diagnostics · executor · simd · lifetime)
          ┌────────┬────────┼─────────────┐
        Tween   Timeline  Sprite       Skeletal (skeleton · pose · clip · player · blend · skinning · morph ·
                                         │        retargeting · recording · root motion · lod · 2D)
                              ┌──────────┼──────────────┐
                          Kinematics   Compression       │
                       (IK · constraint · procedural)    │
                              └────► Graph ◄─────────────┘   (state machine · animation graph)
                                      │
                Serialization  ◄── Skeletal · Compression · Graph · Timeline
                                      │
                FFI (C ABI, kinetoryta_c) ◄── 전부 (PRIVATE)

  integrations/  (선택)  Serivexa · Thesoryta · Cytoryta · Dynamoryta 어댑터 → Kinetoryta + 해당 SDK
```

- 이 표는 [cmake/KinetorytaModules.cmake](../cmake/KinetorytaModules.cmake)에만 정의되어 있습니다. 모듈은 표에서 자기보다 앞에 있는 모듈에만 의존할 수 있습니다(위상 순서). 그래서 표 형식상 순환 의존을 만들 수 없습니다.
- [tools/check_module_deps.cmake](../tools/check_module_deps.cmake)는 ctest `ModuleDependencies`와 CI `lint`에서 실행되며 다음을 검사합니다.
  - 모든 `#include <kinetoryta/<dir>/…>`가 그 파일이 속한 모듈의 (전이) 의존 안에 있는가
  - 핵심 소스가 상위 SDK나 그래픽 API 헤더를 포함하지 않는가
  - 어댑터끼리 서로 포함하지 않는가
  - 검사기 자체도 확인했습니다. 일부러 위반 include를 넣으면 실패를 보고합니다.
- `KINETORYTA_MODULE_<Name>=OFF`로 모듈을 끌 수 있습니다. 켜진 모듈이 필요로 하는 의존 모듈은 자동으로 켜집니다.

### 요구 모듈 ↔ 구현 위치

| 요구 모듈 | 디렉터리 (헤더 / 소스) | CMake 타깃 |
|---|---|---|
| Core · Math · Time · Curve · Event · Diagnostics | `core` `math` `time` `curve` `event` `diagnostics` (+ `src/simd`) | Core |
| Tween | `tween` | Tween |
| Timeline | `timeline` | Timeline |
| Sprite | `sprite` | Sprite |
| Clip · Player · Skeleton · Pose · Skeletal · Skinning · Morph · Blend · Retargeting · Recording | `clip` `player` `skeleton` `pose` `skeletal` `skinning` `morph` `blend` `retargeting` `recording` | Skeletal |
| Kinematics · Constraint · Procedural | `kinematics` `constraint` `procedural` | Kinematics |
| StateMachine · Graph | `state_machine` `graph` | Graph |
| Compression | `compression` | Compression |
| Serialization | `serialization` | Serialization |
| FFI | `ffi` | FFI |

Clip, Player, Blend 같은 작은 모듈을 각각 CMake 타깃으로 나누지 않고 Skeletal 하나로 묶었습니다. 이 모듈들은 서로 강하게 얽혀 있어 따로 쓸 일이 거의 없고, 타깃을 줄이면 링크 순서와 패키지가 단순해집니다. 헤더 디렉터리는 요구 모듈별로 나뉘어 있습니다.

## 3. 데이터 흐름(골격 캐릭터 한 프레임)

```text
 고정 틱 (FixedTicker)                                   렌더 프레임
 ───────────────────────────────────────────────────    ─────────────────────────────
 parameters ─► GraphInstance.update(dt, events)          blendPoses(prev, cur, alpha)
               │  StateMachine 전환 · 가중치 전파              │
               │  Clip 노드: Playhead 구간 → 이벤트 · 루트 모션  ▼
               ▼                                           computeModelMatrices
 GraphInstance.evaluate(pose)  ── 로컬 Pose (SoA)           computeSkinningPalette ─► GPU 버퍼 (Graphics SDK)
   ClipPlayer → sample (cursor 캐시, 압축 클립 임의 접근)
   Blend / Additive / Layer(mask) / BlendSpace
   IK · Constraint · Procedural · Retarget
 RootMotionAccumulator ◄── rootMotionDelta()   (실제 이동 · 충돌은 게임)
 EventQueue ─► 게임 로직 (발소리 · 이펙트 · 판정 참고 — 권위 판정은 게임 규칙)
```

## 4. 수학 규약

[MATH_CONVENTIONS.md](MATH_CONVENTIONS.md)에 자세히 있습니다. 요약하면 다음과 같습니다.

- 오른손 좌표계, +Y 위, −Z 앞, +X 오른쪽(glTF와 같음)
- 거리는 미터, 시간은 초, 각도는 라디안
- 열 우선 행렬, 열 벡터(`v' = M v`), `부모 × 자식 = 월드`
- 해밀턴 쿼터니언 `(x, y, z, w)`. `a * b`는 b를 먼저 적용
- 벡터, 쿼터니언, 4×4 행렬은 Axiontela Math 타입을 그대로 씁니다. Dynamoryta도 같은 타입이라 변환 비용이 없습니다.

## 5. 메모리와 성능

- **SoA 포즈.** `translations[] · rotations[] · scales[]`를 연속 배열로 둡니다. 혼합과 압축 해제가 SIMD 커널로 한 번에 지나갑니다.
- **SIMD.** 스칼라가 기준 구현이고 SSE2, AVX2(x64), NEON(ARM64) 커널이 있습니다. CPUID와 XGETBV로 실행 중에 고르므로 지원하지 않는 명령어는 실행되지 않습니다. AVX-512는 아직 없습니다(계획).
- **키 검색.** 순차 커서(직전·다음 구간을 먼저 확인, O(1))를 쓰고, 맞지 않으면 이진 탐색으로 넘어갑니다.
- **병렬 처리.** `Executor` 인터페이스를 둡니다. `SerialExecutor`가 있고, `JobSystemExecutor`는 Axiontela Task의 JobSystem 위에서 동작합니다. 분할은 count, grain, slot에만 의존하므로 결과가 스레드 수와 무관합니다. 캐릭터끼리 데이터를 공유하지 않으므로 잠금도 없습니다.
- **LOD.** 포즈 평가만 줄입니다(갱신 주기, 뼈 마스크, 예산과 우선순위). 시간과 이벤트는 항상 진행합니다.
- 자세한 실측값은 [BENCHMARKS.md](BENCHMARKS.md)에 있습니다.

## 6. 스레드 안전 요약

| 객체 | 규칙 |
|---|---|
| Skeleton · AnimationClip · ClipBinding · Compiled* · CompressedClip · SpriteSheet/Clip · MorphTargetSet · Retargeter | 불변. 여러 스레드가 동시에 읽어도 안전합니다. |
| AnimationPlayer · GraphInstance · TimelineInstance · StateMachineInstance · Tween* · PropertyAnimator · Pose · EventQueue | 인스턴스마다 한 스레드에서 씁니다. 서로 다른 인스턴스는 병렬로 처리해도 됩니다. |
| `setActiveSimdPath` | 전역 설정이므로 평가가 진행 중이 아닐 때만 부릅니다. |
| C ABI | [C_ABI.md](C_ABI.md) 5장을 보세요. 핸들 하나는 한 스레드에서 쓰고, 마지막 오류는 스레드별로 저장됩니다. |

## 7. 오류 처리와 입력 검증

- 빌더(`SkeletonBuilder`, `ClipBuilder`)와 컴파일러(`compileGraph`, `compileStateMachine`, `compileTimeline`, `ConstraintStack::compile`)가 입력을 검증합니다.
  - 순환 참조
  - 잘못된 부모나 참조
  - 이름 중복
  - 유한하지 않은 값
  - 입력 수
  - 매개변수 타입
- 파일 읽기(`readDocument`)는 신뢰할 수 없는 입력을 전제로 합니다. 크기, CRC, 원소 수, 문자열 길이, 중첩 깊이, 열거값을 검사하고, 객체를 만들 때 빌더 검증을 한 번 더 거칩니다. 이 경로는 결정적 퍼즈 시험과 libFuzzer로 확인합니다.
