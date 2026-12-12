# Kinetoryta 로드맵

**상태 표기**

- ✅ **구현 · 검증:** 코드가 있고, 단위 시험 또는 예제를 Windows 11 x64 / MSVC 19.44에서 실행해 통과했습니다.
- 🟡 **구현 · 부분 검증:** 코드는 있지만 시험 범위가 좁거나, 일부 플랫폼 · 경로를 실행하지 못했습니다.
- ⬜ **미구현:** 코드가 없습니다. 인터페이스만 있는 확장 지점도 여기에 포함합니다.
- 🚫 **미검증 플랫폼:** Linux, macOS, ARM64는 CI를 구성만 했고 **한 번도 실행하지 않았습니다.** 아래 ✅는 모두 Windows x64 기준입니다.

현재 버전은 **0.1.0**입니다(미배포, 커밋 없음). 개발 순서와 달리 0.2~0.11 범위의 기능 대부분이 0.1.0 코드에 이미 들어 있습니다. 각 버전의 **완료 기준**을 만족했는지는 따로 표시합니다.

| 버전 | 목표 | 구현 | 완료 기준 | 충족 |
|---|---|---|---|---|
| 0.1.0 | 프로젝트 기반, Core, Math, Time | ✅ | CMake 프리셋 · 패키지 · CI 구성, Math · Time 시험 통과, 3개 OS에서 빌드 | 🟡 Windows만 |
| 0.2.0 | Curve, Interpolation, Tween | ✅ | 보간 13종 · 이징 전부 시험, Tween 100k 벤치마크 | ✅(Win) |
| 0.3.0 | Timeline, Clip, Player, Event | ✅ | Loop · 역재생 · 핑퐁 · seek · 큰 Δt에서 이벤트 정책 시험 | ✅(Win) |
| 0.4.0 | Skeleton, Pose, Skeletal | ✅ | 잘못된 골격 거부 시험, 32~256 뼈 벤치마크 | ✅(Win) |
| 0.5.0 | Skinning, Morph, 2D | ✅ | LBS/DQS 시험, SIMD 일치 시험, 스프라이트 · 2D 골격 예제 | ✅(Win) · NEON 🚫 |
| 0.6.0 | Blending, Layer, Blend Space | ✅ | 1D/2D 블렌드 스페이스 · additive · 마스크 시험 | ✅(Win) |
| 0.7.0 | State Machine, Graph | ✅ | 순환 · 잘못된 참조 · 무한 전환 거부 시험, 그래프 직렬화 왕복 | ✅(Win) |
| 0.8.0 | FK, IK, Constraint | ✅ | 도달 불가 · 수렴 실패 처리 시험, 제약 순환 오류 시험 | ✅(Win) |
| 0.9.0 | Retargeting, Root Motion, Procedural | ✅ | 서로 다른 골격 간 리타깃 예제, 루트 모션 반복 · 역재생 시험 | ✅(Win) |
| 0.10.0 | Compression, Importer, Serialization | 🟡 | 압축 오차 측정, `.knta` 손상 · 퍼즈 시험, **glTF · BVH 임포터** | 🟡 임포터 ⬜ |
| 0.11.0 | SIMD, Multithreading, LOD | 🟡 | 스칼라/SIMD 일치, 직렬/병렬 비트 동일, LOD 이벤트 보존, **AVX-512** | 🟡 AVX-512 ⬜ · NEON 🚫 |
| 0.12.0 | C ABI, Binary Package, SDK 통합 | 🟡 | C 소비자, 압축 패키지만으로 소비자 빌드, 어댑터 시험, **Graphics · Genesyra · Nova 어댑터** | 🟡 Win 패키지만 · 어댑터 3종 ⬜ |
| 0.13.0 | Benchmark, 최적화, 안정성 | 🟡 | 모든 플랫폼 벤치마크, ASan · UBSan · TSan · 퍼즈, 알려진 성능 문제 해결 | 🟡 Win ASan · 퍼즈만 |
| 1.0.0 | API/ABI 안정화, 정식 배포 | ⬜ | 3개 OS × 2개 아키텍처 CI 통과, API 동결, GitHub Release | ⬜ |

## 버전별 남은 작업

### 0.1.x(바로 다음)
- [ ] GitHub 저장소 `blackvrice/Kinetoryta`에 올리고 CI를 처음 실행합니다. Linux · macOS · ARM64 빌드 오류를 수정합니다.
- [ ] Linux에서 UBSan · TSan을 실행합니다.

### 0.10
- [ ] glTF 2.0 / GLB 애니메이션 · 스킨 임포터(선택 모듈 `Kinetoryta::Import::GLTF`)
- [ ] BVH 임포터
- [ ] FBX: 라이선스 검토(ufbx MIT 후보), 별도 선택 모듈로 결정
- [ ] 실제 모션 캡처 데이터로 압축률과 품질 측정, 곡선 맞춤 압축

### 0.11
- [ ] AVX-512 커널(런타임 검사 포함)
- [ ] NEON 경로를 실제 ARM64 기기에서 검증
- [ ] 샘플링 SIMD화(4뼈 묶음 SoA)
- [ ] 멀티스레드 확장성 분석(8스레드 이후 정체 원인)

### 0.12
- [ ] C ABI 확장: 타임라인, 상태 머신, 리타깃, 모프, 스프라이트, 압축 클립 바인딩 캐시
- [ ] Graphics SDK GPU 스키닝 어댑터(그 SDK의 버퍼 API가 확정된 뒤)
- [ ] Genesyra GCSS 어댑터, Nova 바인딩(저장소를 확인한 뒤)
- [ ] Sonoryta 오디오 큐 어댑터
- [ ] 패키지에 통합 어댑터 포함 여부 결정
- [ ] Linux · macOS 패키지

### 0.13
- [ ] Float lerp SSE2 경로 성능 역전 수정, AVX2 Mat4 경로 재검토
- [ ] 압축 시간과 할당 줄이기
- [ ] 교차 페이드 첫 바인딩 할당 제거(바인딩 캐시)

### 1.0
- [ ] API 검토와 동결, C ABI 1.0, `.knta` 1.x 호환 정책 확정
- [ ] Sandbox 애니메이션 마이그레이션(별도 작업, [docs/MIGRATION.md](docs/MIGRATION.md))
