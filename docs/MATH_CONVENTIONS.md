# 수학 규약

| 항목 | 규약 |
|---|---|
| 좌표계 | 오른손, **+Y 위**, **−Z 앞**, +X 오른쪽(glTF 2.0과 같음) |
| 거리 단위 | 미터(응용 단위를 써도 되지만 일관되어야 함. IK 허용 오차, 압축 `maxPoseError`, `shellDistance`는 같은 단위로 해석) |
| 시간 단위 | 초. 절대 시간은 `f64`, 클립 내부 시간은 `f32` |
| 각도 | 라디안. 양의 각은 축의 + 쪽에서 원점을 볼 때 반시계 방향(오른손 법칙) |
| 벡터 | `Vec2 · Vec3 · Vec4`(Axiontela). 열 벡터 |
| 행렬 저장 | `Mat4::columns[c]` 열 우선. `v' = M v`. 이동은 `columns[3]` |
| 합성 | `world = parent * local`. `combine(parent, local)`도 같은 순서 |
| 쿼터니언 | `(x, y, z, w)`, 해밀턴 곱. `a * b`는 **b를 먼저** 적용. 회전 연산은 단위 쿼터니언을 전제 |
| Transform | TRS(translation · rotation · scale). 적용 순서는 크기 → 회전 → 이동. 계층 TRS 상속은 전단을 무시하는 근사(`computeModelTransforms`). 정확한 행렬은 `computeModelMatrices` |
| 오일러 | `EulerOrder`(XYZ … ZYX, 내재 회전). 짐벌 락 근처에서도 분해는 안정적으로 동작하며, 그때는 한 축을 0으로 둠 |

## 회전 보간과 부호

- `q`와 `−q`는 같은 회전입니다. 곡선과 클립은 키를 넣을 때 앞 키와 같은 반구(`dot ≥ 0`)로 맞춰 저장하므로 보간이 먼 길로 돌지 않습니다.
- `nlerp`와 `slerp`는 반구를 보정해 최단 경로로 보간합니다. 거의 평행할 때 `slerp`는 `nlerp`로 바꿔 0 나눗셈을 피합니다.
- `squad`는 제어점을 캐시해 C1 연속을 보장합니다.
- 혼합(`PoseAccumulator`)은 회전을 첫 포즈의 반구에 맞춰 더한 뒤 정규화합니다.

## 좌표계 변환

`CoordinateConverter(src, dst)`는 기저 행렬 B로 `M' = B M B⁻¹`를 계산한 뒤 TRS로 분해합니다. 손잡이(오른손·왼손)가 바뀌면 반사 때문에 회전 방향이 뒤집히는데, 이 경우도 처리합니다. 예를 들어 Z 위 오른손 좌표계(Blender, 일부 로봇 도구)나 Y 위 왼손 좌표계에서 들어온 데이터에 씁니다.

## 다른 SDK 타입과의 호환

- **Axiontela.** `Vec2/3/4 · Quat · Mat4`를 그대로 씁니다. 별칭만 쓰므로 변환이 필요 없습니다.
- **Dynamoryta.** 같은 Axiontela 타입을 씁니다. `Transform3{position, rotation}`(스케일 없음)와는 `integrations/dynamoryta`의 `toTransform3 / fromTransform3`로 변환합니다. 균일하지 않은 스케일이 버려지면 그 사실을 보고합니다.
- **Graphics SDK.** 팔레트는 `Mat4` 열 우선 배열입니다. GPU 배치는 `GpuPaletteLayout`이 정하고 `gpuPaletteFloatsPerJoint`로 크기를 알 수 있습니다. 행 우선 셰이더 규약을 쓰면 업로드할 때 전치하세요.
- **공용 Math SDK.** 그런 SDK가 생기면 `math/Math.hpp`의 별칭만 바꾸면 됩니다(애니메이션 연산은 자유 함수로 되어 있음).
