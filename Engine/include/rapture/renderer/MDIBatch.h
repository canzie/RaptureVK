#pragma once

#include <rapture/assets/materials/graph/MaterialGraphTypes.h>
#include <rapture/gpu/buffers/BufferPool.h>
#include <rapture/gpu/buffers/StorageBuffer.h>
#include <rapture/gpu/buffers/UniformBuffer.h>
#include <rapture/gpu/vulkan_context/RenderContext.h>

#include <cstdint>
#include <vector>
#include <vulkan/vulkan.h>

namespace Rapture {

class Mesh;
struct MeshSection;

// Holds the data that will be indexed using the draw index in the shaders
// currently bindless indices
struct ObjectInfo {
    uint32_t meshIndex;
    uint32_t materialIndex;
};

class MDIBatch {
  public:
    MDIBatch(RenderContext renderContext, std::shared_ptr<BufferAllocation> vboArena, std::shared_ptr<BufferAllocation> iboArena,
             BufferLayout &bufferLayout, VkIndexType indexType, GraphId materialGraphId);
    ~MDIBatch();

    /**
     * @brief Adds one run of a mesh to this batch as a draw of its own
     * @param mesh Mesh the run belongs to, whose allocations place the run in the arenas
     * @param section The run to draw
     * @param meshIndex Slot the mesh's per-object data was packed into
     * @param materialIndex Bindless index of the material the run is drawn with
     */
    void addMeshSection(const Mesh &mesh, const MeshSection &section, uint32_t meshIndex, uint32_t materialIndex);

    // commit the data to the gpu buffers
    // should be called at the end, when all of the objects have been added
    void uploadBuffers();

    // clear the cpu data
    void clear();

    std::shared_ptr<StorageBuffer> getIndirectBuffer();
    std::shared_ptr<StorageBuffer> getBatchInfoBuffer();
    uint32_t getBatchInfoBufferIndex() const;
    uint32_t getVboArenaId() const { return m_vboArenaId; }
    uint32_t getIboArenaId() const { return m_iboArenaId; }
    uint32_t getDrawCount() const { return m_cpuIndirectCommands.size(); }
    uint32_t getAllocatedSize() const { return m_allocatedSize; }

    BufferLayout &getBufferLayout() { return m_bufferLayout; }
    VkBuffer getVertexBuffer() const { return m_vertexBuffer; }
    VkBuffer getIndexBuffer() const { return m_indexBuffer; }
    VkIndexType getIndexType() const { return m_indexType; }
    GraphId getMaterialGraphId() const { return m_materialGraphId; }

  private:
    std::shared_ptr<StorageBuffer> m_indirectBuffer;
    std::shared_ptr<StorageBuffer> m_batchInfoBuffer;

    std::vector<VkDrawIndexedIndirectCommand> m_cpuIndirectCommands;
    std::vector<ObjectInfo> m_cpuObjectInfo;

    RenderContext m_rc;

    uint32_t m_vboArenaId;
    uint32_t m_iboArenaId;

    uint32_t m_allocatedSize = 0;
    uint32_t m_batchInfoBufferIndex = UINT32_MAX; // init at max to avoid confusion with the first element
    bool m_buffersCreated = false;

    // needs to be used for the final draw commands
    // easier to store a copy here than to always take the ones from the first element
    // this is just cleaner
    BufferLayout m_bufferLayout;
    VkBuffer m_vertexBuffer;
    VkBuffer m_indexBuffer;
    VkIndexType m_indexType;
    GraphId m_materialGraphId;
};

/**
 * @brief Everything a batch fixes for every draw in it.
 *
 * The arenas decide which buffers are bound, the layout and index type decide how they are read, and
 * the material graph decides the pipeline, so two draws only share a batch when all five agree.
 */
struct MDIBatchKey {
    uint32_t vertexArenaId = 0;
    uint32_t indexArenaId = 0;
    size_t layoutHash = 0;
    uint32_t indexType = 0;
    GraphId materialGraphId = INVALID_GRAPH_ID;

    bool operator==(const MDIBatchKey &other) const = default;
};

struct MDIBatchKeyHash {
    size_t operator()(const MDIBatchKey &key) const;
};

// when a render pass uses multiple batches we need a way to neatly organise this
class MDIBatchMap {
  public:
    MDIBatchMap(RenderContext renderContext);

    // called at the start of the frame
    // this is used to clear the batch map
    void beginFrame();

    // obtain = create or get
    MDIBatch *obtainBatch(std::shared_ptr<BufferAllocation> vboArena, std::shared_ptr<BufferAllocation> iboArena,
                          BufferLayout &bufferLayout, VkIndexType indexType, GraphId materialGraphId);

    const std::unordered_map<MDIBatchKey, std::unique_ptr<MDIBatch>, MDIBatchKeyHash> &getBatches() const { return m_batches; }

  private:
    RenderContext m_rc;

    std::unordered_map<MDIBatchKey, std::unique_ptr<MDIBatch>, MDIBatchKeyHash> m_batches;
};

} // namespace Rapture
