# FK · IK · 제약

## 1. Forward Kinematics

- 계층 변환: `computeModelTransforms` · `computeModelMatrices`
- 사슬: `makeIkChain(root, tip)` — 각 뼈의 부모가 바로 앞 뼈여야 합니다.
- 끝점: `endEffector(chain)`
- 한 뼈의 모델 변환: `modelTransformOf`

## 2. Inverse Kinematics

모든 IK는 로컬 회전만 바꿉니다. 이동과 크기는 그대로이므로 뼈 길이가 유지됩니다. 목표와 극 벡터는 모델 공간 좌표입니다.

| 해법 | 성격 |
|---|---|
| `solveTwoBone` | 해석적 해법(코사인 법칙) + 극 벡터 |
| `solveCcd` | Cyclic Coordinate Descent. 관절 제한을 지원합니다. |
| `solveFabrik` | 위치 기반으로 풀고 회전으로 바꿉니다. 관절 제한은 변환 뒤에 적용합니다. |
| `solveJacobian` | 자코비안 전치 · 감쇠 최소제곱(DLS). 확장 인터페이스 `IkSolver`로도 제공합니다. |
| `solveMultiChain` | 여러 사슬을 우선순위 순서로 풉니다. 공유 뼈는 뒤 사슬의 결과가 이깁니다. |

- **설정**(`IkSettings`): `maxIterations` · `tolerance`(수렴 기준, 미터) · `weight`(IK Blending, 원래 회전과 nlerp) · `limits`(관절 제한: Hinge · Cone) · `targetLimit`(위치 제한 · 작업 공간) · `damping`
- **결과**(`IkResult`): `reachable` · `converged` · `iterations` · `error`
- **안전한 실패:**
  - 목표가 도달 불가능한 거리에 있으면 사슬을 목표 방향으로 곧게 폅니다(`examples/11`에서 팔 길이 0.55 m를 그대로 유지하는 것으로 확인).
  - 수렴에 실패하면 마지막 근사를 남기고 `converged = false`를 돌려줍니다.
  - 축이 퇴화해도 대체 축을 써서 NaN이 생기지 않습니다.
- **성능:** CCD · FABRIK · DLS는 사슬 크기 32까지 스택 버퍼를 쓰므로 풀이마다 할당이 0입니다(벤치마크로 확인).
- **범위:** 로봇 · 기계 장비의 운동학 시뮬레이션에 쓸 수 있습니다. 실제 하드웨어 제어와 안전 제어는 범위 밖입니다.

## 3. 활용

- 발 지면 보정(two-bone · 극 벡터 = 무릎 앞)
- 무기 · 손잡이 파지(two-bone 또는 그래프 IK 노드, 목표 매개변수 사용)
- 시선(`LookAtController`, procedural)
- 로봇 팔(FABRIK · DLS + 경첩 제한, `examples/12`)

## 4. 제약 조건

`ConstraintStack`: 제약 정의를 `compile(skeleton)`하고 `evaluate(pose, scratch)`합니다.

| 제약 | 의미 |
|---|---|
| LookAt · Aim | 축이 목표를 향하게 합니다(up 벡터 사용). |
| Parent | 대상의 변환을 오프셋과 함께 따릅니다. |
| Position · Rotation · Scale · CopyTransform · CopyRotation · CopyPosition | 성분을 복사합니다(축 선택). |
| Distance | 대상과의 거리를 범위로 제한합니다. |
| JointLimit | 경첩 · 원뿔 제한 |
| Multi-Target | 대상마다 가중치를 주고, 정규화한 가중 평균을 씁니다(위치는 선형, 회전은 nlerp 누적). |

**평가 순서**(`compile`이 정합니다):

- 제약 A의 대상이 제약 B로 움직이거나 B의 자손이면 B를 먼저 평가합니다.
- 제약된 뼈끼리 조상 · 자손 관계이면 조상 쪽을 먼저 평가합니다.
- 순서가 같으면 추가한 순서를 따릅니다.

**순환 처리:**

- 대상이 제약된 뼈 자신이거나 그 자손이면 `ValidationFailed` 오류입니다.
- 정렬할 수 없는 순환 의존도 `ValidationFailed` 오류입니다.

평가할 때마다 모델 변환을 갱신하므로, 뒤 제약은 앞 제약의 결과를 봅니다. 가중치 w는 원하는 변환과 현재 변환을 섞는 비율입니다.
