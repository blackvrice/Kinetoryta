# 애니메이션 그래프

```text
GraphDef (편집 · 직렬화)  ──compileGraph()──►  CompiledGraph (불변, 공유)  ──►  GraphInstance (캐릭터마다)
```

## 1. 노드

| 종류 | 입력 | 설명 |
|---|---|---|
| `ClipPlayer` | — | 클립을 재생합니다(속도 매개변수, 반복, 이벤트, 루트 모션). |
| `Blend` | 2 | 매개변수 가중치로 선형 혼합합니다. |
| `AdditiveBlend` | base, additive | 기준 자세는 자원으로 받습니다. |
| `LayerBlend` | base + N | 레이어마다 가중치와 `BoneMask`(브랜치 이름)를 둡니다. |
| `BlendSpace1D/2D` | N | 샘플 위치, 매개변수, 시간 동기화를 다룹니다. |
| `StateMachine` | N(상태 수) | 컴파일된 상태 머신의 출력으로 섞습니다. |
| `Sequence` | N | 차례로 재생합니다(앞 입력이 끝나면 다음 입력). |
| `Selector` | N | 정수 매개변수로 고르고, 바꿀 때 교차 페이드합니다. |
| `PoseCache` | 1 | 한 번 평가한 결과를 여러 곳에서 다시 씁니다. |
| `BoneMask` | 1 | 마스크 밖의 뼈를 rest로 되돌립니다. |
| `IK` | 1 | `algorithm` 속성으로 해법을 고릅니다(TwoBone · CCD · FABRIK · Jacobian 전치 · DLS). 목표와 극 벡터는 매개변수(Vec3)로 받습니다. |
| `Constraint` | 1 | `ConstraintStack` 자원을 씁니다. |
| `Retarget` | 0 | 리타기터 자원에 소스 클립을 연결합니다. |
| `Procedural` · `Custom` | N | 응용 함수 자원입니다. Procedural은 `ProceduralFn`, Custom은 `AnimNode` 인터페이스와 그 팩토리로 만듭니다. |
| `Output` | 1 | 최종 포즈입니다. |

에디터(예: Sandbox Studio)는 `nodeMetadata()`로 노드 종류별 입력 핀, 속성 이름과 타입, 기본값, 설명을 얻습니다. 노드 에디터 GUI 자체는 SDK에 포함하지 않습니다.

## 2. 컴파일

`compileGraph`는 다음 일을 합니다.

- **검증:** 연결, 입력 수, 자원 번호, 매개변수 타입, 뼈 이름
- **순환 검출:** DFS 3색 방식이며, 오류 메시지에 경로를 보여 줍니다.
- **불필요한 노드 제거:** 출력에서 닿지 않는 노드를 뺍니다.
- **실행 순서:** 의존하는 노드를 먼저 평가하도록 정합니다.
- **버퍼 배정:** 생존 구간을 분석해 포즈 버퍼를 다시 씁니다.
- **클립 바인딩:** 이 단계에서 만듭니다.

## 3. 실행

1. `update(dt, events)`
   - 출력에서 입력 쪽으로 가중치를 전파합니다.
   - 가중치가 0인 노드는 시간이 흐르지 않고 평가도 하지 않습니다(relevancy).
   - 상태에 진입하거나 선택을 바꾸면, 그 입력 아래 노드들의 시간을 처음으로 되돌립니다.
2. `evaluate(pose)`: 실행 순서대로 관련 노드만 평가합니다. 재생 중 힙 할당은 없습니다.
3. **디버깅과 프로파일링**
   - `debugInfo()`: 노드별 가중치, 시간, 활성 상태
   - `lastEvaluateNanoseconds()`
   - `setProfiling(true)`를 켜면 노드별 평가 시간을 측정해 `debugInfo()`에 기록합니다.

예시는 `examples/09_animation_graph.cpp`, 시험은 `tests/test_graph.cpp`(순환, 잘못된 입력, 매개변수 타입 오류 등)를 보세요. 실측은 64 뼈, 7 노드 기준으로 update와 evaluate 합쳐 12.2 µs입니다([BENCHMARKS.md](BENCHMARKS.md)).
