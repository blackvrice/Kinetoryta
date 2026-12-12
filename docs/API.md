# 공개 API 색인

공개 C++ API는 `include/kinetoryta/<모듈>/*.hpp`에 있습니다. 모든 기호는 `namespace kinetoryta`(inline `abi_v0_1`) 안에 있습니다. 각 헤더 앞부분의 주석에 규칙, 스레드 안전성, 사용 예가 있습니다. 이 표는 헤더에서 자동으로 뽑은 색인입니다. C ABI는 [C_ABI.md](C_ABI.md)를 보세요.

**공통 규칙**

- 실패할 수 있는 함수는 `Result<T>` / `Status`를 돌려줍니다(`std::expected`, 예외 없음).
- 불변 공유 객체는 `std::shared_ptr<const T>`로 다룹니다.
- 출력 버퍼는 호출자가 소유한 `std::span`입니다(평가 경로에서는 할당하지 않음).
- 이름은 `NameId`(FNV-1a 32)로 다룹니다.

| 헤더 | CMake 모듈 | 내용 | 주요 타입 |
|---|---|---|---|
| [`kinetoryta/blend/Blend.hpp`](../include/kinetoryta/blend/Blend.hpp) | Skeletal | 포즈 혼합 (Blend 모듈) | `PoseAccumulator`, `PoseLayer`, `BlendSample`, `BlendSpace1D`, `BlendSpace2D`, `BlendSpaceClip` |
| [`kinetoryta/clip/AnimationClip.hpp`](../include/kinetoryta/clip/AnimationClip.hpp) | Skeletal | 애니메이션 클립 (Clip 모듈) | `TrackKeys`, `BoneTrack`, `FloatTrack`, `ClipMarker`, `RootMotionSettings`, `AnimationClip`, `ClipBuilder`, `ClipBinding`, `SamplingCache` |
| [`kinetoryta/compression/Compression.hpp`](../include/kinetoryta/compression/Compression.hpp) | Compression | 애니메이션 압축 (Compression 모듈) | `CompressionSettings`, `CompressedChannel`, `CompressedTrack`, `CompressedClipData`, `CompressionStats`, `CompressedSamplingCache`, `CompressedClip`, `CompressionError` |
| [`kinetoryta/constraint/Constraint.hpp`](../include/kinetoryta/constraint/Constraint.hpp) | Kinematics | 애니메이션 제약 조건 (Constraint 모듈) | `ConstraintTarget`, `ConstraintDef`, `ConstraintStack` |
| [`kinetoryta/core/Executor.hpp`](../include/kinetoryta/core/Executor.hpp) | Core | 병렬 실행 인터페이스 (Core 모듈). Kinetoryta 는 스레드를 직접 만들지 않고 Executor 에 일을 나눠 준다 | `Executor`, `RangeSplit`, `SerialExecutor`, `JobSystemExecutor` |
| [`kinetoryta/core/FunctionRef.hpp`](../include/kinetoryta/core/FunctionRef.hpp) | Core | 소유하지 않는 호출 가능 참조 (Core 모듈) — 힙 할당 없이 람다를 넘긴다. 호출되는 동안만 유효하다 | `FunctionRef` |
| [`kinetoryta/core/Lifetime.hpp`](../include/kinetoryta/core/Lifetime.hpp) | Core | 수명 토큰 (Core 모듈) — 콜백 대상이 먼저 사라져도 매달린 포인터 · 해제 후 사용이 생기지 않게 한다 | `LifetimeToken`, `LifetimeOwner` |
| [`kinetoryta/core/Name.hpp`](../include/kinetoryta/core/Name.hpp) | Core | 이름 식별자 (Core 모듈). 런타임 비교는 32비트 해시로, 원래 문자열은 정의 데이터에만 둔다 | `NameId` |
| [`kinetoryta/core/Simd.hpp`](../include/kinetoryta/core/Simd.hpp) | Core | SIMD 경로 선택 (Core 모듈). 모든 커널은 스칼라 경로가 기준 구현이다. 그 밖의 경로는 | `CpuFeatures`, `SkinningKernelArgs`, `SimdKernels` |
| [`kinetoryta/core/Types.hpp`](../include/kinetoryta/core/Types.hpp) | Core | 기본 자료형 · 오류 모델 (Core 모듈). Axiontela Base 를 그대로 쓴다 (중복 구현하지 않는다) | `SdkVersion` |
| [`kinetoryta/core/Validation.hpp`](../include/kinetoryta/core/Validation.hpp) | Core | 검증 보고서 (Core 모듈) — Skeleton · Graph · State Machine · 파일 검증이 같은 형식으로 문제를 모은다 | `ValidationIssue`, `ValidationReport` |
| [`kinetoryta/curve/Curve.hpp`](../include/kinetoryta/curve/Curve.hpp) | Core | 애니메이션 곡선 (Curve 모듈) — 키프레임 · 접선 · 가중 접선 · 외삽 · 편집 · 순차 캐시 검색 | `Keyframe`, `CurveCursor`, `Curve` |
| [`kinetoryta/curve/CurveOps.hpp`](../include/kinetoryta/curve/CurveOps.hpp) | Core | 곡선 연산 (Curve 모듈): 굽기 (Bake) · 재표본화 (Resample) · 단순화 (Simplify) · 혼합 (Blend) |  |
| [`kinetoryta/curve/Easing.hpp`](../include/kinetoryta/curve/Easing.hpp) | Core | 이징 함수 (Curve 모듈). 입력 · 출력 t ∈ [0, 1] (Elastic · Back 은 출력이 범위를 잠시 넘는다) | `CubicBezierEase`, `StepsEase`, `Ease` |
| [`kinetoryta/curve/Interpolation.hpp`](../include/kinetoryta/curve/Interpolation.hpp) | Core | 보간 함수 (Curve 모듈). T 는 +, -, * f32 를 갖는 값 (f32 · Vec2 · Vec3 · Vec4 · Color …) | `CubicSpline` |
| [`kinetoryta/curve/QuatCurve.hpp`](../include/kinetoryta/curve/QuatCurve.hpp) | Core | 회전 곡선 (Curve 모듈). 쿼터니언 키프레임 | `QuatKey`, `QuatCurve` |
| [`kinetoryta/diagnostics/Profiler.hpp`](../include/kinetoryta/diagnostics/Profiler.hpp) | Core | 분석 · 디버깅 도구 (Diagnostics 모듈): 구간 시간 측정 · 카운터. 그래프 프로파일링 · 벤치마크가 쓴다 | `ProfileSample`, `ProfileRecorder`, `ScopedProfile` |
| [`kinetoryta/event/Event.hpp`](../include/kinetoryta/event/Event.hpp) | Core | 애니메이션 이벤트 (Event 모듈) | `EventPayload`, `AnimationEvent`, `EventRecord`, `EventPolicy`, `EventTrack`, `EventQueue` |
| [`kinetoryta/graph/AnimationGraph.hpp`](../include/kinetoryta/graph/AnimationGraph.hpp) | Graph | 노드 기반 애니메이션 그래프 (Graph 모듈) | `NodeProperty`, `NodeDef`, `PropertyMeta`, `NodeMetadata`, `GraphContext`, `AnimNode`, `GraphResources`, `GraphDef`, `CompiledNode`, `CompiledGraph` |
| [`kinetoryta/kinematics/Ik.hpp`](../include/kinetoryta/kinematics/Ik.hpp) | Kinematics | 순운동학 · 역운동학 (Kinematics 모듈) | `IkChain`, `JointLimit`, `PositionLimit`, `IkSettings`, `IkResult`, `IkSolver`, `IkTask`, `MultiChainResult` |
| [`kinetoryta/math/Color.hpp`](../include/kinetoryta/math/Color.hpp) | Core | 색 · 사각형 (Math 모듈) — 속성 애니메이션 · GUI 애니메이션의 값 타입 | `Color`, `Rect` |
| [`kinetoryta/math/Coordinate.hpp`](../include/kinetoryta/math/Coordinate.hpp) | Core | 좌표계 변환 (Math 모듈). Kinetoryta 기준 = 오른손 · +Y 위 · -Z 앞 (glTF) | `CoordinateSystem`, `CoordinateConverter` |
| [`kinetoryta/math/DualQuat.hpp`](../include/kinetoryta/math/DualQuat.hpp) | Core | 이중 쿼터니언 (Math 모듈) — 강체 변환 (회전 + 이동) 의 혼합. Dual Quaternion Skinning 에서 쓴다 | `DualQuat` |
| [`kinetoryta/math/Math.hpp`](../include/kinetoryta/math/Math.hpp) | Core | 애니메이션 수학 (Math 모듈) — 벡터 · 쿼터니언 | `AxisAngle` |
| [`kinetoryta/math/Matrix.hpp`](../include/kinetoryta/math/Matrix.hpp) | Core | 3x3 · 4x4 행렬 (Math 모듈). Mat4 는 Axiontela 의 열 우선 행렬, Mat3 은 여기서 정의한다 (Axiontela 에 없다) | `Mat3` |
| [`kinetoryta/math/Transform.hpp`](../include/kinetoryta/math/Transform.hpp) | Core | 변환 (Math 모듈): Translation · Rotation · Scale. 애니메이션 포즈의 기본 단위 | `Transform` |
| [`kinetoryta/morph/Morph.hpp`](../include/kinetoryta/morph/Morph.hpp) | Skeletal | 형태 변환 (Morph 모듈) — 모프 타깃 · 블렌드 셰이프 · 얼굴 표정 · 립싱크 · 정점 애니메이션 | `MorphTarget`, `CorrectiveMorph`, `MorphTargetSet`, `MorphWeights`, `MorphChannelBinding`, `VisemeMapping`, `VertexAnimationClip` |
| [`kinetoryta/player/AnimationPlayer.hpp`](../include/kinetoryta/player/AnimationPlayer.hpp) | Skeletal | 애니메이션 플레이어 (Player 모듈). 5장 · | `PlayOptions`, `CrossFadeOptions`, `AnimationPlayer` |
| [`kinetoryta/pose/Pose.hpp`](../include/kinetoryta/pose/Pose.hpp) | Skeletal | 자세 (Pose 모듈) | `Pose`, `BoneMask` |
| [`kinetoryta/procedural/Procedural.hpp`](../include/kinetoryta/procedural/Procedural.hpp) | Kinematics | 절차적 애니메이션 (Procedural 모듈) | `Random`, `SineWave`, `DampedOscillation`, `SpringDamper`, `SecondaryMotionSettings`, `SecondaryMotion`, `LookAtSettings`, `LookAtController`, `BreathingSettings`, `IdleVariation` |
| [`kinetoryta/recording/Recorder.hpp`](../include/kinetoryta/recording/Recorder.hpp) | Skeletal | 애니메이션 기록 (Recording 모듈) — 런타임 포즈 · f32 채널 · 이벤트를 기록해 AnimationClip 으로 만든다 | `RecorderOptions`, `PoseRecorder` |
| [`kinetoryta/retargeting/Retarget.hpp`](../include/kinetoryta/retargeting/Retarget.hpp) | Skeletal | 리타깃팅 (Retargeting 모듈) — 서로 다른 골격 사이에서 애니메이션 재사용 | `HumanoidBone`, `RetargetMap`, `RetargetReport`, `Retargeter` |
| [`kinetoryta/serialization/Binary.hpp`](../include/kinetoryta/serialization/Binary.hpp) | Serialization | 이진 부호화 도구 (Serialization 모듈) — 바이트 순서와 무관한 리틀 엔디언 읽기 · 쓰기, varint, CRC-32 | `ByteWriter`, `ReadLimits`, `ByteReader` |
| [`kinetoryta/serialization/Document.hpp`](../include/kinetoryta/serialization/Document.hpp) | Serialization | Kinetoryta 네이티브 애니메이션 형식 (.knta) — Serialization 모듈. 형식 명세: | `RetargetMapDef`, `NamedCurve`, `AnimationDocument`, `WriteOptions`, `ReadOptions`, `ReadReport` |
| [`kinetoryta/skeletal/Lod.hpp`](../include/kinetoryta/skeletal/Lod.hpp) | Skeletal | 애니메이션 LOD · 대량 평가 (Skeletal 모듈) | `LodLevel`, `LodSettings`, `LodInput`, `LodDecision`, `CharacterInstance`, `BatchStats` |
| [`kinetoryta/skeletal/RootMotion.hpp`](../include/kinetoryta/skeletal/RootMotion.hpp) | Skeletal | 루트 모션 (Skeletal 모듈) | `RootMotionDelta`, `RootMotionExtractor`, `RootMotionAccumulator` |
| [`kinetoryta/skeletal/Skeletal2D.hpp`](../include/kinetoryta/skeletal/Skeletal2D.hpp) | Skeletal | 2D 골격 애니메이션 · 2D 메시 변형 (Skeletal 모듈) | `Transform2D` |
| [`kinetoryta/skeleton/Skeleton.hpp`](../include/kinetoryta/skeleton/Skeleton.hpp) | Skeletal | 골격 (Skeleton 모듈) | `BoneHandle`, `Socket`, `Skeleton`, `SkeletonBuilder` |
| [`kinetoryta/skinning/Skinning.hpp`](../include/kinetoryta/skinning/Skinning.hpp) | Skeletal | 스키닝 데이터 계산 (Skinning 모듈) | `SkinInfluences4`, `SkinInfluences8`, `SkinInfluencesVar`, `SkinBinding`, `SkinMeshInput`, `SkinMeshOutput`, `SkinOptions`, `DualQuatPalette`, `GpuInfluenceFormat` |
| [`kinetoryta/sprite/Sprite.hpp`](../include/kinetoryta/sprite/Sprite.hpp) | Sprite | 2D 스프라이트 애니메이션 (Sprite 모듈) | `SpriteRegion`, `SpriteSheet`, `SpriteFrame`, `SpriteClip`, `SpriteDrawState`, `SpriteAnimator`, `SpriteTransition`, `SpriteController` |
| [`kinetoryta/state_machine/StateMachine.hpp`](../include/kinetoryta/state_machine/StateMachine.hpp) | Graph | 애니메이션 상태 머신 (Graph 모듈) | `ParameterDef`, `ParameterLayout`, `ParameterSet`, `TransitionConditionDef`, `TransitionDef`, `StateDef`, `StateMachineDef`, `CompiledCondition`, `CompiledTransition`, `CompiledState` |
| [`kinetoryta/time/Playhead.hpp`](../include/kinetoryta/time/Playhead.hpp) | Core | 재생 위치 (Time 모듈) — 클립 · Tween · 타임라인 · 스프라이트가 공유하는 재생 상태 기계 | `TimeSegment`, `PlayheadStep`, `Playhead` |
| [`kinetoryta/time/Time.hpp`](../include/kinetoryta/time/Time.hpp) | Core | 시간 (Time 모듈) | `AnimationClock`, `FixedTicker` |
| [`kinetoryta/timeline/Timeline.hpp`](../include/kinetoryta/timeline/Timeline.hpp) | Timeline | 타임라인 (Timeline 모듈) | `TimelineSegment`, `TimelineTrackDef`, `TimelineGroupDef`, `TimelineMarker`, `TimeRange`, `TimelineDef`, `CompiledTimeline`, `TimelineFloat`, `TimelineVec3`, `TimelineRotation` |
| [`kinetoryta/tween/Interpolate.hpp`](../include/kinetoryta/tween/Interpolate.hpp) | Tween | Tween 값 보간 규칙 (Tween 모듈). TweenLerp<T> 를 특수화하면 사용자 정의 타입도 Tween 할 수 있다 | `TweenLerp` |
| [`kinetoryta/tween/PropertyAnimation.hpp`](../include/kinetoryta/tween/PropertyAnimation.hpp) | Tween | GUI 속성 애니메이션 (Tween 모듈) — CSS 와 같은 의미의 Transition · Keyframe Animation · Spring | `TransitionSpec`, `KeyframeStop`, `KeyframeAnimationSpec`, `PropertyChange`, `AnimationNotification`, `PropertyAnimator` |
| [`kinetoryta/tween/Spring.hpp`](../include/kinetoryta/tween/Spring.hpp) | Tween | 스프링 애니메이션 (Tween 모듈) — 속성 애니메이션 · 절차적 자세에 쓰는 경량 감쇠 진동자 | `SpringParams`, `Spring` |
| [`kinetoryta/tween/Tween.hpp`](../include/kinetoryta/tween/Tween.hpp) | Tween | 속성 Tween (Tween 모듈) — 특정 위젯 · 게임 오브젝트에 종속되지 않는다. 값은 onUpdate 콜백 또는 value() 로 읽는다 | `Tweenable`, `Tween` |
| [`kinetoryta/tween/TweenGroup.hpp`](../include/kinetoryta/tween/TweenGroup.hpp) | Tween | Tween 묶음 (Tween 모듈): Sequence (차례로) · Parallel (동시에). 그룹도 Tweenable 이라 중첩할 수 있다 | `TweenGroup` |
| [`kinetoryta/tween/TweenManager.hpp`](../include/kinetoryta/tween/TweenManager.hpp) | Tween | Tween 관리 (Tween 모듈) | `TweenHandle`, `TweenManager`, `FloatTweenBatch` |

FFI: [`kinetoryta/ffi/kinetoryta.h`](../include/kinetoryta/ffi/kinetoryta.h)(C99, `Kinetoryta::FFI`)

통합 어댑터 헤더: `integrations/<sdk>/include/kinetoryta_integration/<sdk>/*.hpp`([INTEGRATION.md](INTEGRATION.md))
