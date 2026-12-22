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
    for (std::array<uint32_t, GD_COUNT> &fallbacks : m_domainFallbacks) {
        fallbacks.fill(UINT32_MAX);
    }
}

MaterialPipelineManager::~MaterialPipelineManager()
{
    jobs().waitFor(m_buildsInFlight, 0);
}

MaterialPipelineKind MaterialPipelineManager::registerPipelineKind(MaterialPipelineDescription description)
{
    struct SourceToBuild {
        uint32_t sourceId;
        uint64_t build;
        std::array<std::string, GP_COUNT> surfaceSources;
    };

    MaterialPipelineKind kind = 0;
    std::vector<SourceToBuild> sourcesToBuild;
    {
        std::unique_lock lock(m_mutex);
        kind = static_cast<MaterialPipelineKind>(m_kinds.size());
        m_kinds.push_back(description);
        const std::vector<SourcePipelines> &sources = m_pipelinesOfSource[description.source];
        for (uint32_t sourceId = 0; sourceId < sources.size(); ++sourceId) {
            const SourcePipelines &source = sources[sourceId];
            if (source.domain == description.domain && !source.surfaceSources[description.graphPass].empty()) {
                sourcesToBuild.push_back({sourceId, source.latestBuild, source.surfaceSources});
            }
        }
    }

    for (SourceToBuild &source : sourcesToBuild) {
        requestBuild(description.source, source.sourceId, source.build, {{kind, description}}, std::move(source.surfaceSources));
    }
    return kind;
}

void MaterialPipelineManager::buildPipelines(GraphId graphId, GraphDomain domain, std::array<std::string, GP_COUNT> surfaceSources)
{
    buildSourcePipelines(MPS_GRAPH, graphId, domain, std::move(surfaceSources));
}

void MaterialPipelineManager::buildGraphSetPipelines(GraphSetId graphSetId, GraphDomain domain,
                                                     std::array<std::string, GP_COUNT> surfaceSources)
{
    buildSourcePipelines(MPS_GRAPH_SET, graphSetId, domain, std::move(surfaceSources));
}

void MaterialPipelineManager::buildSourcePipelines(MaterialPipelineSource source, uint32_t sourceId, GraphDomain domain,
                                                   std::array<std::string, GP_COUNT> surfaceSources)
{
    uint64_t build = 0;
    std::vector<KindToBuild> kinds;
    {
        std::unique_lock lock(m_mutex);
        std::vector<SourcePipelines> &sources = m_pipelinesOfSource[source];
        if (sourceId >= sources.size()) {
            sources.resize(sourceId + 1);
        }
        SourcePipelines &pipelines = sources[sourceId];
        pipelines.domain = domain;
        pipelines.surfaceSources = surfaceSources;
        build = ++pipelines.latestBuild;

        for (MaterialPipelineKind kind = 0; kind < m_kinds.size(); ++kind) {
            if (m_kinds[kind].domain == domain && m_kinds[kind].source == source) {
                kinds.push_back({kind, m_kinds[kind]});
            }
        }
    }

    requestBuild(source, sourceId, build, std::move(kinds), std::move(surfaceSources));
}

void MaterialPipelineManager::requestBuild(MaterialPipelineSource source, uint32_t sourceId, uint64_t build,
                                           std::vector<KindToBuild> kinds, std::array<std::string, GP_COUNT> surfaceSources)
{
    if (kinds.empty()) {
        return;
    }

    m_buildsInFlight.increment();
    JobDeclaration buildJob(
        [this, source, sourceId, build, kinds = std::move(kinds), sources = std::move(surfaceSources)](JobContext &) {
            for (const KindToBuild &kind : kinds) {
                ShaderCompileInfo compileInfo;
                compileInfo.inMemoryIncludes.emplace(std::string(MATERIAL_SURFACE_INCLUDE), sources[kind.description.graphPass]);
                std::unique_ptr<MaterialPipeline> built = kind.description.buildPipeline(std::move(compileInfo));
                if (built == nullptr) {
                    RP_CORE_ERROR("Failed to build pipeline kind {} of {} {}", kind.kind, source == MPS_GRAPH ? "graph" : "graph set",
                                  sourceId);
                    continue;
                }
                publishPipeline(source, sourceId, build, kind.kind, std::move(built));
            }
        },
        JobPriority::NORMAL, QueueAffinity::BACKGROUND, &m_buildsInFlight, "Material pipelines");
    buildJob.stackSize = FiberStackSize::SIZE_512_KB;
    jobs().run(buildJob);
}

