# Genesyra 통합 계약 (미구현 · 미검증)

Genesyra 저장소가 이 작업 환경에 없어서 공개 API를 확인하지 못했습니다. 그래서 실행 코드는 넣지 않고, 역할 분담과 데이터 계약만 정리합니다.

| 단계 | 담당 |
|---|---|
| GXML/GCSS의 `transition`, `@keyframes`, `animation-*` 파싱 | Genesyra |
| 파싱 결과를 `kinetoryta::TransitionSpec` / `KeyframeAnimationSpec`으로 변환 | Genesyra 어댑터(예정 위치: `integrations/genesyra/`) |
| 위젯마다 `PropertyAnimator::addTarget(id, widget.lifetime.token())` 호출 | Genesyra |
| `setValue`(스타일 변경, hover, 상태 변경) → `update(dt)` → `changes()` 순서로 값 계산 | Kinetoryta |
| `changes()`로 받은 값을 위젯 속성에 적용하고 레이아웃과 다시 그리기를 예약 | Genesyra |
| 위젯 파괴 처리 | `LifetimeOwner`가 파괴되면 다음 `update`에서 대상이 자동으로 제거됩니다. 콜백이 불리지 않으므로 해제 후 사용(UAF)이 생기지 않습니다. |

**GCSS 속성 → `PropertyId` 대응(제안):** `opacity`, `left`/`top`(Vec2 position), `width`/`height`(Vec2 size), `transform`(Transform 또는 scale/rotate 개별), `background-color`/`color`(Color), `border-width`, `border-color`, `border-radius`(Vec4), `visibility`(bool), `scroll-offset`(Vec2), 레이아웃 rect(Rect).

**이징 대응:** `ease`, `ease-in`, `ease-out`, `ease-in-out`, `linear`, `cubic-bezier()`, `steps()`가 모두 `Ease`로 직접 대응됩니다. `spring(...)` 같은 확장 문법은 `SpringParams`로 넘깁니다.

비교 참고: GraphicsUI의 `VisualAnimation`(linear/smoothstep 전이)도 같은 방식으로 `PropertyAnimator`로 바꿀 수 있습니다([docs/MIGRATION.md](../../docs/MIGRATION.md)).
