# Graphics SDK 통합 계약 (미구현)

Kinetoryta는 GPU 리소스를 만들지 않습니다. DirectX 12, Vulkan, Metal 같은 그래픽 API에 의존하지 않고, 업로드할 **CPU 데이터 배치**만 만듭니다.

| Kinetoryta 출력 | API | GPU 쪽 역할(Graphics SDK) |
|---|---|---|
| 스키닝 팔레트 | `computeSkinningPalette` → `Mat4[]`(열 우선) | 상수 버퍼 또는 구조화 버퍼 |
| GPU 배치 변환 | `writeGpuPalette(palette, layout, out)`: `Mat4ColumnMajor`(16) · `Mat3x4RowMajor`(12) · `DualQuat`(8 float/관절) | 셰이더 레이아웃과 맞춤 |
| 정점 영향 | `packInfluencesForGpu`(관절 u16×4 또는 u8×4, 가중치 unorm8×4 또는 f32×4. 4 영향만 지원) | 정점 버퍼 스트림 |
| 모프 | `buildDenseMorphBuffer`([타깃][정점] 델타) · `selectActiveMorphs`(상위 N 가중치) | 버퍼와 컴퓨트 · 정점 셰이더 |
| Skinning LOD | `reduceInfluenceCount` | LOD별 정점 버퍼 |

DQS 제한: 비균일 크기나 음수 크기를 가진 뼈는 `DualQuatPalette::bonesNeedingLinear`로 알려 줍니다. GPU 경로에서는 이런 뼈를 쓰는 메시에 LBS 셰이더를 쓰는 것이 권장 정책입니다.

어댑터는 Graphics SDK의 버퍼와 셰이더 API가 확정된 뒤 `integrations/graphics/`에 추가할 예정입니다(ROADMAP 0.12).
