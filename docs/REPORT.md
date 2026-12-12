# Kinetoryta 0.1.0 최종 결과 보고서

- **작성일:** 2026-12-11
- **검증 환경:** Windows 11 Pro x64, Intel i7-14700K, MSVC 19.44(VS 2022)

> **검증 범위.** 이 보고서에서 "검증"은 위 Windows x64 환경에서 직접 빌드하고 실행해 통과했다는 뜻입니다. Linux, macOS, ARM64, GCC, Clang, TSan, UBSan, GitHub Actions는 **한 번도 실행하지 않았으므로 모두 미검증**입니다. 저장소에는 아직 커밋도 없고, 원격 저장소에 올리지도 않았습니다.

## 1. 구현 완료 기능

| 영역 | 내용 | 검증 근거 |
|---|---|---|
| Math | Vec/Quat/Mat4(Axiontela), Mat3, Transform(TRS 합성 · 분해 · 역), 오일러 6순서, 축각, 이중 쿼터니언, 좌표계 변환, 계층 전파 | `test_math`(12) |
| Curve | Step · Linear · Bilinear · Trilinear · Lerp · Nlerp · Slerp · Squad · Hermite · Cubic Spline · Catmull-Rom · Bézier · B-Spline, 가중 탄젠트, 외삽, 굽기 · 재샘플 · 단순화 · 혼합, 순차 커서와 이진 탐색, 쿼터니언 반구 정렬 | `test_curve`(10), 예제 02 |
| Easing | Linear, Quad~Quint, Sine, Expo, Circ, Elastic, Bounce, Back(In/Out/InOut), Smoothstep, CSS cubic-bezier · steps, 사용자 곡선 | `test_curve` |
| Tween · GUI | Tween<T>(자료형 11종 + 사용자 타입), Sequence/Parallel, Manager, Batch, Spring, PropertyAnimator(CSS Transition · Keyframes · fill · direction), 수명 토큰 | `test_tween`(10), 예제 01 · 20 |
| Timeline | 편집/런타임 분리, 트랙 13종, 그룹, 솔로/뮤트/가중치, 재생 · 반복 범위, 중첩, 오디오 큐(이벤트만 냄) | `test_timeline`(7), 예제 03 |
| Clip · Player · Event | 불변 공유 클립, 바인딩, Play/Pause/Seek/Speed/역재생/핑퐁/교차 페이드/동기화, 이벤트 정책(점 · 범위 · 가중치 필터 · 완료 · 반복) | `test_player`(7), `test_time_events`(9) |
| Skeleton · Pose | 검증(순환 · 부모 · 중복 · 비유한값), 위상 정렬, bind/rest, 소켓, BoneHandle, SoA 포즈 | `test_skeleton`(9) |
| Blend | 선형 · 가중 · additive · override · 마스크 · 레이어, 1D/2D 블렌드 스페이스, 동기화 | `test_blend`(10), 예제 07 · 10 |
| Skinning · Morph | LBS(scalar/SSE2/AVX2/병렬), DQS(비균일 크기는 LBS로 대체), 4/8/가변 영향, 정규화, GPU 배치, LOD, 모프 · 보정 · 비즘 · 정점 애니메이션 | `test_skinning`(6), `test_simd`(3), 예제 15 |
| State Machine · Graph | 매개변수 4종, Any/Entry/Exit/Sub, 우선순위, exit time, 중단 가능 전환, 무한 전환 방지, 노드 16종, 컴파일 · 검증 · 순환 검출 · 프로파일 | `test_state_machine`(6), `test_graph`(6), 예제 08 · 09 |
| Kinematics | FK, Two-bone, CCD, FABRIK, Jacobian(전치 · DLS), 다중 사슬, 관절 · 위치 제한, 가중치, 제약 11종 + 다중 대상, 순환 검사 | `test_kinematics`(7), `test_constraint`(4), 예제 11 · 12 |
| Retarget · Root Motion · Procedural | 이름 · 별칭 자동 사상 + 수동 보정, 기준 자세 보정, 런타임/오프라인, 루트 모션 추출 · 누적 · 혼합 · 제자리, 잡음 · 파형 · 스프링 · 2차 움직임 · LookAt · 호흡 · 카메라 흔들림 · 무기 흔들림 · 반동 | `test_retarget`(5), `test_procedural`(7), 예제 13 · 14 · 16 |
| 2D | 스프라이트 시트 · 클립 · 방향 · 뒤집기 · 컨트롤러(Sandbox 호환), 2D 골격 · 메시 변형 · IK | `test_sprite`(4), 예제 04 · 05 |
| Compression | 채널 분류, 키 축소, VBR 양자화, smallest-three, 오차 검증과 재압축, 임의 접근 | `test_compression`(4), 예제 17 |
| Serialization | `.knta` 1.0(청크 · CRC · 버전 · 한도 검증) | `test_serialization`(6), 퍼즈 |
| LOD · 멀티스레드 | LOD 결정, 예산, 일괄 평가, Executor(Serial · Axiontela JobSystem), 직렬과 병렬 결과 비트 동일 | `test_multithread`(2), 예제 18 · 19 |
| C ABI | 함수 96개, 불투명 핸들, struct_size 버전 관리, 스레드별 오류 | `test_ffi_cpp`(4), 예제 21(C), consumer_c |
| 통합 | Serivexa · Thesoryta · Cytoryta · Dynamoryta 어댑터 | Integration 시험 4개 |
| 패키지 | 설치 · export · find_package 구성 요소, zip + sha256, Axiontela 동봉 | 압축을 푼 패키지로 소비자 빌드 성공 |

