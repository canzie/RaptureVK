#ifndef RAPTURE__SURFACE_GRAPH_MANAGER_H
#define RAPTURE__SURFACE_GRAPH_MANAGER_H

#include <cstdint>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <rapture/assets/asset_manager/Asset.h>
#include <vector>

#include <rapture/assets/materials/graph/MaterialGraph.h>
#include <rapture/assets/materials/graph/MaterialGraphCompiler.h>

namespace Rapture {

class ATexture;
class MaterialPipelineManager;

/**
 * @brief The include name a pass shader reads one base material's surface function through
 */
constexpr std::string_view MATERIAL_SURFACE_INCLUDE = "MaterialSurface.glsl";

/**
 * @brief How many graphs can be registered, every graph id is below it
 */
constexpr uint32_t MAX_GRAPHS = 4096;

/**
 * @brief Owns compiled surface graphs and requests their pipelines
 */
class SurfaceGraphManager {
  public:
    /**
     * @brief Create the manager
     * @param pipelines The pipeline manager every compiled graph requests its pipelines from
     */
    explicit SurfaceGraphManager(MaterialPipelineManager &pipelines);

    /**
     * @brief Compile a graph, assign it a graphId and request its pipelines
     * @param graph The authored graph to compile
     * @return The assigned graphId, or INVALID_GRAPH_ID if compilation failed or MAX_GRAPHS graphs are registered
     */
    GraphId registerGraph(const MaterialGraph &graph);

    /**
     * @brief Recompile a graph in place under its existing graphId and request its new pipelines
     * @param graphId The graph to replace
     * @param graph The new authored graph
     * @return True if it recompiled successfully
     */
    bool updateGraph(GraphId graphId, const MaterialGraph &graph);

    /**
     * @brief How many graphs are registered, every registered graph id is below it
     * @return The graph count
     */
    uint32_t getGraphCount() const;

    /**
     * @brief The GLSL of one graph's pass as a single base material: the pass output struct and the graph's function
     * @param graphId The graph to emit
     * @param pass The pass to emit
     * @return The source, or empty if the id is unknown
     */
    std::string getMaterialSurfaceSource(GraphId graphId, GraphPass pass) const;

    /**
     * @brief Default instance pool a graph expects, for seeding a MaterialInstance
     * @param graphId The graph to query
     * @return The compiled defaults, or a zeroed pool if the id is unknown
     */
    GraphInstanceData getDefaults(GraphId graphId) const;

    /**
     * @brief Slot mapping of a graph, for editor writes into the instance pool
     * @param graphId The graph to query
     * @return The slot mapping, or an empty mapping if the id is unknown
     */
    GraphSlotMapping getMapping(GraphId graphId) const;

    /**
     * @brief The parameters a graph exposes, for setting instance values by name
     * @param graphId The graph to query
     * @return The parameters, or empty if the id is unknown
     */
    std::vector<CompiledParameter> getParameters(GraphId graphId) const;

    /**
     * @brief The textures a graph references, to retain alongside a seeded instance
     * @param graphId The graph to query
     * @return The texture references, or empty if the id is unknown
     */
    std::vector<Ref<ATexture>> getTextureRefs(GraphId graphId) const;

  private:
    void requestPipelines(GraphId graphId);

  private:
    mutable std::shared_mutex m_mutex;
    std::vector<CompileResult> m_graphs;
    MaterialGraphCompiler m_compiler;
    MaterialPipelineManager &m_pipelines;
};

} // namespace Rapture

#endif // RAPTURE__SURFACE_GRAPH_MANAGER_H
