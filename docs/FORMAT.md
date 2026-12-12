# Kinetoryta 네이티브 형식(.knta) 1.0

- **구현:** `serialization/Document.hpp`(`writeDocument` / `readDocument` / `saveDocument` / `loadDocument`)
- **버전:** 형식 버전(`kFormatVersionMajor.Minor = 1.0`)과 SDK ABI 버전은 따로 관리합니다.

## 1. 배치

```text
+--------------------+ 0
| Header (64 B)      |
+--------------------+ 64
| Chunk table        |  32 B × chunkCount
+--------------------+  (8 바이트 정렬)
| Chunk 0 payload    |
| Chunk 1 payload    |
| ...                |
+--------------------+ fileSize
```

모든 정수와 실수는 **리틀 엔디언**입니다. 기계의 바이트 순서와 상관없이 바이트 단위로 씁니다.

### Header(64 B)

| 오프셋 | 크기 | 필드 |
|---|---|---|
| 0 | 4 | 매직 `"KNTA"` |
| 4 | 2+2 | 형식 버전 major · minor |
| 8 | 4 | 엔디언 표식 `0x01020304` |
| 12 | 4 | 머리 크기(64) |
| 16 | 4 | 청크 수 |
| 20 | 4 | 플래그(0) |
| 24 | 8 | 파일 크기 |
| 32 | 4 | 쓴 SDK 버전(`major<<16 \| minor<<8 \| patch`) |
| 36 | 4 | C++ ABI 세대(`major<<8 \| minor`, 정보용) |
| 40 | 4 | 청크 표 CRC-32 |
| 44 | 16 | 예약(0) |
| 60 | 4 | 머리 CRC-32(0..59) |

### 청크 표 항목(32 B)

종류(FourCC, +0) · 청크 버전(u16, +4) · 압축 정보(u16, +6, 0 = 없음) · 오프셋(u64, +8) · 크기(u64, +16) · CRC-32(+24) · 원소 수(u32, +28, 1.0에서는 청크당 객체 하나라 항상 1)

## 2. 청크

| FourCC | 내용 |
|---|---|
| `META` | 문서 메타데이터(문자열 쌍) |
| `SKEL` | 골격: 뼈 이름 · 부모 · rest · bind · 소켓 · 메타데이터 |
| `CLIP` | 클립: 채널별 키 · f32 채널 · 이벤트 · 마커 · 루트 모션 · 반복 · 메타데이터 |
| `CCLP` | 압축 클립: 채널 분류, 양자화 범위, 비트열, 키 프레임 번호(**델타 인코딩 + varint**), 셸 클립 |
| `SMDF` | 상태 머신 정의(중첩) |
| `GRPH` | 그래프 정의(노드 · 속성 · 매개변수 · 자원 번호) |
| `TMLN` | 타임라인 정의(트랙 · 그룹 · 마커 · 중첩) |
| `RMAP` | 리타깃 사상(이름 쌍 · 회전 보정 · 이동 모드) |
| `CURV` | 이름 있는 f32 곡선 |

## 3. 호환성

- **형식 major가 다를 때:** `VersionMismatch` 오류를 냅니다.
- **minor가 더 클 때:** 아는 청크만 읽고, 모르는 청크는 건너뛰며 `ReadReport::warnings`에 경고를 남깁니다.
- **청크 버전이 지원 범위보다 클 때:** `Unsupported` 오류를 냅니다.
- 압축 정보 칸은 청크가 어떻게 부호화되었는지 나타냅니다. 1.0에서는 `CCLP`만 애니메이션 압축 값이고 나머지는 0(없음)입니다. 그 밖의 값(예: 앞으로 넣을 LZ4 같은 일반 압축)은 `Unsupported`입니다.

## 4. 신뢰할 수 없는 입력 검증

`ReadLimits`의 기본값은 파일 2 GiB, 문자열 1 MiB, 배열 원소 2²⁶개, 중첩 16단계입니다.

1. 머리를 검사합니다: 매직, 엔디언, 버전, 파일 크기 일치, 머리 CRC.
2. 청크 표를 검사합니다: CRC, 각 청크가 데이터 영역(파일 범위) 안에 있는지. 청크끼리 겹치는지는 검사하지 않습니다. 겹쳐도 각 청크는 독립적으로 해독되고 검증되기 때문입니다.
3. 청크 CRC를 확인합니다(`verifyCrc`). 다만 CRC 칸이 0이면 `WriteOptions::includeCrc = false`로 쓴 파일로 보고 검사를 건너뜁니다.
4. 읽을 때 원소 수 · 문자열 길이 · 열거값 · 유한 실수 · 참조 번호를 하나하나 검사합니다. 넘치면 즉시 실패합니다(`ByteReader`는 넘침을 감지하는 즉시 이후 읽기를 모두 0으로 만들고 오류를 남깁니다).
5. 객체로 만들 때 각 빌더(`SkeletonBuilder`, `ClipBuilder`, `CompressedClip::fromData`)의 검증을 한 번 더 거칩니다.
6. 실패하면 오류만 돌려줍니다. 부분 결과는 없습니다.

검증 방법은 두 가지입니다.

- `tests/test_serialization.cpp`: 잘린 파일, 비트 반전, 크기 조작, 잘못된 버전을 결정적으로 시험합니다.
- `tests/fuzz/fuzz_document.cpp`(libFuzzer + ASan): Windows x64에서 60초 동안 879,950회 실행했고 충돌은 0건이었습니다(2026-12-11). CI에서는 Linux clang으로 120초 동안 돌리도록 구성했지만, 아직 실행하지는 않았습니다.

## 5. 저장하지 않는 것

- 그래프 자원 중 함수(procedural · custom 노드)와 리타기터는 저장할 수 없습니다. 개수만 저장하고, 읽을 때 `nullptr` 칸으로 만듭니다. 응용이 채운 뒤 `compileGraph`를 부르세요.
- 제약 스택은 정의만 저장합니다. 읽을 때 문서의 첫 번째 골격으로 compile합니다.

## 6. Serivexa · Thesoryta와의 관계

- `.knta`는 Kinetoryta가 자체 구현한 형식이라 외부 의존성이 없습니다.
- Serivexa 어댑터는 `.knta` 바이트를 `AnimationAssetRecord`(이름 · SDK 버전 · 형식 버전 · 메타데이터 · `ByteBuffer`)로 감싸 Serivexa binary 또는 JSON(base64)으로 저장합니다.
- Thesoryta 로더는 VFS에서 `.knta`를 읽어 문서 · 클립 · 골격 자산으로 캐시합니다. [INTEGRATION.md](INTEGRATION.md)를 보세요.
