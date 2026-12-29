#ifndef RAPTURE__MATERIAL_H
#define RAPTURE__MATERIAL_H

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/assets/materials/MaterialData.h>
#include <rapture/assets/materials/MaterialParameters.h>
#include <rapture/assets/materials/graph/MaterialGraph.h>
#include <rapture/assets/materials/graph/MaterialGraphCompiler.h>
#include <rapture/core/events/Events.h>
#include <rapture/gpu/buffers/VirtualStorageBuffer.h>

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace Rapture {

class AMaterial;
class MaterialInstance;
class FreeListStorageBuffer;
class SurfaceGraphManager;
class MaterialPipelineManager;

// Maximum number of live material instances backed by the shared SSBO arena
constexpr uint32_t MAX_MATERIALS = 4096;

class BaseMaterial {
  public:
    BaseMaterial(std::string name, GraphId graphId, MaterialGraph graph);
    ~BaseMaterial() = default;

    const std::string &getName() const { return m_name; }

    /**
     * @brief The compiled graph instances of this base draw with
     * @return Its id, or INVALID_GRAPH_ID while no graph of this base has compiled
     */
    GraphId getGraphId() const { return m_graphId; }

    /**
     * @brief Serializes this base material and its authored graph, whether or not the graph compiles
     * @return The serialized bytes
     */
    std::vector<uint8_t> serialize() const;

    /**
     * @brief Rebuilds a base material from a blob, its graph is not compiled yet
     * @param blob The serialized bytes
     * @return The base material, or nullptr if the blob is invalid
     */
    static std::unique_ptr<BaseMaterial> deserialize(std::span<const uint8_t> blob);

    /**
     * @brief The graph as it was authored, which may not compile
     * @return The authored graph
     */
    const MaterialGraph &getGraph() const { return m_graph; }

    /**
     * @brief Look up a parameter this base exposes
     * @param id The parameter to look up
     * @return The parameter, or nullptr if this base does not expose it
     */
    const CompiledParameter *findParameter(const ParameterId &id) const;

    /**
     * @brief Look up where a parameter sits among the parameters this base exposes
     * @param id The parameter to look up
     * @return Its index into getCompiledParameters, or empty if this base does not expose it
     */
    std::optional<uint32_t> findParameterIndex(const ParameterId &id) const;

    /**
     * @brief The parameters this base exposes
     * @return The compiled parameters
     */
    const std::vector<CompiledParameter> &getCompiledParameters() const { return m_parameters; }

    /**
     * @brief Replace the authored graph, leaving what instances draw with until it is compiled
     * @param graph The new authored graph, which may be incomplete
     */
    void setGraph(MaterialGraph graph);

    /**
     * @brief Compile the authored graph and refresh every live instance of this base
     *
     * On failure the base and its instances keep what compiled last.
     * @return Everything there is to say about the graph, isGraphCompiled tells whether it compiled
     */
    [[nodiscard]] std::vector<GraphDiagnostic> compileGraph();

    /**
     * @brief Whether instances draw with the authored graph as it now stands
     * @return True if the graph has not changed since it last compiled
     */
    bool isGraphCompiled() const { return m_graphCompiled; }

  private:
    void rebuildParameters();

  private:
    std::string m_name;
    GraphId m_graphId;
    std::vector<CompiledParameter> m_parameters;
    std::unordered_map<ParameterId, uint32_t> m_parameterIndices;
    MaterialGraph m_graph;
    bool m_graphCompiled;
};

class MaterialManager {
  public:
    static void init();

    /**
     * @brief Releases graph resources holding asset references, so they free while the AssetManager is still alive
     */
    static void releaseGraphResources();

    static void shutdown();

    static Ref<AMaterial> getMaterial(const std::string &name);
    static Ref<AMaterial> createMaterial(const std::string &name, GraphId graphId, MaterialGraph graph,
                                         std::filesystem::path outputFolder);
    /**
     * @brief Creates a base material starting from the default material's graph, and writes it into a folder
     * @param name The material's name
     * @param outputFolder The folder its asset file is written to
     * @return The material, or null if it could not be created
     */
    static Ref<AMaterial> createMaterialFromDefault(const std::string &name, std::filesystem::path outputFolder);

    static Ref<AMaterial> createBuiltinMaterial(const std::string &name, GraphId graphId, MaterialGraph graph,
                                                AssetHandle reservedHandle);
    static uint32_t getDefaultTextureIndex();
    static void printMaterialNames();

    /**
     * @brief Reserve a slot in the shared MaterialData SSBO
     * @return Slot index, or UINT32_MAX if the arena is full
     */
    static uint32_t allocateSlot();

    /**
     * @brief Release a previously allocated slot back to the arena
     * @param slot Slot index to release
     */
    static void freeSlot(uint32_t slot);

    /**
     * @brief Write a material's data into its slot in the shared SSBO
     * @param slot Slot index to write
     * @param data Material data to upload
     */
    static void writeSlot(uint32_t slot, const MaterialData &data);

    /**
     * @brief Reserve a range in the graph data arena
     * @param sizeBytes Byte size of the instance slice
     * @return The range, invalid if the arena is full
     */
    static VirtualStorageBuffer::Allocation allocateGraphData(uint32_t sizeBytes);

    /**
     * @brief Release a previously allocated graph data range, leaving it invalid
     * @param allocation The range returned by allocateGraphData
     */
    static void freeGraphData(VirtualStorageBuffer::Allocation &allocation);

    /**
     * @brief Write a graph instance's packed slice into the arena
     * @param allocation The range returned by allocateGraphData
     * @param data The packed uints to upload
     * @param uintOffset Uint offset within the range to start writing at
     */
    static void writeGraphData(const VirtualStorageBuffer::Allocation &allocation, std::span<const uint32_t> data,
                               uint32_t uintOffset = 0);

    /**
     * @brief Access the owned surface graph manager
     * @return The manager
     */
    static SurfaceGraphManager &getSurfaceGraphManager();

    /**
     * @brief Access the owned material pipeline manager
     * @return The manager
     */
    static MaterialPipelineManager &getPipelineManager();

    /**
     * @brief Destroy the replaced material pipelines no frame in flight can still use
     * @param frameCount The application's monotonic frame count
     * @param framesInFlight How many frames can be in flight at once
     */
    static void destroyRetiredPipelines(uint64_t frameCount, uint32_t framesInFlight);

    /**
     * @brief Refresh every live instance of a base material from its current graph
     * @param base The base material whose instances are refreshed
     * @param previousParameters The parameters the base exposed before its graph changed
     */
    static void refreshInstancesOfBase(const BaseMaterial &base, const std::vector<CompiledParameter> &previousParameters);

    /**
     * @brief Adds a live instance to the ones of its base material
     * @param instance The instance, which has a base material
     */
    static void registerInstance(MaterialInstance *instance);

    /**
     * @brief Drops an instance from the ones of its base material
     * @param instance The instance to drop
     */
    static void unregisterInstance(MaterialInstance *instance);

    /**
     * @brief Binds every texture a material instance is waiting on that has finished loading
     */
    static void bindLoadedPendingTextures();

    /**
     * @brief Adds an instance to the ones whose texture parameters wait on a texture still loading
     * @param instance The waiting instance
     */
    static void addInstanceAwaitingTextures(MaterialInstance *instance);

    /**
     * @brief Drops an instance from the ones waiting on a texture
     * @param instance The instance to drop, ignored if it is not waiting
     */
    static void removeInstanceAwaitingTextures(MaterialInstance *instance);

  private:
    static void createDefaultMaterials();

    static bool s_initialized;
    static uint32_t s_defaultTextureIndex;
    static std::unordered_map<std::string, AssetHandle> s_materialHandles;
    static std::unique_ptr<FreeListStorageBuffer> s_materialBuffer;
    static std::unique_ptr<VirtualStorageBuffer> s_graphBuffer;
    static std::unique_ptr<MaterialPipelineManager> s_pipelineManager;
    static std::unique_ptr<SurfaceGraphManager> s_surfaceGraphManager;
    static EventSubscription s_serializeListener;
    static EventSubscription s_registerListener;
    static EventSubscription s_registerCompleteListener;
    static std::mutex s_instancesOfBaseMutex;
    static std::unordered_map<const BaseMaterial *, std::vector<MaterialInstance *>> s_instancesOfBase;
    static std::mutex s_instancesAwaitingTexturesMutex;
    static std::vector<MaterialInstance *> s_instancesAwaitingTextures;
};

} // namespace Rapture

#endif // RAPTURE__MATERIAL_H
