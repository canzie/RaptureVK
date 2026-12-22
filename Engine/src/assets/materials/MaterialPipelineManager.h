#ifndef RAPTURE__MATERIAL_PIPELINE_MANAGER_H
#define RAPTURE__MATERIAL_PIPELINE_MANAGER_H

#include "core/jobs/Counter.h"
#include <rapture/assets/materials/graph/GraphDomain.h>
#include <rapture/gpu/pipelines/Pipeline.h>
#include <rapture/gpu/shaders/Shader.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <shared_mutex>
#include <string>
#include <vector>

namespace Rapture {

/**
 * @brief Identifies one registered kind of material pipeline
 */
using MaterialPipelineKind = uint32_t;

constexpr MaterialPipelineKind INVALID_MATERIAL_PIPELINE_KIND = UINT32_MAX;

/**
 * @brief What a kind of material pipeline is built around: one graph, or a set of graphs it switches between
 */
enum MaterialPipelineSource {
    MPS_GRAPH,
    MPS_GRAPH_SET,
    MPS_COUNT
};

/**
 * @brief One base material's pipeline of one kind and the shader it is built from
 */
struct MaterialPipeline {
    std::unique_ptr<Shader> shader;
    std::unique_ptr<PipelineBase> pipeline;
};

/**
 * @brief A pipeline every graph or every graph set of a domain gets, built around its surface function
 */
struct MaterialPipelineDescription {
    GraphDomain domain;
    GraphPass graphPass; // the pass whose surface function the shader includes
    MaterialPipelineSource source;
    /**
     * Builds the pipeline from compile settings that already carry the surface function as MATERIAL_SURFACE_INCLUDE,
     * returns null when it fails. Runs on a background job.
     */
    std::function<std::unique_ptr<MaterialPipeline>(ShaderCompileInfo compileInfo)> buildPipeline;
};

/**
 * @brief Owns every graph's and every graph set's pipeline of every registered kind
 */
class MaterialPipelineManager {
  public:
    MaterialPipelineManager();
    ~MaterialPipelineManager();

    MaterialPipelineManager(const MaterialPipelineManager &) = delete;
    MaterialPipelineManager &operator=(const MaterialPipelineManager &) = delete;

    /**
     * @brief Register a kind of pipeline, building it in the background for every graph or graph set of its domain
     * @param description What the pipeline is built from
     * @return The kind, to get the pipelines with
     */
    MaterialPipelineKind registerPipelineKind(MaterialPipelineDescription description);

    /**
     * @brief Build every pipeline kind of a graph's domain in the background, replacing its current pipelines once ready
     * @param graphId The graph the pipelines belong to
     * @param domain The graph's domain
     * @param surfaceSources The graph's surface source of every pass
     */
    void buildPipelines(GraphId graphId, GraphDomain domain, std::array<std::string, GP_COUNT> surfaceSources);

    /**
     * @brief Build every graph set pipeline kind of a domain for one set in the background, replacing its current
     * pipelines once ready
     * @param graphSetId The graph set the pipelines belong to
     * @param domain The domain of every graph in the set
     * @param surfaceSources The set's switching surface source of every pass
     */
    void buildGraphSetPipelines(GraphSetId graphSetId, GraphDomain domain, std::array<std::string, GP_COUNT> surfaceSources);

    /**
     * @brief Stop using a graph's current pipelines, so it uses its domain fallback's until a new build is ready
     * @param graphId The graph whose pipelines no longer match its instances' data
     */
    void retirePipelines(GraphId graphId);

    /**
     * @brief Stop using a graph set's current pipelines, so it uses its domain fallback set's until a new build is ready
     * @param graphSetId The graph set whose pipelines no longer match its graphs' instance data
     */
    void retireGraphSetPipelines(GraphSetId graphSetId);

    /**
     * @brief Block until every requested build is done, for the main thread only
     */
    void waitForBuilds();

    /**
     * @brief Make a graph the one its domain uses while another graph's pipelines are not built yet
     * @param domain The domain to set the fallback of
     * @param graphId The graph to use
     */
    void setDomainFallback(GraphDomain domain, GraphId graphId);