## 2. 미구현 기능

- **임포터:** glTF/GLB, BVH, COLLADA, FBX(라이선스 검토 단계)
- **SIMD:** AVX-512 경로
- **어댑터:** Graphics SDK(GPU 스키닝), Genesyra, Nova, Sonoryta
- **확장 지점(구현체 없음):** 절차적 보행(`ProceduralLocomotion`)
- **Dynamoryta 실제 시뮬레이션 연결:** Dynamoryta 0.1에 3D 월드 API가 없음
- **C ABI 범위 밖:** 타임라인, 상태 머신 단독 사용, 리타깃, 모프, 스프라이트
- 대표 기능의 Linux/macOS 패키지

## 3. 버전별 진행률

[ROADMAP.md](../ROADMAP.md)를 보세요. 기능 구현은 0.1~0.9 범위가 끝났고, 0.10~0.13 범위는 일부만 끝났습니다. 다만 모든 단계의 완료 기준 중 "3개 OS 검증"은 충족하지 못했습니다.

## 4. 모듈별 상태

| CMake 모듈 | 헤더 디렉터리 | 상태 |
|---|---|---|
| Core | core · math · time · curve · event · diagnostics | ✅ |
| Tween | tween | ✅ |
| Timeline | timeline | ✅ |
| Sprite | sprite | ✅ |
| Skeletal | skeleton · pose · clip · player · skeletal · blend · skinning · morph · retargeting · recording | ✅ |
| Kinematics | kinematics · constraint · procedural | ✅ |
| Graph | state_machine · graph | ✅ |
| Compression | compression | ✅(압축률은 기초 수준) |
| Serialization | serialization | ✅(`.knta`) · 임포터 ⬜ |
| FFI | ffi | 🟡 일부 영역만 |

## 5. SDK 의존성 구조

```text
Axiontela 0.1.0  ◄── Kinetoryta (Core ◄ Tween/Timeline/Sprite/Skeletal ◄ Kinematics/Compression ◄ Graph ◄ Serialization ◄ FFI)
                 ◄── integrations/{serivexa, thesoryta, cytoryta, dynamoryta} → 각 SDK 0.1.0 → Axiontela
```

- 핵심 라이브러리는 Axiontela 하나에만 의존합니다. 순환이 없다는 것은 `ModuleDependencies` 시험으로 자동 검사합니다.
- 자세한 내용은 [ARCHITECTURE.md](ARCHITECTURE.md), [DEPENDENCIES.md](DEPENDENCIES.md), [INTEGRATION.md](INTEGRATION.md)를 보세요.

## 6. 공개 API

- C++ API: [API.md](API.md)(헤더 50개)
- C ABI: [C_ABI.md](C_ABI.md)

## 7. 운영체제 · CPU 아키텍처별 지원 현황

| | x64 | ARM64 |
|---|---|---|
| Windows | **검증**(MSVC, Debug/Release, static/shared, ASan, 퍼즈) | CI 구성만 · 미실행 |
| Linux | CI 구성만 · 미실행 | CI 구성만 · 미실행 |
| macOS | CI 구성만 · 미실행 | CI 구성만 · 미실행 |

SIMD 경로: scalar ✅, SSE2 ✅, AVX2 ✅, NEON(코드만 있고 컴파일 미확인) 🚫, AVX-512 ⬜.

## 8. 시험 실행 결과(Windows x64, MSVC 19.44)

