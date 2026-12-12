# SDK 통합

## 1. 원칙

- **의존 방향.** 항상 `통합 어댑터 → Kinetoryta + 해당 SDK` 방향입니다. 핵심 라이브러리는 Axiontela에만 의존하고, 상위 SDK나 Sandbox는 전혀 모릅니다. `tools/check_module_deps.cmake`가 이 규칙을 검사합니다.
- **선택적 빌드.** 어댑터는 `integrations/<sdk>/`에 있고, 해당 SDK 패키지가 `find_package`로 발견될 때만 빌드됩니다. `KINETORYTA_INTEGRATION_<SDK>=OFF`로 끌 수 있습니다.
- **의존성 그래프.** 어댑터끼리는 서로 포함하지 않습니다. 따라서 Kinetoryta ↔ 다른 SDK 사이에 순환이 생기지 않습니다.
- **API 확인 범위.** 모든 어댑터는 로컬에 있는 SDK의 **실제 0.1.0 패키지 API**만 사용했습니다. 패키지에 없는 API는 가정하지 않았습니다.

```text
Axiontela 0.1.0 ◄── Kinetoryta ◄── integrations/serivexa  ──► Serivexa 0.1.0 ──► Axiontela
                              ◄── integrations/thesoryta ──► Thesoryta 0.1.0 ──► Axiontela
                              ◄── integrations/cytoryta  ──► Cytoryta 0.1.0  ──► Axiontela
                              ◄── integrations/dynamoryta──► Dynamoryta 0.1.0──► Axiontela
```

## 2. 빌드 방법

```powershell
.\build.cmd --preset windows-msvc "-DCMAKE_PREFIX_PATH=E:/sdk/Serivexa;E:/sdk/Thesoryta;E:/sdk/Cytoryta;E:/sdk/Dynamoryta"
.\build.cmd --build --preset windows-msvc-release
.\build.cmd ctest --preset windows-msvc-release -L integration
```

네 SDK 모두 Axiontela 0.1.0 EXACT를 요구합니다. Kinetoryta도 같은 버전(`axiontela.lock.json`)을 쓰므로 충돌하지 않습니다.

## 3. 어댑터별 상태

| SDK | 타깃 | 제공 기능 | 검증 |
|---|---|---|---|
| **Serivexa** | `Kinetoryta::Integration::Serivexa` | `AnimationAssetRecord`(이름 · SDK 버전 · 형식 버전 · 메타데이터 · `.knta` 바이트)를 Serivexa binary/JSON(base64)으로 저장. `toRecord`/`fromRecord`는 형식 major와 메타데이터 일치를 검사하고, 오류는 `toKinetorytaError`로 변환 | **검증됨**(Win x64): 왕복 시 포즈가 비트 단위로 일치하고, 변조된 입력과 잘린 입력을 거부 |
| **Thesoryta** | `Kinetoryta::Integration::Thesoryta` | `IAssetLoader` 3종(문서 · 클립 · 골격). 자산 타입은 `kinetoryta.animation`이고 `registerAnimationAsset`/`registerKinetorytaLoaders`로 등록. VFS · 캐시 · 비동기 로딩은 Thesoryta가 담당 | **검증됨**: 메모리 VFS에서 로드와 캐시 재사용을 확인하고, 깨졌거나 빈 자산은 실패 처리 |
| **Cytoryta** | `Kinetoryta::Integration::Cytoryta` | 컴포넌트 10종(Skeleton · AnimationPlayer · AnimationGraph · Pose · SkinningPalette · RootMotion · AnimationEvents · AnimationLOD · IK · Morph), 시스템 3종(`kinetoryta.animation.update` / `.ik` / `.skinning`, `parallelEach`), `registerAnimationSystems` · `addAnimatedCharacter` · `addGraphCharacter` | **검증됨**: 직렬 실행과 JobSystem(3) 실행의 결과가 같고, 루트 모션 누적이 정상이며, LOD를 써도 이벤트가 빠지지 않고, IK가 목표에 도달 |
| **Dynamoryta** | `Kinetoryta::Integration::Dynamoryta` | `toTransform3`/`fromTransform3`, `buildRagdoll`(뼈 방향 캡슐과 Dynamoryta 질량 계산), `poseToBodies`/`bodiesToPose`, `PhysicsBlendController`(애니메이션→물리, 물리→애니메이션 전환과 복귀 혼합) | **부분 검증**: 변환과 혼합만 시험함. Dynamoryta 0.1에는 3D 월드/바디 시뮬레이션 API가 없어(0.2 예정) 실제 래그돌 시뮬레이션은 연결하지 못함 |
| **Graphics SDK** | — | 계약만 있음([integrations/graphics/README.md](../integrations/graphics/README.md)). Kinetoryta는 팔레트, `writeGpuPalette`(`GpuPaletteLayout`), `packInfluencesForGpu`, `buildDenseMorphBuffer`를 제공 | **미구현** |
| **Genesyra** | — | 계약만 있음([integrations/genesyra/README.md](../integrations/genesyra/README.md)). `PropertyAnimator`가 핵심 기능을 제공 | 저장소가 로컬에 없어 **미구현 · 미검증** |
| **Nova** | — | 계약만 있음([integrations/nova/README.md](../integrations/nova/README.md)). C ABI가 기반 | 저장소가 로컬에 없어 **미검증** |
| **Sonoryta** | — | 오디오 큐 트랙과 이벤트(`payload.tag` = 사운드 ID)를 응용이 Sonoryta 재생으로 연결 | 어댑터 **미구현** |
| **Afferoryta** | — | 입력값을 그래프 매개변수로 넘기는 것은 응용 몫. 별도 어댑터는 필요 없다고 판단 | — |

## 4. 다른 SDK에 필요한 변경(요구사항만 기록, 다른 저장소는 수정하지 않음)

| SDK | 요구사항 | 이유 |
|---|---|---|
| Dynamoryta | 3D 강체 월드, 바디 생성, 관절(구 · 경첩 · 콘 트위스트), 키네마틱 바디의 목표 변환 설정 API | 래그돌, 물리 애니메이션, 키네마틱 동기화를 실제로 실행하려면 필요 |
| Graphics SDK | 스키닝 팔레트용 구조화 버퍼 · 상수 버퍼 업로드 경로, 정점 셰이더의 4/8 영향 LBS · DQS 변형, 모프 델타 버퍼 | GPU 스키닝 어댑터를 만들려면 필요 |
| Cytoryta | (현재 API로 충분) 시스템이 Executor를 직접 받을 수 있으면 `evaluateBatch`를 그대로 재사용할 수 있음 | 선택 사항 |
| Thesoryta | `.knta` 확장자를 기본 자산 타입 표에 등록(현재는 registry 메타데이터로 지정해야 함) | 사용 편의 |
| Nova | 불투명 포인터, 출력 포인터 인수, 콜백 없는 C 함수 호출 지원 여부 확인 | C ABI 바인딩 |
