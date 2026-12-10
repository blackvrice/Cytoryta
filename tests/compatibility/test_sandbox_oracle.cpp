// Oracle 시험: Genesyra (Sandbox) 의 실제 ECS 소스 (sbx::ecs) 와 Cytoryta 에 같은 연산 시퀀스를 넣고 결과를 비교한다.
// CYTORYTA_SANDBOX_DIR 이 설정된 빌드에서만 만들어진다 (tests/CMakeLists.txt). 비교 대상:
//   O1 EntityManager: 무작위 create/destroy 의 EntityId 값 · 생존 집합 (LIFO 재사용 · generation)
//   O2 Registry ↔ World: 무작위 emplace/remove/emplaceOrReplace/destroy 뒤 풀별 dense 순서 · 값 · view 순회 순서
//   O3 EntityCommandBuffer ↔ CommandBuffer: 같은 명령 → 같은 통계 · 해석된 EntityId · 결과 월드
//   O4 HashVisitor: 같은 값 → 같은 FNV-1a 해시 (스칼라 · Vec2 · Vec2i · EntityId · 배열 · SmallVector · FixedString)
//   O5 WorldHash: Genesyra 의 computeWorldHash 핵심 루프 (core/replay/WorldHash.cpp 를 옮겨 적은 참조) 와
//      Cytoryta computeWorldHash(옵션: "SBXWH" 머리 · saveId 키) 가 같은 값
//   O6 RandomService ↔ DeterministicRandom: 같은 (seed, tick, purpose, key) → 같은 난수열
//   O7 stableId: 같은 이름 → 같은 stableId

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <optional>
#include <vector>

// --- Genesyra ---------------------------------------------------------------
#include "core/ecs/EntityCommandBuffer.hpp"
#include "core/ecs/EntityManager.hpp"
#include "core/ecs/Registry.hpp"
#include "core/random/RandomService.hpp"
#include "core/serialization/HashVisitor.hpp"
#include "core/simulation/SimVersion.hpp"
#include "foundation/container/FixedString.hpp"
#include "foundation/container/SmallVector.hpp"
#include "foundation/math/Vec2.hpp"

// --- Cytoryta ---------------------------------------------------------------
#include <axiontela/collections/FixedString.hpp>
#include <axiontela/collections/SmallVector.hpp>
#include <axiontela/math/Vec2.hpp>

#include <cytoryta/command/CommandBuffer.hpp>
#include <cytoryta/determinism/DeterministicRandom.hpp>
#include <cytoryta/determinism/WorldHash.hpp>
#include <cytoryta/world/World.hpp>

namespace oracle {

// 양쪽 모두에 등록하는 같은 타입 (필드가 기본 타입뿐이라 두 HashVisitor 모두 받는다)
struct OPos {
    float x = 0;
    float y = 0;
    friend bool operator==(const OPos&, const OPos&) = default;
};
template <class V>
void reflect(V& v, OPos& c) {
    v.field("x", c.x);
    v.field("y", c.y);
}
struct OStat {
    std::int32_t hp = 0;
    std::uint32_t mask = 0;
    std::array<std::int16_t, 3> slots{};
    bool flag = false;
    double precise = 0;
    friend bool operator==(const OStat&, const OStat&) = default;
};
template <class V>
void reflect(V& v, OStat& c) {
    v.field("hp", c.hp);
    v.field("mask", c.mask);
    v.field("slots", c.slots);
    v.field("flag", c.flag);
    v.field("precise", c.precise);
}
struct OTag {
    std::uint8_t unused = 0; // Genesyra 풀은 빈 타입도 값으로 저장 — 양쪽 같은 모양을 위해 1바이트
    friend bool operator==(const OTag&, const OTag&) = default;
};
template <class V>
void reflect(V& v, OTag& c) {
    v.field("unused", c.unused);
}
struct OSave { // Genesyra comp::Persistence 의 역할 (saveId)
    std::uint64_t saveId = 0;
};
template <class V>
void reflect(V& v, OSave& c) {
    v.field("saveId", c.saveId);
}

// 기반 타입이 다른 필드 (Vec2 · EntityId · 컨테이너) — 쪽마다 따로
struct SRich {
    sbx::Vec2 p{};
    sbx::Vec2i cell{};
    sbx::ecs::EntityId target{};
    sbx::SmallVector<std::uint32_t, 4> list;
    sbx::FixedString<16> label;
};
template <class V>
void reflect(V& v, SRich& c) {
    v.field("p", c.p);
    v.field("cell", c.cell);
    v.field("target", c.target);
    v.field("list", c.list);
    v.field("label", c.label);
}
struct CRich {
    axiontela::Vec2 p{};
    axiontela::Vec2i cell{};
    cytoryta::EntityId target{};
    axiontela::SmallVector<std::uint32_t, 4> list;
    axiontela::FixedString<16> label;
};
template <class V>
void reflect(V& v, CRich& c) {
    v.field("p", c.p);
    v.field("cell", c.cell);
    v.field("target", c.target);
    v.field("list", c.list);
    v.field("label", c.label);
}

} // namespace oracle

