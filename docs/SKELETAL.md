# 골격 애니메이션

장 번호는 헤더 주석에서 가리키는 번호와 같습니다.

## 1. Skeleton

- **불변.** `shared_ptr<const Skeleton>`이며, 여러 인스턴스가 하나의 정의를 공유합니다.
- **`SkeletonBuilder::build()` 검증:** 이름 중복 · 빈 이름 · 잘못된 부모 · 순환 · 뿌리 없음 · 유한하지 않은 값을 검사합니다. 실패하면 `ValidationFailed`와 함께 원인 뼈를 알려 줍니다.
- **위상 정렬.** 부모가 항상 자식보다 앞에 오도록 뼈를 다시 줄 세웁니다. 그래서 계층 평가가 한 번의 선형 순회로 끝납니다. 빌더 번호와 최종 번호의 대응은 `builderToBone()`으로 알 수 있습니다.
- **용어:**
  - **rest pose:** 애니메이션이 없을 때의 로컬 변환입니다.
  - **bind pose:** 스킨을 붙일 때의 모델 자세입니다. inverse bind = bind 모델 행렬의 역행렬이며, 주지 않으면 rest pose로 계산합니다.
  - **socket / attachment:** 뼈 기준 오프셋에 붙은 이름 있는 부착점입니다.
  - **BoneHandle:** 골격 ID와 번호의 쌍입니다. 다른 골격의 번호를 잘못 쓰는 실수를 잡아냅니다.
- 메타데이터는 문자열 쌍으로 저장합니다.

## 2. Clip · Pose

- **AnimationClip**(불변)
  - 뼈 이름별 이동 · 회전 · 크기 키를 가집니다. 채널마다 키 시각이 따로입니다.
  - 이름 있는 f32 채널(모프 · 사용자 곡선), 이벤트 · 마커, 루트 모션 설정, 반복 설정, 메타데이터, 버전을 가집니다.
  - 회전 키는 `build()`가 정규화하고 반구를 맞춥니다.
- **ClipBinding**: 클립의 뼈 이름을 골격 번호로 묶습니다. 골격마다 한 번 만들고 공유합니다.
- **Pose**: SoA(`translations[] · rotations[] · scales[]`)로 저장합니다. `SamplingCache`는 채널별 키 커서를 들고 있어 순차 재생에서 키를 O(1)로 찾습니다.

## 3. 평가 단계(서로 분리)

1. 샘플링 · 혼합 · IK · 제약 → **로컬 Pose**
2. 계층 변환 → **모델 행렬**(`computeModelMatrices`, 정확한 행렬 곱) 또는 TRS(`computeModelTransforms`, IK · 제약용 근사)
3. 스키닝 → **팔레트**(`computeSkinningPalette` = 모델 × inverse bind)
4. 정점 변형(CPU `skin*`) 또는 GPU 업로드(상위 계층)

## 4. Blend

| 방식 | API |
|---|---|
| Linear · Cross Fade | `blendPoses(a, b, w)` — 이동 · 크기는 선형, 회전은 반구를 보정한 nlerp. SIMD 커널을 씁니다. |
| Weighted | `PoseAccumulator` — Σwᵢ·poseᵢ / Σwᵢ. 가중치 합이 0이면 기본 포즈를 유지합니다. |
| Additive | `makeAdditivePose(source, reference)` → `applyAdditive(base, add, w)`. **기준 자세를 명시적으로 넘겨야 합니다**(보통 클립 첫 프레임 또는 rest). |
| Override · Layered | `blendPosesMasked` · 그래프 `LayerBlend` 노드 |
| Per-Bone · Masked | `BoneMask`(`fromBranch` — 예: chest 아래 = 상체) |
| 1D · 2D Blend Space | `BlendSpace1D` · `BlendSpace2D`(들로네 삼각분할 + 무게중심 좌표, 볼록 껍질 밖의 입력은 껍질 위로 투영) · `sampleBlendSpace` |
| 동기화 | 정규화 시간을 공유합니다. 혼합 주기 길이는 `syncedDuration`(가중 평균)입니다. |

예를 들어 "걸으면서 상체로 공격"은 하체 걷기와 상체 공격 레이어를 chest 브랜치 마스크로 겹쳐 만듭니다(`examples/07`, `09`).

## 5. AnimationPlayer

- `play · stop · pause · resume · restart · seek · setSpeed`(음수 = 역재생) · Loop · Once · Ping-Pong · 반복 횟수
- `crossFade(clip, duration, ease)`: 슬롯은 최대 4개이고, 넘치면 가장 오래된 슬롯을 버립니다.
- `normalizedTime` · `state` · 완료 이벤트 · 콜백 · 교차 페이드 시간 동기화(`PlayOptions::sync` = `CrossFadeSync`)
- 정상 재생 중 힙 할당은 0입니다. 6000프레임 동안 0회로 측정했습니다. 교차 페이드로 **새 클립의 ClipBinding을 처음 만들 때만** 할당이 일어납니다(벤치마크 `alloc/call 0.37~0.53`). 바인딩을 미리 만들어 넘기면 이 할당도 없앨 수 있습니다.

## 6. Root Motion

