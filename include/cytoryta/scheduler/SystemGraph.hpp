#pragma once
// System 의존성 그래프 (Scheduler 모듈).
// 명시적 before/after 의존성, Phase 경계, 그리고 AccessSet 충돌 분석(Read/Write Hazard)을 결합한 DAG 를 표현한다.
// 실제 병렬 실행은 Axiontela TaskGraph 가 담당하고, SystemGraph 는 ECS 실행 계획과 진단 정보를 제공한다.

#include <string_view>
#include <vector>

#include <cytoryta/base/Types.hpp>
#include <cytoryta/system/System.hpp>

namespace cytoryta::inline CYTORYTA_ABI_NAMESPACE {

enum class SystemDependencyKind : u8 {
    Explicit = 0,     // 사용자가 선언한 before/after
    AccessHazard = 1, // AccessSet 읽기/쓰기 또는 Exclusive 충돌로 자동 추가된 의존성
};

struct SystemGraphNode {
    usize executionIndex = 0; // 결정론적 실행 순서 인덱스
    SystemId systemId = kInvalidSystemId;
    std::string_view name;
    PhaseId phase = 0;
    bool exclusive = false;
    u32 level = 0; // 같은 Phase 내 위상 깊이 (같은 level 의 노드는 서로 충돌 없이 병렬 실행 가능)
};

struct SystemGraphEdge {
    usize fromExecutionIndex = 0;
    usize toExecutionIndex = 0;
    SystemDependencyKind kind = SystemDependencyKind::Explicit;
};

struct SystemPhaseBatch {
    PhaseId phase = 0;
    usize beginExecutionIndex = 0; // [begin, end) 범위
    usize endExecutionIndex = 0;
    u32 maxParallelism = 1; // 이 Phase 안에서 동시에 실행 가능한 최대 System 수
};

class SystemGraph {
public:
    [[nodiscard]] const std::vector<SystemGraphNode>& nodes() const noexcept { return m_nodes; }
    [[nodiscard]] const std::vector<SystemGraphEdge>& edges() const noexcept { return m_edges; }
    [[nodiscard]] const std::vector<SystemPhaseBatch>& phases() const noexcept { return m_phases; }
    [[nodiscard]] bool empty() const noexcept { return m_nodes.empty(); }
    [[nodiscard]] usize nodeCount() const noexcept { return m_nodes.size(); }
    [[nodiscard]] usize edgeCount() const noexcept { return m_edges.size(); }

    void clear() noexcept {
        m_nodes.clear();
        m_edges.clear();
        m_phases.clear();
    }

private:
    friend class Scheduler;

    std::vector<SystemGraphNode> m_nodes;
    std::vector<SystemGraphEdge> m_edges;
    std::vector<SystemPhaseBatch> m_phases;
};

} // namespace cytoryta
