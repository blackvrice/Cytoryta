#pragma once
// 병렬 작업용 결정론적 CommandBuffer (Command 모듈).
//
// parallelEach / parallelChunks 처럼 여러 Worker 스레드가 동시에 구조 변경 명령을 기록해야 할 때 사용한다.
// 핵심 결정론 규칙:
// - Worker ID 나 완료 순서가 아니라, 호출자가 지정한 논리적 키(logicalOrderKey — 예: 청크 인덱스, 파티션 시작 인덱스)
//   오름차순으로 버퍼를 병합/적용한다.
// - 따라서 Work Stealing 이나 Worker 수(0/1/2/4/8/16) 변화와 무관하게 엔티티 생성 순서와 최종 World 상태가 동일하다.
//
// 사용 예:
//   cytoryta::ParallelCommandBuffer pcmd;
//   world.query<const Position>().parallelEach(&jobs, 256, [&](EntityId e, const Position& p) { ... });
//   // 또는 청크/파티션별로:
//   auto& writer = pcmd.writerFor(chunkIndex);
//   auto ne = writer.create();
//   writer.add<Position>(ne, Position{1, 2});
//   pcmd.mergeInto(ctx.commands); // 또는 pcmd.apply(world);

#include <algorithm>
#include <memory>
#include <mutex>
#include <vector>

#include <cytoryta/command/CommandBuffer.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

class ParallelCommandBuffer {
public:
    ParallelCommandBuffer() = default;
    ParallelCommandBuffer(const ParallelCommandBuffer&) = delete;
    ParallelCommandBuffer& operator=(const ParallelCommandBuffer&) = delete;
    ParallelCommandBuffer(ParallelCommandBuffer&&) = delete;
    ParallelCommandBuffer& operator=(ParallelCommandBuffer&&) = delete;
    ~ParallelCommandBuffer() = default;

    // 논리적 순서 키에 대응하는 전용 CommandBuffer 를 반환한다 (스레드 안전).
    // 서로 다른 스레드가 서로 다른 logicalOrderKey 로 받은 CommandBuffer 는 잠금 없이 병렬 기록할 수 있다.
    [[nodiscard]] CommandBuffer& writerFor(u64 logicalOrderKey) {
        std::lock_guard lock(m_mutex);
        for (auto& slot : m_slots) {
            if (slot->orderKey == logicalOrderKey) {
                return slot->buffer;
            }
        }
        auto slot = std::make_unique<Slot>();
        slot->orderKey = logicalOrderKey;
        CommandBuffer& ref = slot->buffer;
        m_slots.push_back(std::move(slot));
        return ref;
    }

    // 모든 슬롯을 logicalOrderKey 오름차순으로 정렬하여 dst 에 병합하고 내부 버퍼를 비운다 (동기화 지점 전용).
    void mergeInto(CommandBuffer& dst) {
        std::lock_guard lock(m_mutex);
        std::sort(m_slots.begin(), m_slots.end(),
                  [](const std::unique_ptr<Slot>& a, const std::unique_ptr<Slot>& b) {
                      return a->orderKey < b->orderKey;
                  });
        for (auto& slot : m_slots) {
            if (!slot->buffer.empty()) {
                dst.mergeFrom(std::move(slot->buffer));
            }
        }
    }

    // 모든 슬롯을 logicalOrderKey 오름차순으로 World 에 직접 적용한다 (동기화 지점 전용).
    EcsResult<CommandApplyStats> apply(World& world) {
        CommandBuffer merged;
        mergeInto(merged);
        return merged.apply(world);
    }

    [[nodiscard]] usize slotCount() const {
        std::lock_guard lock(m_mutex);
        return m_slots.size();
    }

    [[nodiscard]] usize totalCommandCount() const {
        std::lock_guard lock(m_mutex);
        usize total = 0;
        for (const auto& slot : m_slots) {
            total += slot->buffer.commandCount();
        }
        return total;
    }

    void clear() {
        std::lock_guard lock(m_mutex);
        for (auto& slot : m_slots) {
            slot->buffer.clear();
        }
    }

    // 슬롯 메모리까지 모두 해제
    void reset() {
        std::lock_guard lock(m_mutex);
        m_slots.clear();
    }

private:
    struct Slot {
        u64 orderKey = 0;
        CommandBuffer buffer;
    };

    mutable std::mutex m_mutex;
    std::vector<std::unique_ptr<Slot>> m_slots;
};

using ThreadLocalCommandBuffer = ParallelCommandBuffer;

} // namespace cytoryta
