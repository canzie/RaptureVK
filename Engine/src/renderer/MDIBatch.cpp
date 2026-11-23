#include <rapture/renderer/MDIBatch.h>

#include "gpu/descriptors/DescriptorManager.h"
#include <rapture/app/Application.h>
#include <rapture/assets/meshes/Mesh.h>
#include <rapture/core/utils/Log.h>
#include <rapture/gpu/buffers/Buffers.h>

namespace Rapture {
static constexpr uint32_t INITIAL_BATCH_SIZE = 128;

MDIBatch::MDIBatch(RenderContext renderContext, std::shared_ptr<BufferAllocation> vboArena,
                   std::shared_ptr<BufferAllocation> iboArena, BufferLayout &bufferLayout, VkIndexType indexType,
                   GraphId materialGraphId)
    : m_rc(renderContext), m_vboArenaId(vboArena->parentArena->id), m_iboArenaId(iboArena->parentArena->id),
      m_bufferLayout(bufferLayout), m_indexType(indexType), m_materialGraphId(materialGraphId)
{
    m_vertexBuffer = vboArena->getBuffer();
    m_indexBuffer = iboArena->getBuffer();
    // Buffers will be created during uploadBuffers()
}

MDIBatch::~MDIBatch()
{
    // Free the descriptor binding if it was allocated
    if (m_batchInfoBufferIndex != UINT32_MAX) {
        auto descriptorSet = m_rc.descriptorManager->getDescriptorSet(DescriptorSetBindingLocation::MDI_INDEXED_INFO_SSBOS);
        if (descriptorSet) {
            auto ssboBinding = descriptorSet->getSSBOBinding(DescriptorSetBindingLocation::MDI_INDEXED_INFO_SSBOS);
            if (ssboBinding) {
                ssboBinding->free(m_batchInfoBufferIndex);
            }
        }
    }
}

void MDIBatch::addMeshSection(const Mesh &mesh, const MeshSection &section, uint32_t meshIndex, uint32_t materialIndex)
{

    auto vboAlloc = mesh.getVertexAllocation();
    auto iboAlloc = mesh.getIndexAllocation();

    const uint32_t indexSize = m_indexType == VK_INDEX_TYPE_UINT32 ? 4 : 2;
    const uint32_t vertexSize = m_bufferLayout.calculateVertexSize();

    VkDrawIndexedIndirectCommand cmd{};
    cmd.indexCount = section.indexCount;
    cmd.instanceCount = 1;
    // Direct element indices from BufferPool
    cmd.firstIndex = static_cast<int32_t>(iboAlloc->offsetBytes / indexSize) + section.firstIndex;
    cmd.vertexOffset = static_cast<int32_t>(vboAlloc->offsetBytes / vertexSize);
    cmd.firstInstance = m_cpuIndirectCommands.size(); // This will be the index into the batch info buffer

    if (iboAlloc->offsetBytes % indexSize != 0) {
        RP_CORE_ERROR("Index buffer offset is not aligned to index size");
    }
    if (vboAlloc->offsetBytes % vertexSize != 0) {
        RP_CORE_ERROR("Vertex buffer offset is not aligned to vertex size | {}", vboAlloc->offsetBytes % vertexSize);
    }

    m_cpuIndirectCommands.push_back(cmd);
    m_cpuObjectInfo.push_back({meshIndex, materialIndex});
}

void MDIBatch::uploadBuffers()
{
    if (m_cpuIndirectCommands.empty()) return;

    uint32_t requiredSize = m_cpuIndirectCommands.size();

    // Create buffers if they don't exist yet or resize if needed
    if (!m_buffersCreated || requiredSize > m_allocatedSize) {
        auto &app = Application::getInstance();
        VmaAllocator allocator = app.getVulkanContext().getVmaAllocator();

        double log2Size = std::log2(requiredSize);

        // Calculate new size with growth heuristic (closest power of 2 above the required size)
        // this is to reduce any further buffer reallocations
        uint32_t newSize = m_buffersCreated ? std::pow(2, ceil(log2Size)) : std::max(requiredSize, INITIAL_BATCH_SIZE);

        // If resizing, we need to free the old descriptor binding first
        if (m_buffersCreated && m_batchInfoBufferIndex != UINT32_MAX) {
            auto descriptorSet = m_rc.descriptorManager->getDescriptorSet(DescriptorSetBindingLocation::MDI_INDEXED_INFO_SSBOS);
            if (descriptorSet) {
                auto ssboBinding = descriptorSet->getSSBOBinding(DescriptorSetBindingLocation::MDI_INDEXED_INFO_SSBOS);
                if (ssboBinding) {
                    ssboBinding->free(m_batchInfoBufferIndex);
                }
            }
            m_batchInfoBufferIndex = UINT32_MAX;
        }

        // Create new larger buffers
        m_indirectBuffer = std::make_shared<StorageBuffer>(newSize * sizeof(VkDrawIndexedIndirectCommand), BufferUsage::STREAM,
                                                           allocator, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);

        m_batchInfoBuffer = std::make_shared<StorageBuffer>(newSize * sizeof(ObjectInfo), BufferUsage::STREAM, allocator);

        // Add new batch info buffer to descriptor set and get index
        auto descriptorSet = m_rc.descriptorManager->getDescriptorSet(DescriptorSetBindingLocation::MDI_INDEXED_INFO_SSBOS);
        if (descriptorSet) {
            auto ssboBinding = descriptorSet->getSSBOBinding(DescriptorSetBindingLocation::MDI_INDEXED_INFO_SSBOS);
            if (ssboBinding) {
                m_batchInfoBufferIndex = ssboBinding->add(*m_batchInfoBuffer);
                if (m_batchInfoBufferIndex == UINT32_MAX) {
                    RP_CORE_ERROR("Failed to add batch info buffer to descriptor set");
                }
            }
        }

        m_allocatedSize = newSize;
        m_buffersCreated = true;
    }

    m_indirectBuffer->addData(m_cpuIndirectCommands.data(), m_cpuIndirectCommands.size() * sizeof(VkDrawIndexedIndirectCommand), 0);
    m_batchInfoBuffer->addData(m_cpuObjectInfo.data(), m_cpuObjectInfo.size() * sizeof(ObjectInfo), 0);
}

void MDIBatch::clear()
{
    m_cpuIndirectCommands.clear();
    m_cpuObjectInfo.clear();
}

std::shared_ptr<StorageBuffer> MDIBatch::getIndirectBuffer()
{
    if (!m_buffersCreated) {
        RP_CORE_ERROR("called before uploadBuffers()");
        return nullptr;
    }
    return m_indirectBuffer;
}

std::shared_ptr<StorageBuffer> MDIBatch::getBatchInfoBuffer()
{
    if (!m_buffersCreated) {
        RP_CORE_ERROR("called before uploadBuffers()");
        return nullptr;
    }
    return m_batchInfoBuffer;
}

uint32_t MDIBatch::getBatchInfoBufferIndex() const
{
    if (!m_buffersCreated) {
        RP_CORE_ERROR("called before uploadBuffers()");
        return UINT32_MAX;
    }
    return m_batchInfoBufferIndex;
}

MDIBatchMap::MDIBatchMap(RenderContext renderContext) : m_rc(renderContext) {}

void MDIBatchMap::beginFrame()
{
    for (auto &[key, batch] : m_batches) {
        batch->clear();
    }
}

size_t MDIBatchKeyHash::operator()(const MDIBatchKey &key) const
{
    size_t hash = key.layoutHash;
    for (uint64_t part : {static_cast<uint64_t>(key.vertexArenaId), static_cast<uint64_t>(key.indexArenaId),
                          static_cast<uint64_t>(key.indexType), static_cast<uint64_t>(key.materialGraphId)}) {
        hash ^= std::hash<uint64_t>()(part) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
    }
    return hash;
}

MDIBatch *MDIBatchMap::obtainBatch(std::shared_ptr<BufferAllocation> vboArena, std::shared_ptr<BufferAllocation> iboArena,
                                   BufferLayout &bufferLayout, VkIndexType indexType, GraphId materialGraphId)
{
    MDIBatchKey key{vboArena->parentArena->id, iboArena->parentArena->id, bufferLayout.hash(), static_cast<uint32_t>(indexType),
                    materialGraphId};
    auto it = m_batches.find(key);
    if (it != m_batches.end()) {
        return it->second.get();
    }

    auto newBatch = std::make_unique<MDIBatch>(m_rc, vboArena, iboArena, bufferLayout, indexType, materialGraphId);
    MDIBatch *batchPtr = newBatch.get();
    m_batches[key] = std::move(newBatch);
    return batchPtr;
}
} // namespace Rapture
