#include "assets/materials/MaterialPipelineManager.h"

#include "core/jobs/JobSystem.h"
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/rp_assert.h>

#include <mutex>
#include <utility>

namespace Rapture {

MaterialPipelineManager::MaterialPipelineManager()
{
    m_domainFallbacks.fill(INVALID_GRAPH_ID);
}

MaterialPipelineManager::~MaterialPipelineManager()
{
    jobs().waitFor(m_buildsInFlight, 0);
}

MaterialPipelineKind MaterialPipelineManager::registerPipelineKind(MaterialPipelineDescription description)
{
    struct GraphToBuild {
        GraphId graphId;
        uint64_t build;
        std::array<std::string, GP_COUNT> surfaceSources;
    };

    MaterialPipelineKind kind = 0;
    std::vector<GraphToBuild> graphsToBuild;
    {
        std::unique_lock lock(m_mutex);
        kind = static_cast<MaterialPipelineKind>(m_kinds.size());
        m_kinds.push_back(description);
        for (GraphId graphId = 0; graphId < m_graphs.size(); ++graphId) {
            const GraphPipelines &graph = m_graphs[graphId];
            if (graph.domain == description.domain && graph.latestBuild > 0) {
                graphsToBuild.push_back({graphId, graph.latestBuild, graph.surfaceSources});
            }
        }
    }

    for (GraphToBuild &graph : graphsToBuild) {
        requestBuild(graph.graphId, graph.build, {{kind, description}}, std::move(graph.surfaceSources));
    }
    return kind;
}

void MaterialPipelineManager::buildPipelines(GraphId graphId, GraphDomain domain, std::array<std::string, GP_COUNT> surfaceSources)
{
    uint64_t build = 0;
    std::vector<KindToBuild> kinds;
    {
        std::unique_lock lock(m_mutex);
        if (graphId >= m_graphs.size()) {
            m_graphs.resize(graphId + 1);
        }
        GraphPipelines &graph = m_graphs[graphId];
        graph.domain = domain;
        graph.surfaceSources = surfaceSources;
        build = ++graph.latestBuild;

        for (MaterialPipelineKind kind = 0; kind < m_kinds.size(); ++kind) {
            if (m_kinds[kind].domain == domain) {
                kinds.push_back({kind, m_kinds[kind]});
            }
        }
    }

    requestBuild(graphId, build, std::move(kinds), std::move(surfaceSources));
}

void MaterialPipelineManager::requestBuild(GraphId graphId, uint64_t build, std::vector<KindToBuild> kinds,
                                           std::array<std::string, GP_COUNT> surfaceSources)
{
    if (kinds.empty()) {
        return;
    }

    m_buildsInFlight.increment();
    JobDeclaration buildJob(
        [this, graphId, build, kinds = std::move(kinds), sources = std::move(surfaceSources)](JobContext &) {
            for (const KindToBuild &kind : kinds) {
                ShaderCompileInfo compileInfo;
                compileInfo.inMemoryIncludes.emplace(std::string(MATERIAL_SURFACE_INCLUDE), sources[kind.description.graphPass]);
                std::unique_ptr<MaterialPipeline> built = kind.description.buildPipeline(std::move(compileInfo));
                if (built == nullptr) {
                    RP_CORE_ERROR("Failed to build pipeline kind {} of graph {}", kind.kind, graphId);
                    continue;
                }
                publishPipeline(graphId, build, kind.kind, std::move(built));
            }
        },
        JobPriority::NORMAL, QueueAffinity::BACKGROUND, &m_buildsInFlight, "Material pipelines");
    buildJob.stackSize = FiberStackSize::SIZE_512_KB;
    jobs().run(buildJob);
}

void MaterialPipelineManager::publishPipeline(GraphId graphId, uint64_t build, MaterialPipelineKind kind,
                                              std::unique_ptr<MaterialPipeline> built)
{
    std::unique_lock lock(m_mutex);
    GraphPipelines &graph = m_graphs[graphId];
    // a newer build was requested while this one compiled, so this one is already stale
    if (build != graph.latestBuild) {
        return;
    }

    if (kind >= graph.pipelineOfKind.size()) {
        graph.pipelineOfKind.resize(kind + 1);
    }
    if (graph.pipelineOfKind[kind] != nullptr) {
        m_retired.push_back({std::move(graph.pipelineOfKind[kind]), UINT64_MAX});
    }
    graph.pipelineOfKind[kind] = std::move(built);
}

void MaterialPipelineManager::retirePipelines(GraphId graphId)
{
    std::unique_lock lock(m_mutex);
    if (graphId >= m_graphs.size()) {
        return;
    }
    for (std::unique_ptr<MaterialPipeline> &pipeline : m_graphs[graphId].pipelineOfKind) {
        if (pipeline != nullptr) {
            m_retired.push_back({std::move(pipeline), UINT64_MAX});
        }
    }
}

void MaterialPipelineManager::waitForBuilds()
{
    jobs().waitFor(m_buildsInFlight, 0);
}

void MaterialPipelineManager::setDomainFallback(GraphDomain domain, GraphId graphId)
{
    std::unique_lock lock(m_mutex);
    RP_ASSERT(graphId < m_graphs.size(), "domain fallback {} needs its pipelines requested first", graphId);
    m_domainFallbacks[domain] = graphId;
}

PipelineBase *MaterialPipelineManager::findPipeline(GraphId graphId, MaterialPipelineKind kind) const
{
    std::shared_lock lock(m_mutex);
    if (kind >= m_kinds.size()) {
        return nullptr;
    }

    if (graphId < m_graphs.size()) {
        const std::vector<std::unique_ptr<MaterialPipeline>> &pipelines = m_graphs[graphId].pipelineOfKind;
        if (kind < pipelines.size() && pipelines[kind] != nullptr) {
            return pipelines[kind]->pipeline.get();
        }
    }

    GraphId fallback = m_domainFallbacks[m_kinds[kind].domain];
    if (fallback < m_graphs.size()) {
        const std::vector<std::unique_ptr<MaterialPipeline>> &pipelines = m_graphs[fallback].pipelineOfKind;
        if (kind < pipelines.size() && pipelines[kind] != nullptr) {
            return pipelines[kind]->pipeline.get();
        }
    }
    return nullptr;
}

void MaterialPipelineManager::destroyRetiredPipelines(uint64_t frameCount, uint32_t framesInFlight)
{
    std::unique_lock lock(m_mutex);
    // a pipeline replaced since the last sweep may be in the previous frame's commands, so its count starts now
    for (RetiredPipeline &retired : m_retired) {
        if (retired.retiredOnFrame == UINT64_MAX) {
            retired.retiredOnFrame = frameCount;
        }
    }
    std::erase_if(m_retired, [&](const RetiredPipeline &retired) { return frameCount > retired.retiredOnFrame + framesInFlight; });
}

} // namespace Rapture
