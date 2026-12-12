# 플랫폼 · ABI · 패키지 호환성

## 1. 지원 대상과 실제 검증 상태

| 플랫폼 | 컴파일러 | 빌드 구성 | 상태 |
|---|---|---|---|
| Windows 11 x64 | MSVC 19.44 | Debug/Release, static/shared, ASan, libFuzzer | **로컬에서 검증**(2026-12-11) |
| Windows ARM64 | MSVC | CI `windows-11-arm`(Axiontela 소스 빌드) | 구성만 함, **미실행** |
| Linux x64 | GCC 14 / Clang(ASan · UBSan · TSan · fuzz) | CI | 구성만 함, **미실행** |
| Linux ARM64 | GCC | CI `ubuntu-24.04-arm` | 구성만 함, **미실행** |
| macOS ARM64 | Apple Clang | CI `macos-15` | 구성만 함, **미실행** |
| macOS x64 | Apple Clang | CI `macos-13` | 구성만 함, **미실행** |

> GitHub Actions 워크플로(`.github/workflows/ci.yml`)는 작성만 했고, 아직 원격 저장소에 올리거나 실행하지 않았습니다. Linux, macOS, ARM64의 컴파일 여부도 확인하지 않았습니다. NEON 커널은 컴파일조차 해 보지 않았습니다.

## 2. 버전

| 버전 | 위치 | 규칙 |
|---|---|---|
| SDK 버전 | `VERSION`(0.1.0), `Version.hpp`(생성) | SemVer |
| C++ ABI | `inline namespace kinetoryta::abi_v0_1` | 0.x에서는 MINOR가 바뀔 때마다 ABI가 깨질 수 있습니다. 이름공간이 다르므로 섞어 링크하면 링크 오류로 드러납니다. |
| C ABI | `KINETORYTA_C_ABI_VERSION`(0.1) | `kinetoryta_check_abi`로 확인. 1.0부터는 MAJOR가 같으면 호환됩니다. |
| 파일 형식 | `.knta` 1.0 | SDK 버전과 따로 관리합니다([FORMAT.md](FORMAT.md)). |
| CMake 패키지 | `KinetorytaConfigVersion.cmake` | `SameMinorVersion`(0.x 동안). |

## 3. 바이너리 패키지

이름 형식은 `Kinetoryta-<버전>-<os>-<arch>-<compiler>`입니다(예: `Kinetoryta-0.1.0-windows-x64-msvc.zip`).

- **구성:** Debug와 Release(Debug 파일에는 `d` 접미사), 정적 라이브러리, C ABI 공유 라이브러리, 헤더, CMake 설정, PDB, `deps/Axiontela`(동봉), `dependencies.json`, LICENSE, 문서, `checksums.sha256`
- **런타임:** MSVC `/MD`(동적 CRT). 소비자 프로젝트도 `/MD` 계열이어야 합니다.
- **C++ API 사용 조건:** 같은 컴파일러 계열이어야 합니다(MSVC 2022 v14.3x는 서로 호환). 다른 컴파일러에서는 C ABI만 쓰세요.
- **공유 C++ 라이브러리:** `BUILD_SHARED_LIBS=ON` 빌드(windows-msvc-shared 프리셋, 모듈 전체가 DLL)는 시험만 통과했고 패키지 기본값은 아닙니다.
- **검증:** `tools/test_consumer.cmake`(설치 후 빌드)와 압축을 푼 zip을 대상으로 한 consumer 빌드에서 Debug/Release 각각 C++ · C 소비자 2/2가 통과했습니다(Windows x64).

## 4. CMake 타깃

`Kinetoryta::Kinetoryta`(전체), `Kinetoryta::Core`, `::Tween`, `::Timeline`, `::Sprite`, `::Skeletal`, `::Kinematics`, `::Graph`, `::Compression`, `::Serialization`, `::FFI`

```cmake
find_package(Kinetoryta 0.1 CONFIG REQUIRED COMPONENTS Skeletal Graph)
target_link_libraries(App PRIVATE Kinetoryta::Kinetoryta)
```
