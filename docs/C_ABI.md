# C ABI(FFI 모듈)

- **헤더:** [include/kinetoryta/ffi/kinetoryta.h](../include/kinetoryta/ffi/kinetoryta.h)(C99)
- **라이브러리:** `kinetoryta_c`(공유 라이브러리. Windows는 `kinetoryta_c.dll`, Debug는 `kinetoryta_cd.dll`)
- **CMake 타깃:** `Kinetoryta::FFI`
- **검증:** C 예제(`examples/21_c_abi.c`), 패키지 소비자 `consumer_c`, `tests/test_ffi_cpp.cpp`

## 1. 규칙

| 항목 | 규칙 |
|---|---|
| 핸들 | 불투명 포인터입니다. 만든 함수와 짝인 `*_destroy`로만 해제하고, `NULL`을 destroy하면 아무 일도 없습니다. |
| 반환 | `kinetoryta_result`를 돌려줍니다. 단순 조회 함수(`*_count`, `*_duration` 등)는 값을 직접 돌려줍니다. 실패하면 출력 인수는 바뀌지 않습니다. |
| 오류 메시지 | `kinetoryta_last_error()`는 호출 스레드별로 저장된 마지막 오류를 돌려줍니다. 다음 호출 전까지 유효합니다. |
| 예외 | C++ 예외는 경계를 넘지 않습니다. 모두 잡아 `OUT_OF_MEMORY` 또는 `INTERNAL`로 바꿉니다. |
| 구조체 버전 | 입력 구조체의 첫 칸은 `struct_size`입니다. 라이브러리는 자신이 아는 크기까지만 읽고, 나머지는 기본값으로 둡니다. 예전의 더 작은 구조체도 받습니다. |
| 문자열 | UTF-8이며 NUL로 끝납니다. 라이브러리가 돌려준 문자열은 그 핸들이 살아 있는 동안만 유효합니다. |
| 버퍼 | `(buffer, capacity, *written)` 형식입니다. `buffer = NULL`이면 필요한 크기만 알려 주고, 공간이 부족하면 `BUFFER_TOO_SMALL`을 돌려줍니다. |
| STL | 노출하지 않습니다. 모든 데이터는 POD 구조체, 포인터, 길이로 주고받습니다. |
| 버전 | `KINETORYTA_C_ABI_VERSION`(헤더)과 `kinetoryta_abi_version()`(라이브러리)의 MAJOR가 같아야 합니다. 0.x 동안은 MINOR도 같아야 하며, `kinetoryta_check_abi`로 확인합니다. |
| 좌표 | 오른손 좌표계, +Y 위, −Z 앞. 쿼터니언은 `(x, y, z, w)`, 행렬은 열 우선 `float[16]`입니다. |

## 2. 오류 코드

`OK 0`, `INVALID_ARGUMENT 1`, `OUT_OF_RANGE 2`, `NOT_FOUND 3`, `VALIDATION_FAILED 4`, `PARSE 5`, `VERSION_MISMATCH 6`, `UNSUPPORTED 7`, `IO 8`, `BUFFER_TOO_SMALL 9`, `OUT_OF_MEMORY 10`, `INTERNAL 11`. 각 코드의 설명 문자열은 `kinetoryta_result_string`으로 얻습니다.

## 3. 함수 목록(0.1)

| 영역 | 함수 |
|---|---|
| 버전 · 공통 | `abi_version` `version_string` `check_abi` `result_string` `last_error` `name_hash` `simd_path` `context_create/destroy` |
| 골격 | `skeleton_builder_create/destroy/add_bone/build` `skeleton_destroy/bone_count/find_bone/bone_parent/bone_name` |
| 클립 | `clip_builder_create/destroy/set_duration/set_looping/add_translation_key/add_rotation_key/add_scale_key/add_event/build` `clip_destroy/duration/name` `clip_compress` `compressed_clip_destroy/sample` |
| 포즈 | `pose_create/destroy/reset/bone_count/get_local/set_local/evaluate/skinning_matrices` |
| 플레이어 | `player_create/destroy/play/cross_fade/stop/pause/resume/seek/set_speed/update/evaluate/state/time/normalized_time/event_count/get_event/root_motion` |
| 트윈 | `tween_create/destroy/update/value/pause/resume/restart/seek` `ease` |
| IK | `ik_solve_two_bone` `ik_solve`(CCD · FABRIK · Jacobian) |
| 문서(.knta) | `document_create/read/load/destroy/add_skeleton/add_clip/add_compressed_clip/write/save/*_count/get_*` |
| 그래프 | `graph_create`(문서의 GraphDef로 생성) `graph_destroy/set_float/set_int/set_bool/set_trigger/set_vector/update/evaluate/event_count/get_event` |

모든 이름 앞에 `kinetoryta_`가 붙습니다. `kinetoryta_context`는 0.1에서 이름 해시 테이블과 향후 할당자 설정을 담는 자리입니다. 현재 대부분의 함수는 컨텍스트 없이 동작합니다.

## 4. 수명

`player`와 `graph`는 자신이 쓰는 clip과 skeleton에 대한 참조를 따로 가집니다(`shared_ptr`). 그래서 clip 핸들을 먼저 해제해도 안전합니다.

## 5. 스레드

- skeleton, clip, compressed clip, document는 만든 뒤 바뀌지 않으므로 여러 스레드에서 동시에 읽어도 됩니다.
- player, pose, tween, graph는 한 번에 한 스레드만 쓸 수 있습니다. 서로 다른 핸들은 병렬로 써도 됩니다.
- 핸들 해제가 그 핸들을 쓰는 다른 호출과 겹치면 안 됩니다.

## 6. 알려진 제한(0.1)

- 함수 자원(procedural 노드, custom 노드, retargeter)이 필요한 그래프는 C ABI로 만들 수 없습니다(`UNSUPPORTED`).
- `compressed_clip_sample`은 호출할 때마다 바인딩을 다시 만듭니다. 대량 샘플링에는 C++ API를 쓰세요(0.12에서 개선 예정).
- 타임라인, 상태 머신 단독 사용, 리타깃, 모프, 스프라이트는 아직 C ABI가 없습니다. ROADMAP 0.12를 보세요.

## 7. 언어별 연동

| 언어 | 방법 | 상태 |
|---|---|---|
| C | 헤더를 직접 포함 | **검증됨**(Windows x64, MSVC) |
| C# | `DllImport`/`LibraryImport` + `IntPtr` 핸들 + `SafeHandle` 래퍼 | 설계만, **미검증** |
| Rust | `bindgen`으로 생성 + `Drop` 래퍼 | 설계만, **미검증** |
| Python | `ctypes`/`cffi` | 설계만, **미검증** |
| Lua | LuaJIT FFI(`ffi.cdef`) 또는 C 모듈 | 설계만, **미검증** |
| TypeScript | Node-API 애드온 또는 `ffi-napi`/Deno FFI | 설계만, **미검증** |
| Nova | Nova FFI. [integrations/nova/README.md](../integrations/nova/README.md)를 보세요. | Nova 저장소가 로컬에 없어 FFI 지원 범위를 확인하지 못했습니다. 요구사항만 기록했습니다. |
