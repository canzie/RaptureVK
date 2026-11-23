#ifndef RAPTURE__MATERIAL_PIPELINE_MANAGER_H
#define RAPTURE__MATERIAL_PIPELINE_MANAGER_H

#include "core/jobs/Counter.h"
#include <rapture/assets/materials/graph/GraphDomain.h>
#include <rapture/gpu/pipelines/GraphicsPipeline.h>
#include <rapture/gpu/shaders/Shader.h>

#include <array>
#include <cstdint>
#include <memory>
#include <shared_mutex>
#include <string>
#include <vector>

namespace Rapture {

/**
 * @brief The raster pipelines a base material is drawn with
 */
enum MaterialRasterPipeline {
    MRP_GBUFFER,
    MRP_SKINNED_GBUFFER,
    MRP_TERRAIN_GBUFFER,
    MRP_COUNT
};

/**
 * @brief One base material's raster pipeline and the shader it is built from
 */
struct MaterialPipeline {
    std::unique_ptr<Shader> shader;
    std::unique_ptr<GraphicsPipeline> pipeline;
};

/**
 * @brief Owns the raster pipelines of every base material
 */
class MaterialPipelineManager {
  public:
    MaterialPipelineManager();
    ~MaterialPipelineManager();

    MaterialPipelineManager(const MaterialPipelineManager &) = delete;
    MaterialPipelineManager &operator=(const MaterialPipelineManager &) = delete;

    /**
     * @brief Build a graph's raster pipelines in the background, replacing its current ones once they are ready
     * @param graphId The graph the pipelines belong to
     * @param domain The graph's domain, which decides the pipelines it gets
     * @param gbufferSurfaceSource The graph's G-buffer pass as one base material's surface source
     */
    void buildRasterPipelines(GraphId graphId, GraphDomain domain, std::string gbufferSurfaceSource);

    /**
     * @brief Stop drawing a graph with its current pipelines, so it draws with its domain fallback until a new build is ready
     * @param graphId The graph whose pipelines no longer match its instances' data
     */
    void retirePipelines(GraphId graphId);

    /**
     * @brief Make a graph the one its domain draws with while another graph's pipelines are not built yet
     *
     * Blocks until every requested build is done, so it is for the main thread only.
     * @param domain The domain to set the fallback of
     * @param graphId The graph to draw with
     */
    void setDomainFallback(GraphDomain domain, GraphId graphId);

    /**
     * @brief The pipeline a graph draws with, its domain fallback's while its own is not built yet
     * @param graphId The graph to draw, INVALID_GRAPH_ID for the domain fallback
     * @param which The raster pipeline to get
     * @return The pipeline, valid until it is replaced and every frame in flight has finished, or null when neither the
     * graph nor its fallback has one
     */
    const MaterialPipeline *getPipeline(GraphId graphId, MaterialRasterPipeline which) const;

    /**
     * @brief Destroy the replaced pipelines no frame in flight can still use
     * @param frameCount The application's monotonic frame count
     * @param framesInFlight How many frames can be in flight at once
     */
    void destroyRetiredPipelines(uint64_t frameCount, uint32_t framesInFlight);

  private:
    using RasterPipelines = std::array<std::unique_ptr<MaterialPipeline>, MRP_COUNT>;

    struct GraphPipelines {
        RasterPipelines pipelines;
        uint64_t latestBuild = 0;
    };

    struct RetiredPipeline {
        std::unique_ptr<MaterialPipeline> pipeline;
        uint64_t retiredOnFrame = UINT64_MAX;
    };

    void publishPipelines(GraphId graphId, uint64_t build, RasterPipelines built);

  private:
    mutable std::shared_mutex m_mutex;
    std::vector<GraphPipelines> m_graphs;
    std::array<GraphId, GD_COUNT> m_domainFallbacks;
    std::vector<RetiredPipeline> m_retired;
    Counter m_buildsInFlight;
};

} // namespace Rapture

#endif // RAPTURE__MATERIAL_PIPELINE_MANAGER_H