- **추출:** 루트 뼈의 수평 이동, 선택적으로 수직 이동, Y 축 회전(yaw)을 추출합니다.
- **델타 정의:** `Δ = yaw(a)⁻¹ · (p(b) − p(a))`로, 구간 시작 시점의 캐릭터 기준 공간에서 표현합니다.
- **반복 · 역재생:** 반복 경계에서 구간이 나뉘므로 뒤로 점프하는 값이 생기지 않습니다. 역재생은 음의 델타가 됩니다.
- **혼합 · 제자리:** 혼합은 가중 평균입니다. In-Place는 포즈에서 추출한 성분을 0초 값으로 되돌려 만듭니다.
- **누적 · 리타깃:** 누적은 `RootMotionAccumulator`, 리타깃은 크기 비율로 합니다.
- **경계:** 실제 오브젝트 이동 · 충돌 · 네트워크 권위 상태는 상위 시스템이 맡습니다.

## 7. Skinning

- **영향 형식:**
  - 4 영향(기본, SIMD 경로)
  - 8 영향(선택, 스칼라 경로)
  - 가변(CSR) — `reduceInfluences`로 4/8개로 줄이며, 큰 가중치부터 남기고 다시 정규화합니다.
- **보조 함수:** `normalizeWeights`, `validateInfluences`(범위 · 유한성 · 음수 · 합 검사)
- **LBS(Linear Blend Skinning):**
  - 스칼라 · SSE2 · AVX2 경로와 병렬 버전(`skinLinearParallel`)이 있습니다.
  - 법선은 균일 크기를 전제합니다. 비균일 크기에서는 `skinNormalsInverseTranspose`를 켜면 정확해집니다.
- **DQS(Dual Quaternion Skinning) 제한:**
  - 이중 쿼터니언은 크기를 표현하지 못합니다.
  - 뼈 행렬에 **비균일 크기 또는 음수 크기(det < 0)**가 있으면 그 뼈를 "DQS 불가"로 분류합니다. 그 뼈의 영향을 받는 정점은 LBS로 계산하고, `DualQuatPalette::bonesNeedingLinear`로 보고합니다.
  - 균일한 양수 크기는 정점마다 가중 평균한 크기를 따로 곱합니다.
- **GPU:**
  - `GpuPaletteLayout`과 `packInfluencesForGpu`로 GPU가 읽을 배치만 만듭니다.
  - 버퍼 생성과 셰이더는 Graphics SDK나 응용이 맡습니다. DX12 · Vulkan · Metal 의존성은 없습니다.
- **Skinning LOD:** `reduceInfluenceCount`로 정점당 영향 수를 줄입니다.

## 8. Morph

- **가중치 계산:** `MorphWeights`
  - 클립 f32 채널을 이어 주는 `MorphChannelBinding`
  - 보정 타깃 `CorrectiveMorph`(가중치 곱)
  - 립싱크 `applyVisemes`
- **정점 처리:**
  - CPU: `applyMorphTargets`
  - GPU: `buildDenseMorphBuffer`([타깃][정점] 조밀 배열), `selectActiveMorphs`(상위 N개)
- 정점 애니메이션은 `VertexAnimationClip`(프레임 보간)으로 합니다.

## 9. LOD · 대량 평가

- **입력:** 거리 · 가시성 · 중요도 같은 판단 재료는 외부에서 받습니다(`decideLod`).
- **줄이는 대상:** 포즈 평가 주기 · 뼈 LOD(깊이 · 마스크) · IK · 제약 단순화 플래그
- **예산:** `selectByBudget`으로 평가할 캐릭터를 우선순위 순서로 고르고, 밀린 캐릭터는 이전 포즈를 다시 씁니다.
- **병렬 평가:** `evaluateBatch(executor, characters, dt, eventQueues, grain)`가 캐릭터별로 독립 평가합니다. 결과는 직렬 실행과 비트 단위로 같습니다(`examples/18`, `tests/test_multithread.cpp`).

## 10. Retargeting

- **사상 만들기:** `RetargetMap::byName`으로 시작합니다.
  - 이름을 정규화합니다(대소문자 · 구분자 · 흔한 접두사 제거). 예: `mixamorig:LeftArm` → `leftarm`
  - 사람형 별칭 표를 함께 씁니다.
- **수동 보정:** 자동 사상은 출발점입니다. `map()`(수동 사상), `setRotationOffset`(회전 보정), `setTranslationMode`를 씁니다.
  - 예: `examples/13`에서는 원본 골격이 허벅지를 `legL`이라 불러 Mixamo 관례(`LeftUpLeg`/`LeftLeg`)와 한 마디씩 어긋났습니다. 이를 수동으로 고쳤습니다.
- **회전:** 모델 공간에서 기준 자세 대비 차이를 옮깁니다. 기준 자세의 모양이 다르면 `setSourceReference`/`setTargetReference`로 맞춥니다(Rest Pose Correction).
- **이동:** 기본은 대상의 뼈 길이를 유지합니다. 루트 · 골반은 높이 비율로 크기를 보정합니다.
- **두 가지 모드:** 런타임 `retarget()`(const + scratch), 오프라인 `retargetClip()`(이벤트 · 루트 모션 유지)
- **결과 확인:** `RetargetReport`에서 사상되지 않은 뼈와 길이 비율을 봅니다.
- **한계:** 구조가 다른 골격을 자동으로 완벽하게 바꿀 수 있다고 가정하지 않습니다.

## 11. Recording

- `PoseRecorder`로 런타임 포즈 · f32 채널 · 이벤트를 기록해 `AnimationClip`으로 만듭니다.
- 상수 채널은 키 하나로 줄이고, rest와 같은 채널은 아예 뺍니다.
- 쓰임새: 리플레이, 리타깃 결과 굽기, 절차적 애니메이션 굽기
