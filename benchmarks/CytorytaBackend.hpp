#pragma once
// EcsScenarios.hpp 의 Cytoryta 쪽 Backend

#include <vector>

#include <cytoryta/command/CommandBuffer.hpp>
#include <cytoryta/world/World.hpp>

#include "EcsScenarios.hpp"

CYTORYTA_COMPONENT(cybench::BA, "bench.a", 1, cytoryta::ComponentFlags::Hashed);
CYTORYTA_COMPONENT(cybench::BB, "bench.b", 1, cytoryta::ComponentFlags::Hashed);
CYTORYTA_COMPONENT(cybench::BC, "bench.c", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(cybench::BD, "bench.d", 1, cytoryta::ComponentFlags::None);

namespace cybench {

// range-for (Genesyra 벤치와 같은 순회 방식)
struct CytorytaBackend {
    static constexpr const char* kName = "cytoryta";
    static constexpr const char* kIterateScenario = "ecs.iterate";
    using Registry = cytoryta::World;
    using Entity = cytoryta::EntityId;
    using Buffer = cytoryta::CommandBuffer;

    static Entity create(Registry& r) { return r.create(); }
    template <class T>
    static void add(Registry& r, Entity e) {
        r.emplace<T>(e);
    }
    static void iterate(Registry& r, int comps, float dt) {
        if (comps == 1) {
            for (auto [e, a] : r.query<BA>()) {
                a.x += dt;
            }
        } else if (comps == 2) {
            for (auto [e, a, b] : r.query<BA, const BB>()) {
                a.x += b.x * dt;
                a.y += b.y * dt;
            }
        } else {
            for (auto [e, a, b, c, d] : r.query<BA, const BB, const BC, const BD>()) {
                const float k = c.x * d.y * dt;
                a.x += b.x * k;
                a.y += b.y * k;
            }
        }
    }
    static std::size_t count(Registry& r, int comps) {
        return comps == 1   ? r.query<const BA>().count()
               : comps == 2 ? r.query<const BA, const BB>().count()
                            : r.query<const BA, const BB, const BC, const BD>().count();
    }
    template <class Fn>
    static void forEachEntity(Registry& r, Fn&& fn) {
        r.forEachEntityByIndex(fn);
    }
    static void destroy(Buffer& b, Entity e) { b.destroy(e); }
    static cytoryta::DeferredEntity createDeferred(Buffer& b) { return b.create(); }
    template <class T>
    static void addDeferred(Buffer& b, cytoryta::DeferredEntity p, T v) {
        b.add<T>(p, v);
    }
    template <class T>
    static void addLive(Buffer& b, Entity e, T v) {
        b.add<T>(e, v);
    }
    template <class T>
    static void removeLive(Buffer& b, Entity e) {
        b.remove<T>(e);
    }
    static void apply(Buffer& b, Registry& r, std::vector<Entity>& created) { (void)b.apply(r, &created); }
    static void clearTickLogs(Registry& r) { r.clearTickLogs(); }
};

// each() (구조 잠금 + 콜백) — Cytoryta 권장 순회
struct CytorytaEachBackend : CytorytaBackend {
    static constexpr const char* kIterateScenario = "ecs.iterate.each";
    static void iterate(Registry& r, int comps, float dt) {
        if (comps == 1) {
            r.query<BA>().each([dt](BA& a) { a.x += dt; });
        } else if (comps == 2) {
            r.query<BA, const BB>().each([dt](BA& a, const BB& b) {
                a.x += b.x * dt;
                a.y += b.y * dt;
            });
        } else {
            r.query<BA, const BB, const BC, const BD>().each([dt](BA& a, const BB& b, const BC& c, const BD& d) {
                const float k = c.x * d.y * dt;
                a.x += b.x * k;
                a.y += b.y * k;
            });
        }
    }
};

} // namespace cybench