| 구성 | 결과 |
|---|---|
| Debug, 정적(단위 11 · 예제 21 · 벤치마크 스모크) | 33/33 |
| Release, 정적 + 통합 4 + 모듈 검사 + 퍼즈 스모크 | 38/38 |
| Release, 공유 라이브러리(windows-msvc-shared) | 34/34 |
| Debug, ASan(+ FuzzDocumentSmoke) | 34/34 |
| libFuzzer + ASan, `.knta` 읽기 60초 | 879,950회 실행, 충돌 0 |
| 설치 → 소비자(Release) / 압축 패키지 → 소비자(Debug · Release) | 2/2, 2/2, 2/2 |
| 모듈 의존성 검사기 | 90개 파일 통과. 일부러 넣은 위반은 검출 |

단위 시험 케이스는 모두 141개(doctest)입니다(Sprite 상태 없는 평가 3개 추가 후, Release 38/38 통과). **TSan, UBSan, 메모리 누수 전용 도구(LSan, Valgrind)는 실행하지 않았습니다.** MSVC ASan은 누수를 검사하지 않습니다.

## 9. 벤치마크 실측 결과 요약

[BENCHMARKS.md](BENCHMARKS.md)에 측정한 값 전부가 있습니다. 아래는 64 뼈 기준입니다.

- 샘플링 2.0 µs, FK 1.9 µs, 팔레트 0.57 µs, 혼합 0.42 µs, Player 전체 2.65 µs, 그래프(7 노드) 11.9 µs
- 군중 10,000명 직렬 60.6 ms(캐릭터당 6.1 µs), LOD 적용 시 27.1 ms
- Tween 100,000개 13.5 ms(Vec4는 6.7 ms), 타임라인(트랙 70개) 2.35 µs, 이벤트 0.43 µs

## 10. SIMD 성능 비교

| 커널 | SSE2 / scalar | AVX2 / scalar |
|---|---|---|
| LBS 50k 정점 | 1.82× | 1.79× |
| Mat4 × Mat4 | 4.04× | 2.31× |
| Quat nlerp | 1.10× | 1.20× |
| Float lerp | **0.80×**(느림) | 0.97× |

## 11. 멀티스레드 성능 비교(10,000 캐릭터)

| 스레드 | 1 | 2 | 4 | 8 | 28 |
|---|---|---|---|---|---|
| 배율(실행 1) | 1.00 | 1.93 | 3.48 | 4.75 | 5.08 |
| 배율(실행 2) | 1.00 | 1.78 | 3.00 | 3.59 | 3.28 |

8스레드를 넘으면 확장이 멈춥니다. 두 실행 사이에 편차도 큽니다. 원인은 분석하지 않았습니다. 병렬 LBS는 28슬롯에서 scalar 대비 10.0배였습니다.

## 12. 압축률 · 품질

| 데이터 | 압축률 | 최대 포즈 오차 | 위치 / 회전 오차 |
|---|---|---|---|
| 벤치마크(64 뼈, 모든 채널이 움직임) | 1.92 | 목표 1 mm 이하 충족 | — |
| 예제 17(60 Hz, rest 채널 포함) | 4.44 | 0.353 mm | 0.064 mm / 0.00018 rad |

압축 샘플링은 비압축보다 약 2.8배 느립니다. 실제 모션 캡처 데이터로는 **측정하지 않았습니다.**

## 13. 소스 코드 크기(줄 수, 주석 포함)

| 구분 | 파일 | 줄 수 |
|---|---|---|
| 공개 헤더 | 51 | 6,330 |
| 구현 `src/` | 38 | 13,290 |
| 시험(단위 + 퍼즈) | 23 | 3,787 |
| 예제 | 23 | 1,431 |
| 벤치마크 | 1 | 959 |
| 통합 어댑터(시험 포함) | 12 | 1,166 |

## 14. 바이너리 패키지 크기(Windows x64 MSVC)

- **`Kinetoryta-0.1.0-windows-x64-msvc.zip`:** 27,290,405 B(26.0 MiB)
  - SHA-256 `5c101e4801710f2cdc024df9003baaed38db7f71d0a425a34fdfea00d7fed3fa` — Sandbox `kinetoryta.lock.json`이 고정한 아카이브입니다.
  - 다시 패키징하면 바뀝니다(바뀌면 Sandbox 잠금 파일도 함께 올려야 합니다).
- **압축을 푼 내용:**
  - include 0.27 MB
  - lib 78.5 MB(Debug · Release 정적 라이브러리 + PDB)
  - bin 21.0 MB
  - deps/Axiontela 33.8 MB
