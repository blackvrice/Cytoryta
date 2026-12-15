#include <cytoryta/command/CommandBuffer.hpp>

#include <format>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

DeferredEntity CommandBuffer::create() {
    const DeferredEntity p{m_deferredCount};
    m_commands.push_back(Command{Kind::Create, CommandTarget(p), nullptr});
    ++m_deferredCount; // push_back 이 실패하면 번호를 쓰지 않는다
    return p;
}

void CommandBuffer::destroy(CommandTarget target) {
    m_commands.push_back(Command{Kind::Destroy, target, nullptr});
}

EcsResult<CommandApplyStats> CommandBuffer::apply(World& world, std::vector<EntityId>* resolvedOut) {
    if (world.structureLocked()) {
        return makeEcsError(EcsErrorCode::StructureLocked,
                            "CommandBuffer::apply must run at a sync point (World structure is locked)");
    }
    CommandApplyStats stats;

    // 1. 같은 버퍼 안에서 파괴되는 deferred 엔티티는 상쇄 대상
    std::vector<u8> cancelled(m_deferredCount, 0);
    for (const Command& c : m_commands) {
        if (c.kind == Kind::Destroy && c.target.isDeferred()) {
            cancelled[c.target.deferred().index] = 1;
        }
    }

    // 2. 기록 순서대로 적용
    std::vector<EntityId> resolved(m_deferredCount, kNullEntity);
    const auto resolve = [&](CommandTarget ref) -> EntityId {
        return ref.isDeferred() ? resolved[ref.deferred().index] : ref.entity();
    };

    for (Command& c : m_commands) {
        const bool deferredCancelled = c.target.isDeferred() && cancelled[c.target.deferred().index] != 0;
        switch (c.kind) {
        case Kind::Create:
            if (deferredCancelled) {
                ++stats.cancelled;
            } else {
                const EntityId e = world.create();
                resolved[c.target.deferred().index] = e;
                if (e.valid()) {
                    ++stats.created;
                } else {
                    ++stats.limitFailures;
                }
            }
            break;
        case Kind::Destroy:
            if (deferredCancelled) {
                break; // 생성과 함께 상쇄
            }
            if (world.destroy(resolve(c.target))) {
                ++stats.destroyed;
            } else {
                ++stats.skipped;
            }
            break;
        case Kind::Add:
        case Kind::Remove: {
            if (deferredCancelled) {
                break;
            }
            const EntityId e = resolve(c.target);
            if (!world.alive(e)) {
                logDebug("command", std::format("skipping {} on dead entity {:#x}",
                                                c.kind == Kind::Add ? "add" : "remove", e.raw));
                ++stats.skipped;
                break;
            }
            c.payload->apply(world, e);
            if (c.kind == Kind::Add) {
                ++stats.added;
            } else {
                ++stats.removed;
            }
            break;
        }
        }
    }

    if (resolvedOut != nullptr) {
        *resolvedOut = std::move(resolved);
    }
    clear();
    return stats;
}

void CommandBuffer::mergeFrom(CommandBuffer&& other) {
    if (other.empty()) {
        return;
    }
    const u32 offset = m_deferredCount;
    m_commands.reserve(m_commands.size() + other.m_commands.size());
    for (Command& c : other.m_commands) {
        if (c.target.isDeferred()) {
            c.target = CommandTarget(DeferredEntity{c.target.deferred().index + offset});
        }
        m_commands.push_back(std::move(c));
    }
    m_deferredCount += other.m_deferredCount;
    other.clear();
}

} // namespace cytoryta
