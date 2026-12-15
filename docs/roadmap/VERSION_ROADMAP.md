# Cytoryta Version Roadmap (v0.4.0 – v1.0.0)

v0.1.0 ~ v0.3.0까지의 핵심 ECS, Archetype/Chunk 저장소, QueryCache, Axiontela v0.3.0 연동, 그리고 `TaskGraph` 기반 병렬 스케줄러 구현이 완료되었습니다.

- **v0.4.0 — Advanced ECS**: Component/Entity Event (Axiontela `Event` 기반), Observer System, Event Dispatcher, 동적 Reflection 확장.
- **v0.5.0 — Serialization**: 선택적 `Serivexa` 의존성 기반 `Cytoryta::Serialization` 모듈 (JSON / SVXB, 엔티티 참조 리매핑, 스키마 마이그레이션).
- **v0.6.0 — Hierarchy & Prefab**: Parent/Children 관계, 순환 감지, Prefab 정의/인스턴스/오버라이드.
- **v0.7.0 — Snapshot, Delta & Rollback**: World/Partial Snapshot, Delta ChangeSet, Rollback/Replay (Nexoryta 비의존 범용 인터페이스).
- **v0.8.0 — Platform & Packaging**: Windows/Linux ARM64, macOS 검증, Shared 라이브러리 패키지, ABI 자동 검증.
- **v0.9.0 — Advanced Performance**: SIMD 친화적 청크 처리, 캐시 지역성 및 Archetype Transition 최적화, NUMA 검토.
- **v0.10.0 — Inspection & Native Interoperability**: World/Archetype/SystemGraph Inspector API, C ABI / FFI (Nova, C#, Rust, Python 예제).
- **v1.0.0 — Stable Release**: 공개 API/ABI 동결, 장기 유지보수 정책 확립.
