#ifndef RAPTURE__SURFACE_GRAPH_MANAGER_H
#define RAPTURE__SURFACE_GRAPH_MANAGER_H

#include <cstdint>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <rapture/assets/asset_manager/Asset.h>
#include <vector>

#include <rapture/assets/materials/graph/MaterialGraph.h>
#include <rapture/assets/materials/graph/MaterialGraphCompiler.h>
#include <rapture/assets/textures/ATexture.h>

namespace Rapture {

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
 * @brief Owns compiled surface graphs and the graph sets one pipeline switches between, and requests their pipelines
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
     * @param diagnostics Receives everything there is to say about the graph
     * @return The assigned graphId, or INVALID_GRAPH_ID if compilation failed or MAX_GRAPHS graphs are registered
     */
    GraphId registerGraph(const MaterialGraph &graph, std::vector<GraphDiagnostic> &diagnostics);

    /**
     * @brief Recompile a graph in place under its existing graphId and request its new pipelines
     * @param graphId The graph to replace
     * @param graph The new authored graph
     * @param diagnostics Receives everything there is to say about the graph
     * @return True if it recompiled successfully
     */
    bool updateGraph(GraphId graphId, const MaterialGraph &graph, std::vector<GraphDiagnostic> &diagnostics);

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
     * @brief The GLSL of one pass switching between several graphs: the pass output struct, every graph's function, and
     * the pass function taking the graph id to run
     * @param graphIds The graphs to emit, an id outside them runs the last one
     * @param pass The pass to emit
     * @return The source, or empty if any id is unknown or there are none
     */
    std::string getMaterialSurfaceSwitchSource(std::span<const GraphId> graphIds, GraphPass pass) const;

    /**
     * @brief Create an empty graph set, which has no pipelines until it has graphs
     * @return The graph set id
     */
    GraphSetId createGraphSet();

    /**
     * @brief Change the graphs of a set and request its pipelines when they differ
     * @param graphSetId The graph set to change
     * @param graphIds The graphs, all of one domain, in any order and with repeats
     */
    void setGraphSetMembers(GraphSetId graphSetId, std::vector<GraphId> graphIds);

    /**
     * @brief Destroy a graph set and its pipelines, its id can be handed out again
     * @param graphSetId The graph set to destroy
     */
    void destroyGraphSet(GraphSetId graphSetId);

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
     * @brief The texture slots of a graph's slice
     * @param graphId The graph to query
     * @return The texture slots, or empty if the id is unknown
     */
    std::vector<GraphTextureSlot> getTextureSlots(GraphId graphId) const;

  private:
    struct GraphSet {
        std::vector<GraphId> graphIds; // sorted, no repeats
        bool alive = false;
    };

    /**
     * @brief Generate the textures a compiled graph's noise nodes sample and point its slots at them
     * @param graph The authored graph
     * @param result The compiled graph, whose noise slots are filled in
     * @return The generated textures
     */
    static std::vector<Ref<ATexture>> generateNoiseTextures(const MaterialGraph &graph, CompileResult &result);

    void requestPipelines(GraphId graphId);
    void requestGraphSetPipelines(GraphSetId graphSetId, std::vector<GraphId> graphIds);

  private:
    mutable std::shared_mutex m_mutex;
    std::vector<CompileResult> m_graphs;
    std::vector<std::vector<Ref<ATexture>>> m_noiseTextures; // by graph id, kept loaded while the graph samples them
    std::vector<GraphSet> m_graphSets;
    std::vector<GraphSetId> m_freeGraphSetIds;
    MaterialGraphCompiler m_compiler;
    MaterialPipelineManager &m_pipelines;
};

} // namespace Rapture

#endif // RAPTURE__SURFACE_GRAPH_MANAGER_H
