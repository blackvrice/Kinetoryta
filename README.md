# Kinetoryta

Kinetoryta는 특정 게임 엔진, 렌더러, GUI 프레임워크에 묶이지 않는 C++23 애니메이션 SDK입니다.
2D·3D 애니메이션과 GUI·속성 애니메이션을 하나의 CPU 기반 headless 라이브러리로 제공합니다.

- 속성·GUI: Tween, Curve, Timeline
- 골격: Skeletal·Skinning·Morph, Blend·State Machine·Graph
- 운동학: FK·IK·Constraint, Retargeting·Root Motion·Procedural
- 데이터·연동: Compression, 네이티브 바이너리 형식(`.knta`), 안정 C ABI

- 버전 0.1.0. API·ABI는 0.x 동안 마이너 버전마다 바뀔 수 있습니다. 자세한 내용은 [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md)를 보세요.
- 이름공간 `kinetoryta`(inline ABI 태그 `abi_v0_1`)
- C ABI 접두사 `kinetoryta_`
- CMake 타깃 `Kinetoryta::Kinetoryta`
- 필수 의존성: [Axiontela](https://github.com/blackvrice/Axiontela) 0.1.0(Base·Math·Task), 스레드. 그 밖의 외부 라이브러리는 쓰지 않습니다(시험 전용 doctest만 포함).
- 라이선스: MIT

> **검증 범위.** 실제로 빌드하고 시험한 환경은 **Windows 11 x64 / MSVC 19.44** 하나뿐입니다.
> Linux, macOS, ARM64 프리셋과 GitHub Actions 작업은 작성만 했고 아직 실행하지 않았습니다.
> 플랫폼별 상태는 [ROADMAP.md](ROADMAP.md)와 [docs/REPORT.md](docs/REPORT.md)에 있습니다.

## 모듈

| CMake 타깃 | 내용 | 의존 |
|---|---|---|
| `Kinetoryta::Core` | math · time · curve · event · diagnostics · 실행기(Job System) · SIMD 선택 · 수명 토큰 | Axiontela |
| `Kinetoryta::Tween` | Tween · TweenGroup(Sequence/Parallel) · Spring · GUI Transition/Keyframe (`PropertyAnimator`) | Core |
| `Kinetoryta::Timeline` | 편집용 Timeline ↔ 컴파일된 런타임 · 트랙 · 마커 · 중첩 · 솔로/뮤트 | Core |
| `Kinetoryta::Sprite` | 스프라이트 시트 · 프레임 애니메이션 · 방향 · 뒤집기 | Core |
| `Kinetoryta::Skeletal` | Skeleton · Pose · Clip · Player · Blend · Blend Space · Skinning(LBS/DQS) · Morph · Root Motion · Retargeting · Recording · LOD · Batch · 2D 골격 | Core |
| `Kinetoryta::Kinematics` | FK · Two-Bone · CCD · FABRIK · Jacobian(DLS) IK · Constraint · Procedural | Skeletal |
| `Kinetoryta::Graph` | State Machine · Animation Graph(편집 정의 → 컴파일 → 인스턴스) | Skeletal, Kinematics |
| `Kinetoryta::Compression` | 클립 압축(상수 트랙 · 키 감소 · 양자화 · 가변 비트) · 오차 측정 | Skeletal |
| `Kinetoryta::Serialization` | `.knta` 네이티브 바이너리 형식(청크 · CRC · 버전 · 검증) | Skeletal, Compression, Graph, Timeline |
| `Kinetoryta::FFI` | C ABI — 공유 라이브러리 `kinetoryta_c` | 위 전부(PRIVATE) |

모듈 그래프는 [cmake/KinetorytaModules.cmake](cmake/KinetorytaModules.cmake) 한 곳에서만 정의합니다.
[tools/check_module_deps.cmake](tools/check_module_deps.cmake)는 소스의 `#include`가 이 표를 벗어나거나 순환을 만들지 않는지 검사하며, ctest에서는 `ModuleDependencies`로 실행됩니다.
선택적 SDK 연동(Serivexa · Thesoryta · Cytoryta · Dynamoryta)은 [integrations/](integrations/)에 따로 있습니다. 핵심 라이브러리는 이 연동 코드를 포함하지 않습니다.

## 빠른 사용

```cpp
#include <kinetoryta/tween/Tween.hpp>
using namespace kinetoryta;

float opacity = 0.f;
Tween<f32> tween;
tween.from(0.f).to(1.f).duration(0.25f).ease(Easing::CubicOut).onUpdate([&](f32 v) { opacity = v; });
tween.play();
tween.update(dt); // 매 프레임
```

```cpp
#include <kinetoryta/player/AnimationPlayer.hpp>

AnimationPlayer player(skeleton);   // shared_ptr<const Skeleton> — 여러 캐릭터가 공유
player.play(walk);                  // shared_ptr<const AnimationClip> — 불변, 복사 없음
player.crossFade(run, 0.3f);
player.update(dt, &events);         // 이벤트 · 루트 모션
player.evaluate(pose);              // 로컬 포즈
computeModelMatrices(*skeleton, pose, model);
computeSkinningPalette(*skeleton, model, palette);  // GPU 업로드는 렌더러 몫
```

```c
#include <kinetoryta/ffi/kinetoryta.h>
kinetoryta_tween_desc d = {0};
d.struct_size = sizeof d; d.components = 1; d.to[0] = 1.f; d.duration = 0.25f;
kinetoryta_tween* t; kinetoryta_tween_create(&d, &t);
kinetoryta_tween_update(t, dt, NULL);
kinetoryta_tween_destroy(t);
```

## 빌드

CMake 3.28 이상이 필요합니다. 컴파일러는 MSVC 19.40+ · GCC 14+ · Clang 18+ 중 하나이며, 이 가운데 실제로 확인한 것은 MSVC 19.44뿐입니다.

```powershell
.\build.cmd --preset windows-msvc
```

```powershell
.\build.cmd --build --preset windows-msvc-debug
```

```powershell
.\build.cmd ctest --preset windows-msvc-debug
```

`build.cmd`는 MSVC 개발자 환경(vcvars64)을 연 뒤 cmake·ctest를 실행합니다. Linux와 macOS에서는 `cmake --preset linux-gcc` · `macos-clang`을 쓰면 됩니다(미검증).

| 옵션 | 기본 | 뜻 |
|---|---|---|
| `KINETORYTA_MODULE_<Name>` | ON | 모듈을 켜거나 끕니다. 필요한 의존 모듈은 자동으로 켜집니다. |
| `BUILD_SHARED_LIBS` | OFF | C++ 모듈을 공유 라이브러리로 만듭니다. C ABI는 `KINETORYTA_FFI_SHARED`가 따로 정합니다(기본 ON). |
| `KINETORYTA_ENABLE_SIMD` | ON | SSE2 · AVX2 · NEON 커널을 넣습니다. 실행 중에 CPU를 확인해 고르고, 스칼라 경로는 항상 포함됩니다. |
| `KINETORYTA_ENABLE_SANITIZERS` / `_TSAN` | OFF | ASan(+UBSan) / TSan |
| `KINETORYTA_BUILD_FUZZERS` | OFF | libFuzzer 대상(`.knta` 읽기) |
| `KINETORYTA_AXIONTELA_MODE` | PACKAGE | `PACKAGE`: 잠금 파일 + SHA-256 · `SYSTEM` · `SOURCE` |
| `KINETORYTA_INSTALL` | ON | 설치 규칙과 CMake 패키지 |

## 바이너리 패키지로 쓰기

```cmake
find_package(Kinetoryta 0.1 CONFIG REQUIRED)          # 또는 COMPONENTS Tween Skeletal
target_link_libraries(app PRIVATE Kinetoryta::Kinetoryta)   # 또는 Kinetoryta::<Module> · Kinetoryta::FFI
```

패키지(`tools/package.cmake`)에는 다음이 들어 있습니다.
- Debug·Release 라이브러리
- 헤더
- CMake 설정
- `kinetoryta_c` DLL·SO
- LICENSE와 `dependencies.json`(의존성 목록)
- 파일별 SHA-256
- `deps/Axiontela`(같은 버전의 Axiontela 사본)

따라서 Kinetoryta 소스 없이 패키지만으로 빌드할 수 있습니다. [examples/22_package_consumer](examples/22_package_consumer)와 `tools/test_consumer.cmake`로 이를 확인했습니다.

## 문서

| 문서 | 내용 |
|---|---|
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | 설계 · 모듈 · 데이터 흐름 · 수학 규약(좌표계 · 행렬 · 단위) |
| [docs/TIME_AND_EVENTS.md](docs/TIME_AND_EVENTS.md) | 시간 · 고정 틱 · 이벤트 정책(반복 · 역재생 · 교차 페이드 · seek · LOD) |
| [docs/SKELETAL.md](docs/SKELETAL.md) | 골격 · 포즈 · 블렌드 · 스키닝(DQS 제약) · IK · 리타깃 |
| [docs/2D.md](docs/2D.md) | 스프라이트 · 2D 골격 · 2D IK · 메시 변형 |
| [docs/FORMAT.md](docs/FORMAT.md) | `.knta` 바이너리 형식 명세 |
| [docs/C_ABI.md](docs/C_ABI.md) | C ABI 규칙(핸들 · 소유권 · 오류 · 스레드) · 언어 바인딩 · Nova |
| [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md) | 버전 · ABI · 형식 버전 · 플랫폼 · 런타임 |
| [docs/DETERMINISM.md](docs/DETERMINISM.md) | 재현성의 범위와 한계 |
| [docs/INTEGRATION.md](docs/INTEGRATION.md) | SDK 연동(Genesyra · Graphics SDK · Cytoryta · Dynamoryta · Thesoryta · Serivexa · Nova) |
| [docs/MIGRATION.md](docs/MIGRATION.md) | Sandbox · GraphicsUI의 기존 애니메이션 코드 이전 계획 |
| [docs/BENCHMARKS.md](docs/BENCHMARKS.md) | 벤치마크 방법과 실측값 |
| [docs/COMPARISON.md](docs/COMPARISON.md) | 기존 라이브러리와 비교(공개 자료 기준) |
| [docs/REPORT.md](docs/REPORT.md) | 최종 결과 보고서 |
| [ROADMAP.md](ROADMAP.md) · [CHANGELOG.md](CHANGELOG.md) | 버전별 목표와 완료 기준, 변경 이력 |
