#pragma once
// 구조 변경 잠금 · 접근 감시 상태 (Storage 모듈). World 가 하나 갖고, Query 가 순회 동안 잠근다.
// World 와 Query 가 서로 include 하지 않도록 이 작은 상태를 아래 계층에 둔다 (모듈 그래프: Query → Storage, World → Query).
//
// 구조 변경 (create · destroy · add · remove) 은 잠금이 없을 때만 한다. System 실행 · Query::each 순회 중에는 잠겨 있고,
// 그 동안의 구조 변경은 CommandBuffer 로만 한다 (출처: Genesyra Registry 의 StructuralLockGuard 규칙).

#include <string_view>

#include <cytoryta/base/Assert.hpp>
#include <cytoryta/component/AccessSet.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

class StructuralState {
public:
    void lock() noexcept { ++m_lock; }
    void unlock() noexcept {
        CYTORYTA_ASSERT(m_lock > 0, "unlockStructure without lock");
        --m_lock;
    }
    [[nodiscard]] bool locked() const noexcept { return m_lock > 0; }
    [[nodiscard]] u32 lockDepth() const noexcept { return m_lock; }

    // 접근 감시 (Scheduler 가 System 을 돌리는 동안만 건다, null = 감시 없음)
    void setAccessGuard(const AccessSet* access, std::string_view who) noexcept {
        m_guard = access;
        m_guardWho = who;
    }
    [[nodiscard]] const AccessSet* accessGuard() const noexcept { return m_guard; }
    [[nodiscard]] std::string_view accessGuardOwner() const noexcept { return m_guardWho; }

    void checkRead(StableId id, std::string_view name) const noexcept {
#if CYTORYTA_ENABLE_ASSERTS
        if (m_guard != nullptr && !m_guard->canRead(id)) {
            accessViolation(id, name, false);
        }
#else
        (void)id;
        (void)name;
#endif
    }
    void checkWrite(StableId id, std::string_view name) const noexcept {
#if CYTORYTA_ENABLE_ASSERTS
        if (m_guard != nullptr && !m_guard->canWrite(id)) {
            accessViolation(id, name, true);
        }
#else
        (void)id;
        (void)name;
#endif
    }

    // 선언 밖 접근 — 로그 (System · 컴포넌트) 후 단언. Debug 만 부른다.
    void accessViolation(StableId component, std::string_view name, bool write) const noexcept;

private:
    const AccessSet* m_guard = nullptr;
    std::string_view m_guardWho;
    u32 m_lock = 0;
};

// RAII 구조 변경 잠금
class StructuralLockGuard {
public:
    explicit StructuralLockGuard(StructuralState& s) noexcept : m_state(s) { m_state.lock(); }
    ~StructuralLockGuard() { m_state.unlock(); }
    StructuralLockGuard(const StructuralLockGuard&) = delete;
    StructuralLockGuard& operator=(const StructuralLockGuard&) = delete;

private:
    StructuralState& m_state;
};

} // namespace cytoryta