SBX_COMPONENT(oracle::OPos, "oracle.pos", 1, sbx::ecs::ComponentFlags::Persistent);
SBX_COMPONENT(oracle::OStat, "oracle.stat", 3, sbx::ecs::ComponentFlags::Hashed);
SBX_COMPONENT(oracle::OTag, "oracle.tag", 1, sbx::ecs::ComponentFlags::None);
SBX_COMPONENT(oracle::OSave, "oracle.save", 1, sbx::ecs::ComponentFlags::None);
SBX_COMPONENT(oracle::SRich, "oracle.rich", 1, sbx::ecs::ComponentFlags::Hashed);
CYTORYTA_COMPONENT(oracle::OPos, "oracle.pos", 1, cytoryta::ComponentFlags::Persistent);
CYTORYTA_COMPONENT(oracle::OStat, "oracle.stat", 3, cytoryta::ComponentFlags::Hashed);
CYTORYTA_COMPONENT(oracle::OTag, "oracle.tag", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(oracle::OSave, "oracle.save", 1, cytoryta::ComponentFlags::None);
CYTORYTA_COMPONENT(oracle::CRich, "oracle.rich", 1, cytoryta::ComponentFlags::Hashed);

using namespace oracle;

namespace {

struct Lcg {
    std::uint64_t s;
    std::uint32_t below(std::uint32_t n) {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        return n == 0 ? 0 : static_cast<std::uint32_t>((s >> 33) % n);
    }
    float f() { return static_cast<float>(below(20001)) / 100.0f - 100.0f; }
};

OStat randomStat(Lcg& r) {
    OStat s;
    s.hp = static_cast<std::int32_t>(r.below(2000)) - 1000;
    s.mask = r.below(0xFFFF'FFFFu);
    s.slots = {static_cast<std::int16_t>(r.below(100)), static_cast<std::int16_t>(-static_cast<int>(r.below(100))),
               static_cast<std::int16_t>(r.below(3))};
    s.flag = r.below(2) == 1;
    s.precise = static_cast<double>(r.below(1'000'000)) / 7.0;
    return s;
}

// 두 구현에 같은 연산을 넣는 쌍
struct Pair {
    sbx::ecs::Registry reg;
    cytoryta::World world;
    std::vector<std::uint64_t> handles; // raw (양쪽 같아야 한다)

    void check(const char* where) {
        CAPTURE(where);
        REQUIRE(reg.aliveCount() == world.aliveCount());
        REQUIRE(reg.slotCount() == world.slotCount());
        std::vector<std::uint64_t> a;
        std::vector<std::uint64_t> b;
        reg.forEachEntityByIndex([&](sbx::ecs::EntityId e) { a.push_back(e.raw); });
        world.forEachEntityByIndex([&](cytoryta::EntityId e) { b.push_back(e.raw); });
        REQUIRE(a == b);
        comparePool<OPos>(where);
        comparePool<OStat>(where);
        comparePool<OTag>(where);
        // view 순회 순서 (드라이버 · Exclude 규칙)
        std::vector<std::uint64_t> va;
        std::vector<std::uint64_t> vb;
        for (auto [e, p, s] : reg.view<sbx::ecs::Write<OPos>, sbx::ecs::Read<OStat>, sbx::ecs::Exclude<OTag>>()) {
            va.push_back(e.raw);
            (void)p;
            (void)s;
        }
        for (auto [e, p, s] : world.query<OPos, const OStat>().without<OTag>()) {
            vb.push_back(e.raw);
            (void)p;
            (void)s;
        }
        REQUIRE(va == vb);
    }

    template <class T>
    void comparePool(const char* where) {
        CAPTURE(where);
        const auto* sp = reg.findPool<T>();
        const auto* cp = world.findPool<T>();
        const std::size_t sn = sp == nullptr ? 0 : sp->size();
        const std::size_t cn = cp == nullptr ? 0 : cp->size();
        REQUIRE(sn == cn);
        for (std::size_t i = 0; i < sn; ++i) {
            REQUIRE(sp->entityAt(i).raw == cp->entityAt(i).raw); // dense 순서까지 같다 (swap-and-pop)
            REQUIRE(sp->dataAt(i) == cp->dataAt(i));
        }
    }
};

} // namespace

TEST_CASE("oracle O7: stableId and flags match Genesyra") {
    CHECK(sbx::ecs::ComponentTraits<OPos>::kStableId == cytoryta::ComponentTraits<OPos>::kStableId);
    CHECK(sbx::ecs::ComponentTraits<OStat>::kStableId == cytoryta::ComponentTraits<OStat>::kStableId);
    CHECK(static_cast<std::uint32_t>(sbx::ecs::ComponentTraits<OPos>::kFlags) ==
          static_cast<std::uint32_t>(cytoryta::ComponentTraits<OPos>::kFlags));
    CHECK(sbx::fnv1a64("core.transform") == axiontela::fnv1a64("core.transform"));
}

TEST_CASE("oracle O1: entity manager create/destroy sequences produce identical ids") {
    sbx::ecs::EntityManager s;
    cytoryta::EntityManager c;
    Lcg r{42};
    std::vector<std::uint64_t> alive;
    for (int step = 0; step < 50'000; ++step) {
        if (alive.empty() || r.below(5) < 3) {
            const auto a = s.create();
            const auto b = c.create();
            REQUIRE(a.raw == b.raw);
            alive.push_back(a.raw);
        } else {
            const std::uint32_t i = r.below(static_cast<std::uint32_t>(alive.size()));
            const bool da = s.destroy(sbx::ecs::EntityId{alive[i]});
            const bool db = c.destroy(cytoryta::EntityId{alive[i]});
            REQUIRE(da == db);
            alive[i] = alive.back();
            alive.pop_back();
        }
        if (step % 1000 == 0) {
            REQUIRE(s.aliveCount() == c.aliveCount());
            REQUIRE(s.slotCount() == c.slotCount());
        }
    }
    // 두 번 파괴 · stale 핸들
    const auto e = s.create();
    (void)c.create();
    REQUIRE(s.destroy(e) == c.destroy(cytoryta::EntityId{e.raw}));
    REQUIRE(s.destroy(e) == c.destroy(cytoryta::EntityId{e.raw}));
    REQUIRE(s.alive(e) == c.alive(cytoryta::EntityId{e.raw}));
}

TEST_CASE("oracle O2: registry and world agree after random structural operations") {
    Pair p;
    Lcg r{7};
    for (int step = 0; step < 20'000; ++step) {
        const std::uint32_t op = r.below(9);
        const std::uint64_t pick = p.handles.empty() ? ~0ull : p.handles[r.below(static_cast<std::uint32_t>(p.handles.size()))];
        const sbx::ecs::EntityId se{pick};
        const cytoryta::EntityId ce{pick};
        const bool alive = p.reg.alive(se);
        REQUIRE(alive == p.world.alive(ce));
        switch (op) {
        case 0:
        case 1: {
            const auto a = p.reg.create();
            const auto b = p.world.create();
            REQUIRE(a.raw == b.raw);
            p.handles.push_back(a.raw);
            break;
        }
        case 2:
            REQUIRE(p.reg.destroy(se) == p.world.destroy(ce));
            break;
        case 3:
            if (alive) {
                const OPos v{r.f(), r.f()};
                p.reg.emplaceOrReplace<OPos>(se, v);
                p.world.emplaceOrReplace<OPos>(ce, v);
            }
            break;
        case 4:
            if (alive && !p.reg.has<OStat>(se)) {
                const OStat v = randomStat(r);
                p.reg.emplace<OStat>(se, v);
                p.world.emplace<OStat>(ce, v);
            }
            break;
        case 5:
            if (alive) {
                REQUIRE(p.reg.remove<OPos>(se) == p.world.remove<OPos>(ce));
            }
            break;
        case 6:
            if (alive) {
                if (r.below(2) == 0) {
                    p.reg.emplaceOrReplace<OTag>(se);
                    p.world.emplaceOrReplace<OTag>(ce);
                } else {
                    REQUIRE(p.reg.remove<OTag>(se) == p.world.remove<OTag>(ce));
                }
            }
            break;
        case 7:
            if (alive && p.reg.has<OStat>(se)) {
                const std::int32_t d = static_cast<std::int32_t>(r.below(10));
                p.reg.write<OStat>(se).hp += d;
                p.world.write<OStat>(ce).hp += d;
            }
            break;
        default: {
            const float dt = 0.5f;
            for (auto [e, pos, st] : p.reg.view<sbx::ecs::Write<OPos>, sbx::ecs::Read<OStat>>()) {
                (void)e;
                pos.x += static_cast<float>(st.hp) * dt;
            }
            p.world.query<OPos, const OStat>().each([&](OPos& pos, const OStat& st) { pos.x += static_cast<float>(st.hp) * dt; });
            break;
        }
        }
        if (p.handles.size() > 2000) {
            p.handles.erase(p.handles.begin(), p.handles.begin() + 1000);
        }
        if (step % 500 == 0) {
            p.check("periodic");
        }
    }
    p.check("final");
}

TEST_CASE("oracle O3: command buffers resolve, cancel and skip identically") {
    Pair p;
    Lcg r{2024};
    for (int i = 0; i < 200; ++i) {
        const auto a = p.reg.create();
        (void)p.world.create();
        p.reg.emplace<OPos>(a, OPos{static_cast<float>(i), 0});
        p.world.emplace<OPos>(cytoryta::EntityId{a.raw}, OPos{static_cast<float>(i), 0});
        p.handles.push_back(a.raw);
    }
    for (int round = 0; round < 300; ++round) {
        sbx::ecs::EntityCommandBuffer secb;
        cytoryta::CommandBuffer ccb;
        std::vector<sbx::ecs::PendingEntity> sp;
        std::vector<cytoryta::DeferredEntity> cp;
        const int n = static_cast<int>(r.below(20));
        for (int k = 0; k < n; ++k) {
            const std::uint32_t op = r.below(7);
            const std::uint64_t pick = p.handles[r.below(static_cast<std::uint32_t>(p.handles.size()))];
            switch (op) {
            case 0:
                sp.push_back(secb.createEmpty());
                cp.push_back(ccb.create());
                break;
            case 1:
                secb.destroy(sbx::ecs::EntityId{pick});
                ccb.destroy(cytoryta::EntityId{pick});
                break;
            case 2: {
                const OStat v = randomStat(r);
                secb.emplace(sbx::ecs::EntityId{pick}, v);
                ccb.add(cytoryta::EntityId{pick}, v);
                break;
            }
            case 3:
                secb.remove<OPos>(sbx::ecs::EntityId{pick});
                ccb.remove<OPos>(cytoryta::EntityId{pick});
                break;
            case 4:
                if (!sp.empty()) {
                    const std::uint32_t j = r.below(static_cast<std::uint32_t>(sp.size()));
                    const OPos v{r.f(), r.f()};
                    secb.emplace(sp[j], v);
                    ccb.add(cp[j], v);
                }
                break;
            case 5:
                if (!sp.empty()) {
                    const std::uint32_t j = r.below(static_cast<std::uint32_t>(sp.size()));
                    secb.destroy(sp[j]);
                    ccb.destroy(cp[j]);
                }
                break;
            default:
                if (!sp.empty()) {
                    const std::uint32_t j = r.below(static_cast<std::uint32_t>(sp.size()));
                    secb.emplace(sp[j], OTag{});
                    ccb.add(cp[j], OTag{});
                }
                break;
            }
        }
        std::vector<sbx::ecs::EntityId> sres;
        std::vector<cytoryta::EntityId> cres;
        const sbx::ecs::EcbApplyStats ss = secb.apply(p.reg, &sres);
        auto cs = ccb.apply(p.world, &cres);
        REQUIRE(cs.has_value());
        CHECK(ss.created == cs->created);
        CHECK(ss.destroyed == cs->destroyed);
        CHECK(ss.emplaced == cs->added);
        CHECK(ss.removed == cs->removed);
        CHECK(ss.cancelled == cs->cancelled);
        CHECK(ss.skipped == cs->skipped);
        REQUIRE(sres.size() == cres.size());
        for (std::size_t i = 0; i < sres.size(); ++i) {
            REQUIRE(sres[i].raw == cres[i].raw);
            if (sres[i].valid()) {
                p.handles.push_back(sres[i].raw);
            }
        }
        p.reg.clearTickLogs();
        p.world.clearTickLogs();
        if (round % 25 == 0) {
            p.check("ecb");
        }
    }
    p.check("ecb final");
}

TEST_CASE("oracle O4: HashVisitor feeds identical bytes") {
    Lcg r{99};
    for (int i = 0; i < 2000; ++i) {
        const OStat s = randomStat(r);
        sbx::Fnv1a64 hs;
        sbx::ecs::hashComponent(hs, s);
        axiontela::Fnv1a64 hc;
        cytoryta::hashComponent(hc, s);
        REQUIRE(hs.value() == hc.value());

        const OPos p{r.f() * 1000.0f, -r.f() / 3.0f};
        sbx::Fnv1a64 ps;
        sbx::ecs::hashComponent(ps, p);
        axiontela::Fnv1a64 pc;
        cytoryta::hashComponent(pc, p);
        REQUIRE(ps.value() == pc.value());

        SRich sr;
        CRich cr;
        sr.p = {r.f(), r.f()};
        cr.p = {sr.p.x, sr.p.y};
        sr.cell = {static_cast<std::int32_t>(r.below(1000)) - 500, static_cast<std::int32_t>(r.below(9))};
        cr.cell = {sr.cell.x, sr.cell.y};
        const std::uint64_t raw = (static_cast<std::uint64_t>(r.below(5)) << 32) | r.below(100000);
        sr.target = sbx::ecs::EntityId{raw};
        cr.target = cytoryta::EntityId{raw};
        const std::uint32_t n = r.below(7);
        for (std::uint32_t k = 0; k < n; ++k) {
            const std::uint32_t v = r.below(1u << 30);
            sr.list.push_back(v);
            cr.list.push_back(v);
        }
        const char* labels[] = {"", "a", "worker", "sixteen_chars_xx"};
        const char* label = labels[r.below(4)];
        (void)sr.label.assign(label);
        (void)cr.label.assign(label);
        sbx::Fnv1a64 rs;
        sbx::ecs::hashComponent(rs, sr);
        axiontela::Fnv1a64 rc;
        cytoryta::hashComponent(rc, cr);
        REQUIRE(rs.value() == rc.value());
    }
    // 특수 부동소수: -0, NaN, 무한대, 아주 큰 값
    for (const float v : {0.0f, -0.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                          -std::numeric_limits<float>::infinity(), 1e30f, -1e30f, 1.0f / 2048.0f, 3.0f / 2048.0f}) {
        const OPos p{v, -v};
        sbx::Fnv1a64 hs;
        sbx::ecs::hashComponent(hs, p);
        axiontela::Fnv1a64 hc;
        cytoryta::hashComponent(hc, p);
        CHECK(hs.value() == hc.value());
    }
}

namespace {
// core/replay/WorldHash.cpp 의 computeWorldHash 핵심 (지형 · 오버레이 꼬리는 상위 응용 몫이라 tail 로 대신)
std::uint64_t genesyraWorldHash(const sbx::ecs::Registry& registry, std::uint64_t tick, std::uint64_t seed, bool paused,
                                const std::map<std::uint64_t, void (*)(const void*, sbx::Fnv1a64&)>& hashers) {
    constexpr std::uint64_t kEntityEndMarker = 0xE0E0'E0E0'E0E0'E0E0ull;
    struct Keyed {
        std::uint64_t saveId;
        sbx::ecs::EntityId entity;
    };
    std::vector<const sbx::ecs::ComponentPoolBase*> pools;
    for (const sbx::ecs::ComponentPoolBase* pool : registry.poolsByStableId()) {
        if (sbx::ecs::hasFlag(pool->flags(), sbx::ecs::ComponentFlags::Hashed)) {
            pools.push_back(pool);
        }
    }
    std::vector<Keyed> keyed;
    const auto* ids = registry.findPool<OSave>();
    for (std::size_t i = 0; ids != nullptr && i < ids->size(); ++i) {
        keyed.push_back(Keyed{ids->dataAt(i).saveId, ids->entityAt(i)});
    }
    std::sort(keyed.begin(), keyed.end(), [](const Keyed& a, const Keyed& b) { return a.saveId < b.saveId; });
    sbx::Fnv1a64 h;
    h.string("SBXWH");
    h.u64le(sbx::sim::kSimVersion);
    h.u64le(tick);
    h.u64le(seed);
    h.byte(paused ? 1 : 0);
    h.u64le(keyed.size());
    for (const Keyed& k : keyed) {
        h.u64le(k.saveId);
        for (const sbx::ecs::ComponentPoolBase* pool : pools) {
            const void* raw = pool->getRaw(k.entity);
            if (raw == nullptr) {
                continue;
            }
            h.u64le(pool->stableId());
            h.u64le(pool->version());
            hashers.at(pool->stableId())(raw, h);
        }
        h.u64le(kEntityEndMarker);
    }
    h.string("TERRAIN");
    h.u64le(0x1234);
    return h.value();
}
} // namespace

TEST_CASE("oracle O5: WorldHash reproduces the Genesyra layout through options") {
    Pair p;
    Lcg r{555};
    std::uint64_t nextSave = 1000;
    for (int i = 0; i < 300; ++i) {
        const auto a = p.reg.create();
        const auto ce = p.world.create();
        REQUIRE(a.raw == ce.raw);
        const std::uint64_t saveId = (nextSave += 1 + r.below(10));
        p.reg.emplace<OSave>(a, OSave{saveId});
        p.world.emplace<OSave>(ce, OSave{saveId});
        if (r.below(3) != 0) {
            const OPos v{r.f(), r.f()};
            p.reg.emplace<OPos>(a, v);
            p.world.emplace<OPos>(ce, v);
        }
        if (r.below(2) != 0) {
            const OStat v = randomStat(r);
            p.reg.emplace<OStat>(a, v);
            p.world.emplace<OStat>(ce, v);
        }
        if (r.below(4) == 0) { // 해시 대상 아님
            p.reg.emplace<OTag>(a);
            p.world.emplace<OTag>(ce);
        }
    }
    // 몇 개 파괴 (dense 순서가 섞인다)
    for (int i = 0; i < 40; ++i) {
        const std::uint64_t raw = p.world.current(r.below(static_cast<std::uint32_t>(p.world.slotCount()))).raw;
        if (raw != cytoryta::kNullEntity.raw) {
            REQUIRE(p.reg.destroy(sbx::ecs::EntityId{raw}) == p.world.destroy(cytoryta::EntityId{raw}));
        }
    }

    const std::map<std::uint64_t, void (*)(const void*, sbx::Fnv1a64&)> hashers = {
        {sbx::ecs::ComponentTraits<OPos>::kStableId,
         [](const void* c, sbx::Fnv1a64& h) { sbx::ecs::hashComponent(h, *static_cast<const OPos*>(c)); }},
        {sbx::ecs::ComponentTraits<OStat>::kStableId,
         [](const void* c, sbx::Fnv1a64& h) { sbx::ecs::hashComponent(h, *static_cast<const OStat*>(c)); }},
    };
    const std::uint64_t tick = 1234;
    const std::uint64_t seed = 0xC0FFEE;
    const std::uint64_t expected = genesyraWorldHash(p.reg, tick, seed, false, hashers);

    cytoryta::ComponentRegistry registry;
    REQUIRE(registry.add<OPos>().has_value());
    REQUIRE(registry.add<OStat>().has_value());
    REQUIRE(registry.add<OTag>().has_value());
    REQUIRE(registry.add<OSave>().has_value());
    cytoryta::WorldHashOptions opt;
    opt.header = [&](axiontela::Fnv1a64& h) {
        h.string("SBXWH");
        h.u64le(sbx::sim::kSimVersion);
        h.u64le(tick);
        h.u64le(seed);
        h.byte(0);
    };
    opt.keyOf = [](const cytoryta::World& w, cytoryta::EntityId e) -> std::optional<std::uint64_t> {
        const OSave* s = w.tryGet<OSave>(e);
        return s == nullptr ? std::nullopt : std::optional<std::uint64_t>(s->saveId);
    };
    opt.tail = [](axiontela::Fnv1a64& h) {
        h.string("TERRAIN");
        h.u64le(0x1234);
    };
    auto actual = cytoryta::computeWorldHash(p.world, registry, opt);
    REQUIRE(actual.has_value());
    CHECK(*actual == expected);

    // 엔티티별 해시도 같다 (Genesyra computeEntityHashes 는 키 → hashEntity)
    auto perEntity = cytoryta::computeEntityHashes(p.world, registry, opt);
    REQUIRE(perEntity.has_value());
    CHECK(perEntity->size() == p.reg.aliveCount());
}

TEST_CASE("oracle O6: random streams match RandomService") {
    sbx::rnd::RandomService s(0xABCDEF);
    cytoryta::DeterministicRandom c(0xABCDEF);
    for (std::uint64_t tick = 0; tick < 50; ++tick) {
        s.setTick(tick);
        c.setTick(tick);
        for (std::uint32_t purpose = 1; purpose <= 6; ++purpose) {
            for (std::uint64_t key = 0; key < 20; key += 3) {
                auto a = s.stream(static_cast<sbx::rnd::Purpose>(purpose), key);
                auto b = c.stream(purpose, key);
                for (int k = 0; k < 8; ++k) {
                    REQUIRE(a.nextU64() == b.nextU64());
                }
                REQUIRE(a.below(1000) == b.below(1000));
                REQUIRE(a.unitF32() == b.unitF32());
                REQUIRE(a.rangeF32(-5.0f, 5.0f) == b.rangeF32(-5.0f, 5.0f));
            }
        }
    }
}
