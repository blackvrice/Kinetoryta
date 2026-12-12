# 기존 애니메이션 코드 → Kinetoryta 이전 계획

> **Sandbox 스프라이트 애니메이션은 이전했습니다**(사용자 요청, Sandbox 브랜치 `feature/kinetoryta-integration` — 5장). GraphicsUI는 아직 계획입니다. 다른 저장소의 기본 브랜치는 건드리지 않았습니다.

## 1. 조사 결과

| 저장소 | 위치(조사 시점) | 규모 | 기능 |
|---|---|---|---|
| Sandbox(a7f99b9) | `apps/client/presentation/Animation.hpp/.cpp` | 108 + 308줄 | 2D 스프라이트 시트 클립(material · grid · frames · fps · loop), 상태 머신(`AnimCondition` Always/Moving/Still/End, `"*"` Any 상태), `AnimationLibrary`(animations.json, 팩 순서대로 덮어씀), 렌더 틱(30 TPS) 기준 `stepAnimation`, `flipWithVelocity` |
| Sandbox | `apps/client/presentation/SpriteExtraction.hpp/.cpp` | 141 + 351줄 | 개체 → 그릴 스프라이트 추출(렌더링 쪽). **이전 대상이 아님**(Kinetoryta 범위 밖) |
| GraphicsUI | `include/graphics-ui/core/animation.hpp`, `src/core/animation.cpp` | 41 + 49줄 | `VisualAnimation`: VisualState 전이(linear/smoothstep), 마지막 샘플 값에서 재지정 |
| GraphicsSDK | — | — | 자체 애니메이션 코드 없음 |
| Genesyra · Nova | 로컬에 없음 | — | 조사하지 못함 |

## 2. 대응표

| 기존 | Kinetoryta |
|---|---|
| `sbx::client::AnimationClip`(grid · frames · fps · loop) | `SpriteSheet::grid` + `SpriteClip`(프레임 길이 = 1/fps) |
| `AnimCondition` Always/Moving/Still/End | `SpriteCondition` 같은 이름 + `Trigger` |
| `AnimTransition{from = -1}`("*") | `SpriteTransition{from = kInvalidIndex}` |
| 상태 정의 순서대로 첫 번째로 맞는 전이 | `SpriteController::update`: 정의 순서, 첫 번째로 맞는 전이(한 갱신에 최대 4번) |
| `kAnimMovingSpeed = 0.05` | `setMovingThreshold(0.05f)` |
| `flipWithVelocity` | `SpriteAnimator`의 속도 기반 뒤집기 |
| 렌더 틱 30 TPS 결정론 | `FixedTicker(1/30.)` + 틱 단위 `update` |
| `ctx.playAnimation`(전이 없이 처음부터) | `SpriteController::start(state)` |
| `AnimationLibrary`(json) | Sandbox에 남김. JSON 스키마는 Sandbox 고유 데이터이므로, 로더가 결과를 Kinetoryta 객체로 만들도록 바꿈 |
| GraphicsUI `VisualAnimation` + `AnimationEasing` | `PropertyAnimator` Transition 또는 `Tween<T>`. smoothstep은 `Easing::Smoothstep`으로 그대로 대응 |

## 3. 제거 가능한 중복 코드(동등성 확인 후)

- **Sandbox `Animation.cpp`:** 클립 진행, 프레임 계산, 상태 전이 부분(대략 200줄로 추정). JSON 로드와 개체 연결 코드는 남습니다.
- **GraphicsUI `animation.cpp`:** 49줄 전부(인터페이스를 유지하는 래퍼로 교체).

## 4. 이전 절차(일반)

1. Kinetoryta 바이너리 패키지를 의존성 잠금 파일에 추가합니다(`lib/cmake/Kinetoryta/consumer/KinetorytaDependency.cmake` 사본 + `<프로젝트>.lock.json`).
2. 기존 구현의 결과와 Kinetoryta 결과가 같은지 시험으로 확인합니다.
3. 기존 계산 코드를 지우고, 데이터 형식 · 로더는 그 프로젝트에 남깁니다.

## 5. Sandbox 이전(완료 — 브랜치)

- **브랜치:** Sandbox `feature/kinetoryta-integration`(origin/master f9118d6에서 시작). Sandbox ADR-0298.
- **방식:** 상태 있는 `SpriteAnimator`/`SpriteController` 대신 **상태 없는 경로**를 썼습니다. Sandbox는 렌더 틱 절대 시간으로 어느 클라이언트에서나 같은 프레임을 내야 하기 때문입니다. 이를 위해 Kinetoryta에 `SpriteClip::fromRegions` · `sampleAtTick` · `selectSpriteTransition`을 추가했습니다([2D.md](2D.md)).
- **지운 것:** `clipFrameAt` · `clipEnded` · `AnimCondition` · `AnimTransition` · `stepAnimation`의 전이 고르기 · 격자 칸 → UV 식.
- **남긴 것:** animations.json 해석과 오류 문구, 팩 덮어쓰기, 클립 이름 풀기, 개체 상태(상태 · 시작 틱 · 뒤집기), 속도로 좌우 뒤집기.
- **연결:** `kinetoryta.lock.json`(Windows x64 패키지만, Axiontela 항목은 Sandbox `axiontela.lock.json`과 같아야 함), `Kinetoryta::Sprite`를 GenesyraClientRuntime에 PUBLIC으로 링크, `<kinetoryta/…>`는 `presentation/Animation`에서만 include.
- **남은 조건:** 잠금 파일의 URL(GitHub Release v0.1.0)이 아직 없습니다. 릴리스를 올리기 전까지는 패키지 캐시에 같은 zip을 두거나 SOURCE 모드로 구성해야 합니다.