- **C ABI DLL:** `kinetoryta_c.dll` Release 626 KB / Debug 3,410 KB
- **Release 정적 라이브러리:** Skeletal 5.8 MB, Graph 4.1 MB, Core 0.9 MB 등. 대부분 디버그 정보와 COMDAT이며, 최종 실행 파일에 링크되는 크기는 훨씬 작습니다.

## 15. 런타임 메모리 사용량

- **Player(64 뼈):** 4,664 B, 포즈 2,560 B
- **클립 키:** 79 KB이며, 캐릭터끼리 공유하므로 캐릭터 수와 무관합니다.
- **할당:** 정상 재생 중 힙 할당은 0입니다. 교차 페이드를 할 때만 첫 바인딩을 만들면서 할당합니다.
- **벤치마크 프로세스 최대 작업 집합:** 205.9 MiB(10,000 캐릭터 + 100,000 Tween 포함)

## 16. Sandbox에서 제거 가능한 중복 코드

[MIGRATION.md](MIGRATION.md)를 보세요.

- **Sandbox `apps/client/presentation/Animation.cpp`:** 프레임 · 끝 · 전이 · 칸 UV 계산을 지우고 Kinetoryta 패키지로 바꿨습니다(Sandbox 브랜치 `feature/kinetoryta-integration`, ADR-0298 — [MIGRATION.md](MIGRATION.md) 5장). JSON 로더와 개체 상태는 남았습니다.
- **GraphicsUI `animation.cpp`:** 49줄 — 아직 시작하지 않았습니다.

## 17. SDK별 통합 방법

| SDK | 방법 | 상태 |
|---|---|---|
| Genesyra | GCSS → `TransitionSpec`/`KeyframeAnimationSpec`, `PropertyAnimator.changes()` → 위젯, `LifetimeOwner` | 계약만 있음([README](../integrations/genesyra/README.md)) |
| Graphics SDK | 팔레트 · `writeGpuPalette` · `packInfluencesForGpu` · 모프 버퍼 → GPU 버퍼 · 셰이더 | 계약만 있음([README](../integrations/graphics/README.md)) |
| Cytoryta | `registerAnimationSystems(scheduler)` + `addAnimatedCharacter` | ✅ 시험 통과 |
| Dynamoryta | `buildRagdoll` · `poseToBodies` · `bodiesToPose` · `PhysicsBlendController` | 🟡 시뮬레이션 API를 기다리는 중 |
| Thesoryta | `registerKinetorytaLoaders(manager)` + `registerAnimationAsset` | ✅ 시험 통과 |
| Serivexa | `toRecord`/`fromRecord` + binary/JSON | ✅ 시험 통과 |
| Nova | C ABI `kinetoryta.h`를 Nova FFI로 연결 | 요구사항만 기록([README](../integrations/nova/README.md)) |

## 18. 알려진 제한 사항

1. Windows x64 외의 플랫폼에서는 아무것도 실행하지 않았습니다(CI 미실행, NEON 미컴파일).
2. SSE2 float lerp가 스칼라보다 느리고, AVX2 Mat4가 SSE2보다 느립니다.
3. 멀티스레드 확장이 8스레드 근처에서 멈추고, 실행마다 편차가 큽니다.
4. 압축률이 기초 수준이고(1.9~4.4배), 압축 시간과 할당이 많습니다.
5. 교차 페이드를 처음 할 때 바인딩을 만드느라 할당합니다.
6. C ABI의 `compressed_clip_sample`은 호출할 때마다 바인딩을 다시 만듭니다.
7. 리타깃 자동 사상은 이름 관례가 다르면 틀릴 수 있어 수동 보정이 필요합니다(예제 13).
8. 상태 머신 전환을 중단하면 두 상태만 섞기 때문에 작은 튐이 생길 수 있습니다.
9. 플랫폼 간 부동소수점 결과가 같다고 보장하지 않습니다([DETERMINISM.md](DETERMINISM.md)).
10. 통합 어댑터는 바이너리 패키지에 포함되지 않습니다(소스 빌드에서만 생성).
11. 임포터가 없어서 외부 데이터는 `.knta`로 변환해 둔 경우나 코드로 만든 경우만 쓸 수 있습니다.

## 19. 향후 개발 계획

[ROADMAP.md](../ROADMAP.md)의 우선순위는 다음과 같습니다.

1. 저장소를 공개하고 CI를 처음 실행해 다른 플랫폼의 문제를 고칩니다.
2. glTF/BVH 임포터
3. SIMD와 확장성 문제를 분석하고 개선합니다.
4. C ABI를 확장하고 Graphics · Genesyra · Nova 어댑터를 만듭니다.
5. 1.0 API를 동결합니다.
