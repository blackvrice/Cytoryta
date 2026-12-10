// 결정론: Worker 수 (0 = 호출 스레드만, 1/2/4/8/16) 와 무관하게 같은 해시 시퀀스
#include <doctest/doctest.h>

#include "integration/SimScenario.hpp"

using namespace cytoryta;
using namespace cytest;

TEST_CASE("determinism: hash sequence is independent of the worker count") {
    const auto reference = runScenario(2026, 150, 0, 40);
    REQUIRE(reference.size() == 150);
    for (const u32 workers : {1u, 2u, 4u, 8u, 16u}) {
        CAPTURE(workers);
        const auto hashes = runScenario(2026, 150, workers, 40);
        REQUIRE(hashes.size() == reference.size());
        for (usize i = 0; i < hashes.size(); ++i) {
            CAPTURE(i);
            REQUIRE(hashes[i] == reference[i]);
        }
    }
}

TEST_CASE("determinism: repeated runs with many workers are stable") {
    const auto a = runScenario(99, 80, 8, 60);
    for (int run = 0; run < 3; ++run) {
        CHECK(runScenario(99, 80, 8, 60) == a);
    }
}
