// Cytoryta v0.4.0 단위 테스트: EntityPrefab, PrefabRegistry, formatWorldStatisticsMarkdown
#include <doctest/doctest.h>

#include <cytoryta/base/Version.hpp>
#include <cytoryta/diagnostics/WorldReport.hpp>
#include <cytoryta/world/EntityPrefab.hpp>
#include <cytoryta/world/World.hpp>

#include "support/TestComponents.hpp"

TEST_CASE("Cytoryta v0.4.0: version check") {
    CHECK(cytoryta::kSdkVersion.major == 0);
    CHECK(cytoryta::kSdkVersion.minor == 4);
    CHECK(cytoryta::kSdkVersion.patch == 0);
}

TEST_CASE("Cytoryta v0.4.0: EntityPrefab instantiate and inherit") {
    cytoryta::World world;

    cytoryta::EntityPrefab base("Unit");
    base.with(cytest::Position{10.0f, 20.0f}).with(cytest::Health{100});

    cytoryta::EntityPrefab enemy("Enemy");
    enemy.with(cytest::Health{50}).withTag<cytest::Selected>().inherit(base);

    auto e = enemy.instantiate(world);
    REQUIRE(e.has_value());
    CHECK(world.alive(*e));
    REQUIRE(world.has<cytest::Position>(*e));
    REQUIRE(world.has<cytest::Health>(*e));
    CHECK(world.has<cytest::Selected>(*e));
    CHECK(world.get<cytest::Position>(*e).x == doctest::Approx(10.0f));
    CHECK(world.get<cytest::Health>(*e).value == 50);

    auto batch = enemy.instantiateBatch(world, 5);
    REQUIRE(batch.has_value());
    CHECK(batch->size() == 5);
    CHECK(world.aliveCount() == 6);
}

TEST_CASE("Cytoryta v0.4.0: PrefabRegistry lookup and WorldReport markdown") {
    cytoryta::World world;
    cytoryta::PrefabRegistry registry;

    cytoryta::EntityPrefab hero("Hero");
    hero.with(cytest::Position{1.0f, 2.0f});
    registry.registerPrefab("Hero", std::move(hero));

    CHECK(registry.size() == 1);
    CHECK(registry.find("Hero") != nullptr);
    CHECK(registry.find("Unknown") == nullptr);

    auto ok = registry.instantiate("Hero", world);
    REQUIRE(ok.has_value());
    auto missing = registry.instantiate("Unknown", world);
    CHECK_FALSE(missing.has_value());

    auto stats = world.statistics();
    std::string md = cytoryta::formatWorldStatisticsMarkdown(stats);
    CHECK(md.find("## Cytoryta World Report") != std::string::npos);
    CHECK(md.find("Alive Entities") != std::string::npos);
}
