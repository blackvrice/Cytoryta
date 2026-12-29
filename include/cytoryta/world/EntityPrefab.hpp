#pragma once
// 엔티티 프리팹 및 프리팹 레지스트리 (World 모듈, v0.4.0).
// 재사용 가능한 컴포넌트 구성을 선언적으로 정의하고 단일/배치 인스턴스화를 지원한다.

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <cytoryta/base/Error.hpp>
#include <cytoryta/base/Types.hpp>
#include <cytoryta/component/Component.hpp>
#include <cytoryta/entity/EntityId.hpp>
#include <cytoryta/world/World.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

/// 재사용 가능한 엔티티 템플릿.
/// 등록된 컴포넌트 적용기(applier)를 순서대로 실행하여 World에 엔티티를 인스턴스화한다.
class EntityPrefab {
public:
    using Applier = std::function<void(World&, EntityId)>;

    EntityPrefab() = default;
    explicit EntityPrefab(std::string name) : m_name(std::move(name)) {}

    /// 프리팹 이름을 반환한다.
    [[nodiscard]] std::string_view name() const noexcept { return m_name; }

    /// 값 복사 기반 컴포넌트를 프리팹에 추가한다.
    template <Component T>
    EntityPrefab& with(T value) {
        m_appliers.emplace_back([v = std::move(value)](World& world, EntityId entity) {
            if (world.has<T>(entity)) {
                world.write<T>(entity) = v;
            } else {
                (void)world.add<T>(entity, v);
            }
        });
        return *this;
    }

    /// 태그(빈) 컴포넌트를 프리팹에 추가한다.
    template <Component T>
        requires std::is_empty_v<T>
    EntityPrefab& withTag() {
        m_appliers.emplace_back([](World& world, EntityId entity) {
            if (!world.has<T>(entity)) {
                (void)world.add<T>(entity);
            }
        });
        return *this;
    }

    /// 사용자 정의 초기화 람다를 프리팹에 추가한다.
    EntityPrefab& withCustom(Applier applier) {
        if (applier) {
            m_appliers.push_back(std::move(applier));
        }
        return *this;
    }

    /// 부모 프리팹의 컴포넌트 구성을 현재 프리팹 앞쪽에 상속한다.
    EntityPrefab& inherit(const EntityPrefab& parent) {
        std::vector<Applier> merged;
        merged.reserve(parent.m_appliers.size() + m_appliers.size());
        merged.insert(merged.end(), parent.m_appliers.begin(), parent.m_appliers.end());
        merged.insert(merged.end(), m_appliers.begin(), m_appliers.end());
        m_appliers = std::move(merged);
        return *this;
    }

    /// 등록된 컴포넌트 적용기 개수를 반환한다.
    [[nodiscard]] usize componentCount() const noexcept { return m_appliers.size(); }

    /// World에 엔티티 1개를 생성하고 모든 컴포넌트를 적용한다.
    [[nodiscard]] EcsResult<EntityId> instantiate(World& world) const {
        auto created = world.tryCreate();
        if (!created) {
            return created;
        }
        EntityId entity = *created;
        for (const auto& apply : m_appliers) {
            apply(world, entity);
        }
        return entity;
    }

    /// World에 count개의 엔티티를 일괄 생성하고 모든 컴포넌트를 적용한다.
    [[nodiscard]] EcsResult<std::vector<EntityId>> instantiateBatch(World& world, usize count) const {
        std::vector<EntityId> entities;
        entities.reserve(count);
        auto res = world.createMany(count, entities);
        if (!res) {
            return std::unexpected(res.error());
        }
        for (EntityId entity : entities) {
            for (const auto& apply : m_appliers) {
                apply(world, entity);
            }
        }
        return entities;
    }

private:
    std::string m_name;
    std::vector<Applier> m_appliers;
};

/// 이름으로 EntityPrefab을 등록·조회·인스턴스화하는 경량 레지스트리.
class PrefabRegistry {
public:
    /// 프리팹을 이름으로 등록한다 (동일 이름이면 덮어쓴다).
    void registerPrefab(std::string name, EntityPrefab prefab) {
        m_prefabs.insert_or_assign(std::move(name), std::move(prefab));
    }

    /// 등록된 프리팹을 조회한다. 없으면 nullptr.
    [[nodiscard]] const EntityPrefab* find(std::string_view name) const {
        auto it = m_prefabs.find(std::string(name));
        return it == m_prefabs.end() ? nullptr : &it->second;
    }

    /// 이름으로 프리팹을 찾아 인스턴스화한다.
    [[nodiscard]] EcsResult<EntityId> instantiate(std::string_view name, World& world) const {
        const EntityPrefab* prefab = find(name);
        if (!prefab) {
            return std::unexpected(makeError(ErrorCode::InvalidArgument, "Prefab not found"));
        }
        return prefab->instantiate(world);
    }

    /// 등록된 프리팹 개수를 반환한다.
    [[nodiscard]] usize size() const noexcept { return m_prefabs.size(); }

    void clear() noexcept { m_prefabs.clear(); }

private:
    std::unordered_map<std::string, EntityPrefab> m_prefabs;
};

} // namespace cytoryta
