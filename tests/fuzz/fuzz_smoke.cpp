// 결정적 퍼즈 스모크: 무작위 연산 시퀀스를 World 와 단순한 참조 모델 (std::map) 에 같이 적용하고 비교한다.
//   CytorytaFuzzSmoke [반복 수=20000] [시드=1]
// libFuzzer 가 없어도 CI 에서 돈다. 실패하면 시드 · 단계를 출력하고 1 을 돌려준다.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <vector>

#include <cytoryta/command/CommandBuffer.hpp>
#include <cytoryta/world/World.hpp>

#include "support/TestComponents.hpp"

using namespace cytoryta;
using namespace cytest;

namespace {

struct ModelEntity {
    std::optional<Position> position;
    std::optional<Health> health;
    bool dead = false;
};

struct Rng {
    u64 s;
    u32 below(u32 n) {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        return n == 0 ? 0 : static_cast<u32>((s >> 33) % n);
    }
};

int fail(u64 seed, int step, const char* what) {
    std::fprintf(stderr, "fuzz_smoke: seed=%llu step=%d: %s\n", static_cast<unsigned long long>(seed), step, what);
    return 1;
}

bool same(const World& w, const std::map<u64, ModelEntity>& model) {
    if (w.aliveCount() != model.size()) {
        return false;
    }
    usize positions = 0;
    usize healths = 0;
    usize deads = 0;
    for (const auto& [raw, m] : model) {
        const EntityId e{raw};
        if (!w.alive(e)) {
            return false;
        }
        const Position* p = w.tryGet<Position>(e);
        const Health* h = w.tryGet<Health>(e);
        if (m.position.has_value() != (p != nullptr) || (p != nullptr && !(*p == *m.position))) {
            return false;
        }
        if (m.health.has_value() != (h != nullptr) || (h != nullptr && !(*h == *m.health))) {
            return false;
        }
        if (m.dead != w.has<Dead>(e)) {
            return false;
        }
        positions += m.position ? 1u : 0u;
        healths += m.health ? 1u : 0u;
        deads += m.dead ? 1u : 0u;
    }
    return w.count<Position>() == positions && w.count<Health>() == healths && w.count<Dead>() == deads &&
           w.query<const Position, const Health>().without<Dead>().count() ==
               static_cast<usize>(std::count_if(model.begin(), model.end(), [](const auto& kv) {
                   return kv.second.position && kv.second.health && !kv.second.dead;
               }));
}

} // namespace

int main(int argc, char** argv) {
    const int iterations = argc > 1 ? std::atoi(argv[1]) : 20000;
    const u64 seed = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1;
    Rng rng{seed};
    World w;
    std::map<u64, ModelEntity> model;
    std::vector<EntityId> handles; // 죽은 핸들도 남겨 둔다 (stale 접근 시험)

    for (int step = 0; step < iterations; ++step) {
        const u32 op = rng.below(10);
        const EntityId pick = handles.empty() ? kNullEntity : handles[rng.below(static_cast<u32>(handles.size()))];
        const bool pickAlive = model.contains(pick.raw);
        switch (op) {
        case 0:
        case 1: {
            const EntityId e = w.create();
            model[e.raw] = {};
            handles.push_back(e);
            break;
        }
        case 2:
            if (w.destroy(pick) != pickAlive) {
                return fail(seed, step, "destroy result");
            }
            model.erase(pick.raw);
            break;
        case 3:
            if (pickAlive) {
                const Position p{static_cast<f32>(rng.below(100)), static_cast<f32>(step)};
                w.emplaceOrReplace<Position>(pick, p);
                model[pick.raw].position = p;
            } else if (w.tryAdd<Position>(pick).has_value()) {
                return fail(seed, step, "add to dead entity succeeded");
            }
            break;
        case 4: {
            const Health h{static_cast<i32>(rng.below(1000))};
            const bool ok = w.tryAdd<Health>(pick, h).has_value();
            const bool expect = pickAlive && !model[pick.raw].health.has_value();
            if (!pickAlive) {
                model.erase(pick.raw);
            }
            if (ok != expect) {
                return fail(seed, step, "tryAdd<Health> result");
            }
            if (ok) {
                model[pick.raw].health = h;
            }
            break;
        }
        case 5:
            if (pickAlive) {
                w.remove<Position>(pick);
                model[pick.raw].position.reset();
            }
            break;
        case 6:
            if (pickAlive) {
                if (rng.below(2) == 0) {
                    w.emplaceOrReplace<Dead>(pick);
                    model[pick.raw].dead = true;
                } else {
                    w.remove<Dead>(pick);
                    model[pick.raw].dead = false;
                }
            }
            break;
        case 7: { // 명령 버퍼: 생성 + 파괴 + 상쇄
            CommandBuffer cb;
            const DeferredEntity a = cb.create();
            cb.add(a, Health{7});
            const DeferredEntity b = cb.create();
            cb.add(b, Position{1, 1});
            cb.destroy(b);
            if (pickAlive) {
                cb.destroy(pick);
            }
            std::vector<EntityId> resolved;
            auto r = cb.apply(w, &resolved);
            if (!r || r->cancelled != 1 || r->created != 1) {
                return fail(seed, step, "command buffer stats");
            }
            model[resolved[0].raw] = ModelEntity{std::nullopt, Health{7}, false};
            handles.push_back(resolved[0]);
            if (pickAlive) {
                model.erase(pick.raw);
            }
            break;
        }
        case 8:
            if (pickAlive && model[pick.raw].health) {
                w.write<Health>(pick).value += 1;
                model[pick.raw].health->value += 1;
            }
            break;
        default:
            w.query<Health>().without<Dead>().each([&](EntityId e, Health& h) {
                h.value -= 1;
                model[e.raw].health->value -= 1;
            });
            break;
        }
        if (handles.size() > 4096) {
            handles.erase(handles.begin(), handles.begin() + 2048);
        }
        if (step % 97 == 0 || step + 1 == iterations) {
            if (!same(w, model)) {
                return fail(seed, step, "world differs from model");
            }
            if (!w.validate()) {
                return fail(seed, step, "World::validate failed");
            }
        }
    }
    std::printf("fuzz_smoke: %d steps OK (seed %llu, alive %zu)\n", iterations, static_cast<unsigned long long>(seed),
                w.aliveCount());
    return 0;
}