    /**
     * @brief Make a graph set the one its domain uses while another graph set's pipelines are not built yet
     * @param domain The domain to set the fallback of
     * @param graphSetId The graph set to use
     */
    void setDomainGraphSetFallback(GraphDomain domain, GraphSetId graphSetId);

    /**
     * @brief The pipeline of a kind a graph uses, its kind's domain fallback's while its own is not built yet
     * @tparam PipelineType The pipeline type the kind builds
     * @param graphId The graph, INVALID_GRAPH_ID for the domain fallback
     * @param kind A kind built from one graph
     * @return The pipeline, valid until it is replaced and every frame in flight has finished, or null when neither the
     * graph nor its fallback has one
     */
    template <typename PipelineType> PipelineType *getPipeline(GraphId graphId, MaterialPipelineKind kind) const
    {
        PipelineBase *pipeline = findPipeline(MPS_GRAPH, graphId, kind);
        return pipeline != nullptr ? static_cast<PipelineType *>(pipeline) : nullptr;
    }

    /**
     * @brief The pipeline of a kind a graph set uses, its kind's domain fallback set's while its own is not built yet
     * @tparam PipelineType The pipeline type the kind builds
     * @param graphSetId The graph set, INVALID_GRAPH_SET_ID for the domain fallback set
     * @param kind A kind built from a graph set
     * @return The pipeline, valid until it is replaced and every frame in flight has finished, or null when neither the
     * graph set nor its fallback has one
     */
    template <typename PipelineType> PipelineType *getGraphSetPipeline(GraphSetId graphSetId, MaterialPipelineKind kind) const
    {
        PipelineBase *pipeline = findPipeline(MPS_GRAPH_SET, graphSetId, kind);
        return pipeline != nullptr ? static_cast<PipelineType *>(pipeline) : nullptr;
    }

    /**
     * @brief Destroy the replaced pipelines no frame in flight can still use
     * @param frameCount The application's monotonic frame count
     * @param framesInFlight How many frames can be in flight at once
     */
    void destroyRetiredPipelines(uint64_t frameCount, uint32_t framesInFlight);

  private:
    // The pipelines of one graph or one graph set, the id it is stored under is its graph or graph set id
    struct SourcePipelines {
        GraphDomain domain = GD_SURFACE;
        std::array<std::string, GP_COUNT> surfaceSources;
        std::vector<std::unique_ptr<MaterialPipeline>> pipelineOfKind;
        uint64_t latestBuild = 0;
    };

    struct KindToBuild {
        MaterialPipelineKind kind;
        MaterialPipelineDescription description;
    };

    struct RetiredPipeline {
        std::unique_ptr<MaterialPipeline> pipeline;
        uint64_t retiredOnFrame;
    };

    PipelineBase *findPipeline(MaterialPipelineSource source, uint32_t sourceId, MaterialPipelineKind kind) const;
    void buildSourcePipelines(MaterialPipelineSource source, uint32_t sourceId, GraphDomain domain,
                              std::array<std::string, GP_COUNT> surfaceSources);
    void retireSourcePipelines(MaterialPipelineSource source, uint32_t sourceId);
    void setSourceFallback(MaterialPipelineSource source, GraphDomain domain, uint32_t sourceId);
    void requestBuild(MaterialPipelineSource source, uint32_t sourceId, uint64_t build, std::vector<KindToBuild> kinds,
                      std::array<std::string, GP_COUNT> surfaceSources);
    void publishPipeline(MaterialPipelineSource source, uint32_t sourceId, uint64_t build, MaterialPipelineKind kind,
                         std::unique_ptr<MaterialPipeline> built);

  private:
    mutable std::shared_mutex m_mutex;
    std::vector<MaterialPipelineDescription> m_kinds;
    std::array<std::vector<SourcePipelines>, MPS_COUNT> m_pipelinesOfSource;
    std::array<std::array<uint32_t, GD_COUNT>, MPS_COUNT> m_domainFallbacks;
    std::vector<RetiredPipeline> m_retired;
    Counter m_buildsInFlight;
};

} // namespace Rapture

#endif // RAPTURE__MATERIAL_PIPELINE_MANAGER_H
