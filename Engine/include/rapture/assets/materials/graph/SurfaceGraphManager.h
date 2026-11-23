#ifndef RAPTURE__SURFACE_GRAPH_MANAGER_H
#define RAPTURE__SURFACE_GRAPH_MANAGER_H

#include <cstdint>
#include <filesystem>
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
 * @brief Owns compiled surface graphs, requests their pipelines and emits the generated GLSL dispatcher files
 *
 * Each registered graph gets a graphId that doubles as its case in the dispatchers.
 */
class SurfaceGraphManager {
  public:
    /**
     * @brief Create the manager
     * @param pipelines The pipeline manager every compiled graph requests its raster pipelines from
     */
    explicit SurfaceGraphManager(MaterialPipelineManager &pipelines);

    /**
     * @brief Compile a graph, assign it a graphId and request its raster pipelines
     * @param graph The authored graph to compile
     * @return The assigned graphId, or INVALID_GRAPH_ID if compilation failed
     */
    GraphId registerGraph(const MaterialGraph &graph);

    /**
     * @brief Recompile a graph in place under its existing graphId and request its new raster pipelines
     * @param graphId The graph to replace
     * @param graph The new authored graph
     * @return True if it recompiled successfully
     */
    bool updateGraph(GraphId graphId, const MaterialGraph &graph);

    /**
     * @brief Write the generated GLSL file of every pass that has a dispatcher
     * @param directory Destination directory for the generated pass files
     * @return True if every file was written
     */
    bool writeGeneratedFiles(const std::filesystem::path &directory);

    /**
     * @brief Fire a source-changed event for every generated pass file so dependent shaders reload
     */
    void notifyShadersOfRegeneration() const;

    /**
     * @brief The GLSL of one graph's pass as a single base material: the pass output struct and the graph's function
     * @param graphId The graph to emit
     * @param passIndex The domain pass to emit
     * @return The source, or empty if the id or pass is unknown
     */
    std::string getMaterialSurfaceSource(GraphId graphId, size_t passIndex) const;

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
    void requestRasterPipelines(GraphId graphId);

  private:
    mutable std::shared_mutex m_mutex;
    std::vector<CompileResult> m_graphs;
    MaterialGraphCompiler m_compiler;
    MaterialPipelineManager &m_pipelines;
};

} // namespace Rapture

#endif // RAPTURE__SURFACE_GRAPH_MANAGER_H
