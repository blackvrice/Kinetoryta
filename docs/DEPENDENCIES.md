# 의존성

## 필수

| 의존성 | 버전 | 용도 | 확인 방법 |
|---|---|---|---|
| **Axiontela** | 0.1.0(EXACT, `axiontela.lock.json`) | Base(`Result`/`Error`/`makeError`, 기본 정수 타입), Math(`Vec2/3/4`, `Quat`, `Mat4`), Task(`JobSystem`) | 설치 패키지의 실제 헤더를 확인함(`cmake/AxiontelaDependency.cmake`) |
| C++ 표준 라이브러리 | C++23(`std::expected`) | | |
| Threads | 플랫폼 | JobSystem | |

Axiontela에 **없어서** Kinetoryta에서 직접 구현한 것:

- 애니메이션용 수학 연산: slerp, squad, 오일러 분해, TRS 분해, 이중 쿼터니언, 좌표계 변환
- 런타임 SIMD 경로 선택(CPUID)
- 고정 틱
- 이름 해시(`NameId`, FNV-1a)
- CRC-32

모두 자유 함수로 분리해 두었으므로 나중에 공용 Math SDK로 옮길 수 있습니다.

Axiontela에 **있어서** 재사용한 것: `Result` 계열, 기본 수학 타입, `JobSystem`(`JobSystemExecutor`)

## 선택(통합 어댑터)

Serivexa 0.1.0, Thesoryta 0.1.0, Cytoryta 0.1.0, Dynamoryta 0.1.0은 [INTEGRATION.md](INTEGRATION.md)를 보세요.

## 개발용(패키지에 포함되지 않음)

| 도구 | 용도 | 비고 |
|---|---|---|
| doctest | 단위 시험 | `tests/third_party`에 단일 헤더로 포함(MIT) |
| libFuzzer | 퍼즈 시험 | 컴파일러 내장(MSVC `/fsanitize=fuzzer`, clang) |

## 외부 형식 가져오기(Importer)

| 형식 | 상태 | 판단 |
|---|---|---|
| Native `.knta` | **구현됨** | [FORMAT.md](FORMAT.md) |
| glTF 2.0 / GLB | 미구현(0.10 계획) | 사양이 공개되어 있고 의존성 없이 구현 가능. JSON 파서는 Serivexa JSON 또는 최소 파서를 쓸 예정 |
| BVH | 미구현(0.10 계획) | 단순한 텍스트 형식이라 직접 구현 가능 |
| COLLADA | 미구현(우선순위 낮음) | XML 파서가 필요함 |
| FBX | **보류** | 공식 FBX SDK는 Autodesk 라이선스(재배포 제한, 바이너리 전용)라 핵심 패키지에 넣을 수 없음. 오픈소스 대안(ufbx, MIT)을 별도 선택 모듈로 쓰는 방안을 검토 중이며 결정하지 않음 |

Thesoryta에 이미 있는 파일 로딩, VFS, 캐시는 다시 구현하지 않았습니다. 대신 Thesoryta 로더 어댑터를 제공합니다.
