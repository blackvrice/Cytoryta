#pragma once
// ECS 오류 (Base 모듈). Axiontela 의 Result<T> · Error 를 그대로 쓰고, ECS 전용 원인 코드 (EcsErrorCode) 를 더한다.
//
//   cytoryta::EcsResult<cytoryta::EntityId> r = world.tryCreate();
//   if (!r) {
//       if (cytoryta::ecsErrorCode(r.error()) == cytoryta::EcsErrorCode::EntityLimitReached) { ... }
//       log(r.error().describe());
//   }
//
// 표현: Error::code 는 가장 가까운 axiontela::ErrorCode, Error::context 는 "ecs.<코드 이름>" 으로 시작한다 (뒤에 ": <위치>").
// ecsErrorCode() 가 그 접두어를 읽어 EcsErrorCode 로 되돌린다. Axiontela 의 Error 타입을 복제하지 않기 위한 규칙이다.
//
// 규칙 (Axiontela 와 같다)
// - 프로그래머 오류 (불변식 위반, 잘못된 순서의 호출) 는 CYTORYTA_ASSERT / CYTORYTA_VERIFY.
// - 실행 중 정상적으로 일어날 수 있는 실패 (한도 초과, 죽은 엔티티, 등록되지 않은 컴포넌트, 의존 순환) 는 Result.
// - SDK 코드는 예외를 밖으로 던지지 않는다. 예외: 메모리 할당 실패 (std::bad_alloc) 는 그대로 전파되며, 그때 World 는
//   호출 전 상태로 남는다 (강한 보장 — docs/ARCHITECTURE.md "메모리 할당 실패").
// 스레드 안전: 값 타입.

#include <string>
#include <string_view>

#include <axiontela/base/Error.hpp>

#include <cytoryta/base/Types.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

using axiontela::Error;
using axiontela::ErrorCode;
using axiontela::makeError;
template <class T>
using Result = axiontela::Result<T>;
template <class T>
using EcsResult = axiontela::Result<T>;

// ★ 값은 바꾸거나 재사용하지 않는다 — 끝에 추가만 한다.
enum class EcsErrorCode : u16 {
    None = 0,
    InvalidEntity,          // 무효 핸들 (kNullEntity)
    StaleEntity,            // 이미 파괴된 엔티티 (generation 불일치)
    WrongWorld,             // 다른 World 의 EntityHandle
    EntityLimitReached,     // WorldOptions::maxEntities 또는 index 공간 고갈
    ComponentMissing,       // 엔티티에 그 컴포넌트가 없다
    ComponentAlreadyPresent, // 이미 있다 (add 는 교체하지 않는다)
    ComponentNotRegistered, // ComponentRegistry 에 없다
    DuplicateComponent,     // 같은 이름 재등록
    StableIdCollision,      // 다른 이름인데 stableId 가 같다
    InvalidComponentName,   // 이름 규칙 위반
    StructureLocked,        // 구조 변경 잠금 중 (System 실행 · Query 순회 중) — CommandBuffer 를 쓴다
    AccessViolation,        // System 이 선언하지 않은 컴포넌트에 접근
    DuplicateSystem,        // 같은 이름의 System
    UnknownSystem,          // 없는 System 이름 (before/after 대상 등)
    DependencyCycle,        // System 순서 제약의 순환
    NotCopyable,            // 복제할 수 없는 컴포넌트 · 리소스가 있다
    InvalidArgument,
    ValidationFailed,       // 내부 불변식 검사 실패 (validate)
    MissingStableKey,       // WorldHash: 안정 키가 없는 엔티티
    DuplicateStableKey,     // WorldHash: 같은 안정 키가 두 번
    MemoryBudgetExceeded,   // 메모리 예산 초과
    ArchetypeLimitReached,  // Archetype 상한 도달
    ComponentLimitReached,  // 컴포넌트 타입 수 상한 도달
    StorageLimitReached,    // 저장소/청크 상한 도달
    QueryLimitReached,      // Query 필터 수 상한 도달
    AllocationFailed,       // 메모리 할당 실패
    UnsupportedStorageOperation, // 현재 StoragePolicy 에서 지원하지 않는 연산
    Cancelled,              // 실행 취소됨 (Scheduler / TaskGraph)
};

[[nodiscard]] std::string_view ecsErrorCodeName(EcsErrorCode code) noexcept;
// EcsErrorCode 를 가장 가까운 axiontela::ErrorCode 로
[[nodiscard]] ErrorCode toErrorCode(EcsErrorCode code) noexcept;
// Error 에 실린 ECS 원인 코드 (ECS 오류가 아니면 EcsErrorCode::None)
[[nodiscard]] EcsErrorCode ecsErrorCode(const Error& error) noexcept;

[[nodiscard]] std::unexpected<Error> makeEcsError(EcsErrorCode code, std::string message, std::string_view context = {});

} // namespace cytoryta
