# 타임라인

```text
TimelineDef (편집 · 값 타입)  ──compileTimeline()──►  CompiledTimeline (불변, 공유)  ──►  TimelineInstance (재생 상태)
```

- **TimelineDef**: 에디터(Sandbox Studio · 영상 편집기)가 직접 고치는 데이터입니다.
  - 트랙: 이름 · 종류 · enabled · muted · solo · weight · 그룹
  - 트랙 그룹(중첩 가능, 그룹 가중치 · 뮤트)
  - 마커(이름 · 시각)
  - 재생 범위 · 반복 범위
  - 중첩 타임라인(`children`)
- **compileTimeline**: 다음을 검증하고 실효 상태를 계산합니다.
  - 검증: 시간이 유한한가, 범위가 올바른가, 중첩 순환이 없는가, 그룹 참조가 맞는가
  - 실효 상태: 솔로 트랙이 하나라도 있으면 솔로 트랙만 평가합니다. 뮤트 · 비활성 트랙은 끕니다. 가중치는 트랙 가중치에 소속 그룹들의 가중치를 곱한 값입니다.
- **TimelineInstance**: `play · pause · seek(스크러빙) · advance(dt, events) · evaluate() · output()`
- **블렌딩**: 같은 이름의 값 트랙은 가중치로 섞입니다. 클립 구간 트랙(Skeleton · Morph · Sprite)은 페이드 인 · 아웃 가중치를 냅니다.

## 트랙 종류

| 종류 | 출력 |
|---|---|
| Float · Position · Scale · Rotation · Transform · Property | 값 곡선. Property는 이름 있는 f32이며 응용이 속성에 적용합니다. |
| Camera | 위치 · 회전 · 시야각 |
| Event | 애니메이션 이벤트 |
| AudioCue | `payload.tag` = 사운드 ID. **오디오를 재생하지 않습니다**(Sonoryta · 응용의 몫). |
| Skeleton · Morph · Sprite | 클립 구간의 지역 시간 · 가중치. 실제 샘플링은 응용이 `refId`로 합니다(Timeline은 Skeletal에 의존하지 않음). |
| Nested | 자식 타임라인의 출력 · 이벤트가 부모로 합쳐집니다. |

예시는 `examples/03_timeline_playback.cpp`, 시험은 `tests/test_timeline.cpp`를 보세요. 직렬화는 `.knta`의 `TMLN` 청크로 합니다.
