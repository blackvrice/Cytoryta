#pragma once
// 고정 한도 (Base 모듈). 바꾸면 ABI 가 바뀐다 — MINOR 버전과 함께만.

#include <cytoryta/base/Types.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct EcsLimits {
    // 엔티티 index 는 u32, 0xFFFFFFFF 는 무효 표식 → 동시에 존재할 수 있는 슬롯은 최대 2^32 - 1 개.
    static constexpr u64 kMaxEntitySlots = 0xFFFF'FFFEull;
    // 프로세스 안의 컴포넌트 타입 수 (런타임 ComponentTypeId 는 u16, 0xFFFF 는 무효)
    static constexpr u32 kMaxComponentTypes = 0xFFFE;
    // Query 하나에 붙일 수 있는 실행 시간 필터 (with · without · changedSince · addedSince) 의 종류별 최대 수
    static constexpr usize kMaxQueryFilters = 8;
    // 컴포넌트 · System 이름 최대 길이 (바이트)
    static constexpr usize kMaxNameLength = 128;
};

} // namespace cytoryta
