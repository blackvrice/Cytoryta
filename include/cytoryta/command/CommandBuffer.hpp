#pragma once
// 구조 변경 지연 버퍼 (Command 모듈). 출처: Genesyra core/ecs/EntityCommandBuffer — 같은 적용 순서 · 상쇄 · 건너뛰기 규칙.
//
//   cytoryta::CommandBuffer commands;
//   auto entity = commands.create();                 // DeferredEntity (이 버퍼 안에서만 유효)
//   commands.add<Position>(entity, Position{10, 20});
//   commands.destroy(victim);
//   …  (System 순회가 끝난 뒤, 동기화 지점에서)
//   auto stats = world.apply(commands);              // == commands.apply(world)
//   if (!stats) { ... stats.error() ... }
//
// 규칙 (적용 순서 · 실패 처리 정책)
// - 적용 순서 = 기록 순서. 여러 버퍼는 Scheduler 가 System 실행 순서대로 적용한다 → Worker 수 · 작업 완료 순서와 무관 (결정론).
// - DeferredEntity 는 그 버퍼 안에서만 유효하다. apply 에서 실제 EntityId 로 바뀐다 (resolvedOut).
// - 같은 버퍼에서 만들고 파괴한 엔티티는 상쇄된다 — 만들어지지도, 파괴 로그에 남지도 않는다 (cancelled).
// - 이미 죽은 엔티티 destroy → 무시 (skipped). 두 System 이 같은 엔티티를 죽일 수 있다.
// - 죽은 엔티티에 add/set/remove/enable/disable → 무시 (skipped) + Debug 로그.
// - add = set = "있으면 교체" (emplaceOrReplace).
// - 엔티티 한도에 걸린 create → 그 DeferredEntity 는 null 로 해석되고, 그것을 대상으로 한 이후 명령은 skipped (limitFailures++).
// - World 가 구조 잠금 중이면 아무것도 적용하지 않고 StructureLocked 오류 (버퍼는 그대로 남는다).
// - 성공하면 버퍼를 비운다.
// 스레드 안전: 버퍼 하나는 한 스레드가 기록한다. 병렬 System 은 System 마다 자기 버퍼를 쓴다 (Scheduler 가 준다).
// [Genesyra 와 같은 한계] 명령마다 힙 할당이 하나 있다. 측정에서 병목이면 선형 아레나로 바꾼다 (docs/PERFORMANCE.md).

#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include <cytoryta/base/Error.hpp>
#include <cytoryta/component/Component.hpp>
#include <cytoryta/entity/EntityId.hpp>
#include <cytoryta/world/World.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

struct DeferredEntity {
    u32 index = 0;
    friend constexpr bool operator==(DeferredEntity, DeferredEntity) noexcept = default;
};
using PendingEntity = DeferredEntity; // Genesyra 이름

// EntityId 또는 DeferredEntity
class CommandTarget {
public:
    constexpr CommandTarget(EntityId e) noexcept : m_value(e.raw), m_deferred(false) {} // NOLINT(google-explicit-constructor)
    constexpr CommandTarget(DeferredEntity p) noexcept // NOLINT(google-explicit-constructor)
        : m_value(p.index), m_deferred(true) {}
    [[nodiscard]] constexpr bool isDeferred() const noexcept { return m_deferred; }
    [[nodiscard]] constexpr EntityId entity() const noexcept { return EntityId{m_value}; }
    [[nodiscard]] constexpr DeferredEntity deferred() const noexcept { return DeferredEntity{static_cast<u32>(m_value)}; }

private:
    u64 m_value;
    bool m_deferred;
};

struct CommandApplyStats {
    usize created = 0;
    usize destroyed = 0;
    usize added = 0;   // add/set (교체 포함)
    usize removed = 0;
    usize cancelled = 0;     // 같은 버퍼 안에서 생성→파괴되어 상쇄된 엔티티
    usize skipped = 0;       // 죽은 대상에 대한 명령
    usize limitFailures = 0; // 엔티티 한도로 만들지 못한 create

    CommandApplyStats& operator+=(const CommandApplyStats& o) noexcept {
        created += o.created;
        destroyed += o.destroyed;
        added += o.added;
        removed += o.removed;
        cancelled += o.cancelled;
        skipped += o.skipped;
        limitFailures += o.limitFailures;
        return *this;
    }
};

class CommandBuffer {
public:
    CommandBuffer() = default;
    CommandBuffer(CommandBuffer&&) noexcept = default;
    CommandBuffer& operator=(CommandBuffer&&) noexcept = default;
    CommandBuffer(const CommandBuffer&) = delete;
    CommandBuffer& operator=(const CommandBuffer&) = delete;
    ~CommandBuffer() = default;

    [[nodiscard]] DeferredEntity create();
    [[nodiscard]] DeferredEntity createEmpty() { return create(); } // Genesyra 이름
    void destroy(CommandTarget target);

    template <Component T>
    void add(CommandTarget target, T value) {
        m_commands.push_back(Command{Kind::Add, target, std::make_unique<AddPayload<T>>(std::move(value))});
    }
    template <Component T>
    void set(CommandTarget target, T value) {
        add<T>(target, std::move(value));
    }
    template <Component T>
    void emplace(CommandTarget target, T value) { // Genesyra 이름
        add<T>(target, std::move(value));
    }
    template <Component T>
    void remove(CommandTarget target) {
        m_commands.push_back(Command{Kind::Remove, target, std::make_unique<RemovePayload<T>>()});
    }

    // 기록된 명령을 적용하고 비운다. resolvedOut 이 주어지면 DeferredEntity.index 순으로 실제 EntityId 를 적는다
    // (상쇄 · 한도 실패는 kNullEntity).
    EcsResult<CommandApplyStats> apply(World& world, std::vector<EntityId>* resolvedOut = nullptr);

    // other 의 명령들을 이 버퍼 뒤에 병합한다 (other 의 DeferredEntity 인덱스를 자동 리매핑).
    void mergeFrom(CommandBuffer&& other);

    [[nodiscard]] bool empty() const noexcept { return m_commands.empty(); }
    [[nodiscard]] usize commandCount() const noexcept { return m_commands.size(); }
    [[nodiscard]] usize deferredCount() const noexcept { return m_deferredCount; }
    void clear() noexcept {
        m_commands.clear();
        m_deferredCount = 0;
    }

private:
    enum class Kind : u8 { Create, Destroy, Add, Remove };

    struct Payload {
        Payload() = default;
        Payload(const Payload&) = delete;
        Payload& operator=(const Payload&) = delete;
        virtual ~Payload() = default;
        virtual void apply(World& w, EntityId e) = 0;
    };
    template <class T>
    struct AddPayload final : Payload {
        explicit AddPayload(T v) : value(std::move(v)) {}
        void apply(World& w, EntityId e) override { w.emplaceOrReplace<T>(e, std::move(value)); }
        T value;
    };
    template <class T>
    struct RemovePayload final : Payload {
        void apply(World& w, EntityId e) override { w.remove<T>(e); }
    };

    struct Command {
        Kind kind;
        CommandTarget target;
        std::unique_ptr<Payload> payload;
    };

    std::vector<Command> m_commands;
    u32 m_deferredCount = 0;
};

using EntityCommandBuffer = CommandBuffer; // Genesyra 이름

} // namespace cytoryta