void MaterialPipelineManager::publishPipeline(MaterialPipelineSource source, uint32_t sourceId, uint64_t build,
                                              MaterialPipelineKind kind, std::unique_ptr<MaterialPipeline> built)
{
    std::unique_lock lock(m_mutex);
    SourcePipelines &pipelines = m_pipelinesOfSource[source][sourceId];
    // a newer build was requested while this one compiled, so this one is already stale
    if (build != pipelines.latestBuild) {
        return;
    }

    if (kind >= pipelines.pipelineOfKind.size()) {
        pipelines.pipelineOfKind.resize(kind + 1);
    }
    if (pipelines.pipelineOfKind[kind] != nullptr) {
        m_retired.push_back({std::move(pipelines.pipelineOfKind[kind]), UINT64_MAX});
    }
    pipelines.pipelineOfKind[kind] = std::move(built);
}

void MaterialPipelineManager::retirePipelines(GraphId graphId)
{
    retireSourcePipelines(MPS_GRAPH, graphId);
}

void MaterialPipelineManager::retireGraphSetPipelines(GraphSetId graphSetId)
{
    retireSourcePipelines(MPS_GRAPH_SET, graphSetId);
}

void MaterialPipelineManager::retireSourcePipelines(MaterialPipelineSource source, uint32_t sourceId)
{
    std::unique_lock lock(m_mutex);
    std::vector<SourcePipelines> &sources = m_pipelinesOfSource[source];
    if (sourceId >= sources.size()) {
        return;
    }
    SourcePipelines &pipelines = sources[sourceId];
    // a build still compiling was made from the retired sources
    ++pipelines.latestBuild;
    pipelines.surfaceSources = {};
    for (std::unique_ptr<MaterialPipeline> &pipeline : pipelines.pipelineOfKind) {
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
    setSourceFallback(MPS_GRAPH, domain, graphId);
}

void MaterialPipelineManager::setDomainGraphSetFallback(GraphDomain domain, GraphSetId graphSetId)
{
    setSourceFallback(MPS_GRAPH_SET, domain, graphSetId);
}

void MaterialPipelineManager::setSourceFallback(MaterialPipelineSource source, GraphDomain domain, uint32_t sourceId)
{
    std::unique_lock lock(m_mutex);
    RP_ASSERT(sourceId < m_pipelinesOfSource[source].size(), "domain fallback {} needs its pipelines requested first", sourceId);
    m_domainFallbacks[source][domain] = sourceId;
}

PipelineBase *MaterialPipelineManager::findPipeline(MaterialPipelineSource source, uint32_t sourceId, MaterialPipelineKind kind) const
{
    std::shared_lock lock(m_mutex);
    if (kind >= m_kinds.size()) {
        return nullptr;
    }
    RP_ASSERT(m_kinds[kind].source == source, "pipeline kind {} is not built from a {}", kind, source == MPS_GRAPH ? "graph" : "graph set");

    const std::vector<SourcePipelines> &sources = m_pipelinesOfSource[source];
    if (sourceId < sources.size()) {
        const std::vector<std::unique_ptr<MaterialPipeline>> &pipelines = sources[sourceId].pipelineOfKind;
        if (kind < pipelines.size() && pipelines[kind] != nullptr) {
            return pipelines[kind]->pipeline.get();
        }
    }

    uint32_t fallback = m_domainFallbacks[source][m_kinds[kind].domain];
    if (fallback < sources.size()) {
        const std::vector<std::unique_ptr<MaterialPipeline>> &pipelines = sources[fallback].pipelineOfKind;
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
