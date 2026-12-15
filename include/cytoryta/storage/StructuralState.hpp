#pragma once
// 구조 변경 잠금 · 접근 감시 상태 (Storage 모듈). World 가 하나 갖고, Query 가 순회 동안 잠근다.
// World 와 Query 가 서로 include 하지 않도록 이 작은 상태를 아래 계층에 둔다 (모듈 그래프: Query → Storage, World → Query).
//
// 구조 변경 (create · destroy · add · remove) 은 잠금이 없을 때만 한다. System 실행 · Query::each 순회 중에는 잠겨 있고,
// 그 동안의 구조 변경은 CommandBuffer 로만 한다 (출처: Genesyra Registry 의 StructuralLockGuard 규칙).

#include <atomic>
#include <string_view>

#include <cytoryta/base/Assert.hpp>
#include <cytoryta/component/AccessSet.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

class StructuralState {
public:
    StructuralState() noexcept = default;
    StructuralState(const StructuralState&) = delete;
    StructuralState& operator=(const StructuralState&) = delete;

    void lock() noexcept { m_lock.fetch_add(1, std::memory_order_acq_rel); }
    void unlock() noexcept {
        const u32 prev = m_lock.fetch_sub(1, std::memory_order_acq_rel);
        CYTORYTA_ASSERT(prev > 0, "unlockStructure without lock");
        (void)prev;
    }
    [[nodiscard]] bool locked() const noexcept { return m_lock.load(std::memory_order_acquire) > 0; }
    [[nodiscard]] u32 lockDepth() const noexcept { return m_lock.load(std::memory_order_acquire); }

    // 접근 감시 (스레드 로컬 — 병렬 System 실행 시 각 Worker 스레드가 자기 System 의 AccessSet 을 감시한다)
    void setAccessGuard(const AccessSet* access, std::string_view who) noexcept {
        auto& tls = threadGuard();
        tls.owner = access != nullptr ? this : nullptr;
        tls.access = access;
        tls.who = who;
    }
    [[nodiscard]] const AccessSet* accessGuard() const noexcept {
        const auto& tls = threadGuard();
        return tls.owner == this ? tls.access : nullptr;
    }
    [[nodiscard]] std::string_view accessGuardOwner() const noexcept {
        const auto& tls = threadGuard();
        return tls.owner == this ? tls.who : std::string_view{};
    }

    void checkRead(StableId id, std::string_view name) const noexcept {
#if CYTORYTA_ENABLE_ASSERTS
        const auto& tls = threadGuard();
        if (tls.owner == this && tls.access != nullptr && !tls.access->canRead(id)) {
            accessViolation(id, name, false);
        }
#else
        (void)id;
        (void)name;
#endif
    }
    void checkWrite(StableId id, std::string_view name) const noexcept {
#if CYTORYTA_ENABLE_ASSERTS
        const auto& tls = threadGuard();
        if (tls.owner == this && tls.access != nullptr && !tls.access->canWrite(id)) {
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
    struct ThreadGuard {
        const StructuralState* owner = nullptr;
        const AccessSet* access = nullptr;
        std::string_view who;
    };

    static ThreadGuard& threadGuard() noexcept {
        thread_local ThreadGuard guard{};
        return guard;
    }

    std::atomic<u32> m_lock{0};
};

// RAII 구조 변경 잠금 (병렬 읽기/값 쓰기 중 구조 변경 차단)
class StructuralLockGuard {
public:
    explicit StructuralLockGuard(StructuralState& s) noexcept : m_state(s) { m_state.lock(); }
    ~StructuralLockGuard() { m_state.unlock(); }
    StructuralLockGuard(const StructuralLockGuard&) = delete;
    StructuralLockGuard& operator=(const StructuralLockGuard&) = delete;

private:
    StructuralState& m_state;
};

using StructuralReadGuard = StructuralLockGuard;

} // namespace cytoryta
