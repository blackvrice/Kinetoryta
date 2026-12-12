# Changelog

이 프로젝트는 [Semantic Versioning](https://semver.org/)을 따릅니다. 0.x 동안에는 MINOR가 바뀔 때 API와 ABI가 깨질 수 있습니다.

## [0.1.0] — 2026-12-11 (미배포)

첫 개발 버전입니다. 원래 로드맵의 0.1~0.11 범위 대부분을 한 번에 구현했습니다. 상태는 [ROADMAP.md](ROADMAP.md)와 [docs/REPORT.md](docs/REPORT.md)에서 확인하세요.

### 추가

- **Core:** 수학(TRS · 오일러 · 축각 · 이중 쿼터니언 · 좌표계 변환), 시간(Playhead · FixedTicker · Clock), 곡선 · 보간 · 이징, 이벤트, 진단, Executor(Serial · Axiontela JobSystem), 런타임 SIMD 선택(scalar · SSE2 · AVX2 · NEON), 수명 토큰
- **Tween:** Tween<T>, 그룹(Sequence · Parallel), TweenManager, FloatTweenBatch, Spring, PropertyAnimator(CSS Transition · Keyframes)
- **Timeline:** 편집/런타임 분리, 트랙 종류 13가지, 그룹 · 솔로 · 뮤트 · 가중치, 중첩
- **Sprite:** 시트 · 클립 · 애니메이터 · 컨트롤러(Sandbox 호환 조건), 상태 없는 평가(`SpriteClip::fromRegions` · `sampleAtTick` · `selectSpriteTransition` — Sandbox 이전용)
- **Skeletal:** 골격 검증, 클립, 플레이어(교차 페이드 · 동기화), 블렌딩(가중 · additive · 마스크 · 1D/2D 블렌드 스페이스), 스키닝(LBS · DQS · SIMD · 병렬 · GPU 배치), 모프, 루트 모션, LOD와 일괄 평가, 리타깃, 녹화, 2D 골격
- **Kinematics:** Two-bone · CCD · FABRIK · Jacobian(DLS) · 다중 사슬 IK, 관절 제한, 제약 스택, 절차적 애니메이션
- **Graph:** 상태 머신, 애니메이션 그래프(노드 16종, 컴파일 · 검증 · 프로파일링)
- **Compression:** VBR 양자화, 키 축소, 오차 검증, 임의 접근 샘플링
- **Serialization:** `.knta` 1.0(청크 · CRC · 검증)
- **FFI:** C ABI 0.1
- **통합 어댑터:** Serivexa · Thesoryta · Cytoryta · Dynamoryta
- **패키지 consumer 도구:** `lib/cmake/Kinetoryta/consumer/KinetorytaDependency.cmake`(PACKAGE · SYSTEM · SOURCE, 잠금 파일 · SHA-256 확인) — Sandbox가 쓰는 방식
- **기타:** 시험 141개(doctest), 퍼저, 예제 22개, 벤치마크, 패키징 스크립트, 소비자 시험, GitHub Actions 워크플로(미실행)
