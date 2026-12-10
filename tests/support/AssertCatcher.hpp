#pragma once
// 단언 발생 여부를 확인하는 RAII 도우미. Axiontela 의 처리기가 반환하면 실행이 계속된다 (axiontela/diagnostics/Assert.hpp).
// 비-fatal 단언 (CYTORYTA_ASSERT) 만 이렇게 확인한다 — VERIFY 뒤의 코드는 계속 실행되면 안 되므로 시험하지 않는다.

#include <atomic>

#include <axiontela/diagnostics/Assert.hpp>

namespace cytest {

class AssertCatcher {
public:
    AssertCatcher() noexcept { m_previous = axiontela::setAssertHandler(&AssertCatcher::handle); count() = 0; }
    ~AssertCatcher() { axiontela::setAssertHandler(m_previous); }
    AssertCatcher(const AssertCatcher&) = delete;
    AssertCatcher& operator=(const AssertCatcher&) = delete;

    [[nodiscard]] int fired() const noexcept { return count().load(); }

private:
    static std::atomic<int>& count() noexcept {
        static std::atomic<int> c{0};
        return c;
    }
    static void handle(const axiontela::AssertInfo&) { count().fetch_add(1); }

    axiontela::AssertHandler m_previous = nullptr;
};

} // namespace cytest
