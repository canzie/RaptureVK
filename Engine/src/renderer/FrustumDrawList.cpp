#include <rapture/renderer/FrustumDrawList.h>

#include <rapture/app/Application.h>
#include <rapture/assets/meshes/Mesh.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/renderer/Frustum.h>
#include <rapture/scene/Scene.h>
#include <rapture/scene/components/Components.h>
#include <rapture/scene/render_data/SceneRenderData.h>

#include "gpu/descriptors/DescriptorManager.h"

#include <algorithm>
#include <bit>

namespace Rapture {

static constexpr uint32_t INITIAL_OBJECT_INFO_CAPACITY = 128;

static std::shared_ptr<DescriptorBindingSSBO> s_objectInfoBinding(const RenderContext &rc)
{
    auto descriptorSet = rc.descriptorManager->getDescriptorSet(DescriptorSetBindingLocation::MDI_INDEXED_INFO_SSBOS);
    if (descriptorSet == nullptr) {
        return nullptr;
    }
    return descriptorSet->getSSBOBinding(DescriptorSetBindingLocation::MDI_INDEXED_INFO_SSBOS);
}

static uint32_t s_obtainVertexInput(std::vector<FrustumDrawList::VertexInput> &vertexInputs,
                                        std::unordered_map<MDIBatchKey, uint32_t, MDIBatchKeyHash> &vertexInputIndexOfKey, Mesh &mesh)
{
    const BufferAllocation &vertexAllocation = *mesh.getVertexAllocation();
    const BufferAllocation &indexAllocation = *mesh.getIndexAllocation();
    BufferLayout &layout = mesh.getVertexBuffer()->getBufferLayout();
    VkIndexType indexType = mesh.getIndexBuffer()->getIndexType();

    MDIBatchKey key{vertexAllocation.parentArena->id, indexAllocation.parentArena->id, layout.hash(), static_cast<uint32_t>(indexType)};
    auto it = vertexInputIndexOfKey.find(key);
    if (it != vertexInputIndexOfKey.end()) {
        return it->second;
    }

    FrustumDrawList::VertexInput vertexInput;
    vertexInput.vertexBuffer = vertexAllocation.getBuffer();
    vertexInput.indexBuffer = indexAllocation.getBuffer();
    vertexInput.indexType = indexType;
    vertexInput.vertexBinding = layout.getBindingDescription2EXT();
    vertexInput.vertexAttributes = layout.getAttributeDescriptions2EXT();
    vertexInput.hasJoints = layout.getAttributeOffset(BufferAttributeID::JOINTS_0) != UINT32_MAX;

    uint32_t index = static_cast<uint32_t>(vertexInputs.size());
    vertexInputs.push_back(std::move(vertexInput));
    vertexInputIndexOfKey.emplace(key, index);
    return index;
}

/**
 * @brief Add one draw packet per material slot of a mesh
 */
static void s_addDrawPackets(std::vector<FrustumDrawList::DrawPacket> &packets, std::vector<ObjectInfo> &objectInfo,
                                  std::vector<FrustumDrawList::VertexInput> &vertexInputs,
                                  std::unordered_map<MDIBatchKey, uint32_t, MDIBatchKeyHash> &vertexInputIndexOfKey, Mesh &mesh,
                                  uint32_t meshSlotIndex, const MaterialComponent &materials)
{
    auto vertexAllocation = mesh.getVertexAllocation();
    auto indexAllocation = mesh.getIndexAllocation();
    if (!vertexAllocation || !indexAllocation) {
        return;
    }

    uint32_t vertexInputIndex = s_obtainVertexInput(vertexInputs, vertexInputIndexOfKey, mesh);
    const FrustumDrawList::VertexInput &vertexInput = vertexInputs[vertexInputIndex];
    const uint32_t indexSize = vertexInput.indexType == VK_INDEX_TYPE_UINT32 ? 4 : 2;
    const uint32_t vertexSize = vertexInput.vertexBinding.stride;

    const std::vector<MeshSection> &sections = mesh.getSections();
    for (uint32_t slot = 0; slot < sections.size(); slot++) {
        const MaterialInstance *material = materials.materialAt(slot);

        FrustumDrawList::DrawPacket packet;
        packet.drawCommand.indexCount = sections[slot].indexCount;
        packet.drawCommand.instanceCount = 1;
        packet.drawCommand.firstIndex = static_cast<uint32_t>(indexAllocation->offsetBytes / indexSize) + sections[slot].firstIndex;
        packet.drawCommand.vertexOffset = static_cast<int32_t>(vertexAllocation->offsetBytes / vertexSize);
        packet.drawCommand.firstInstance = static_cast<uint32_t>(packets.size());
        packet.vertexInputIndex = vertexInputIndex;
        packet.materialGraphId = material != nullptr ? material->getData().graphId : INVALID_GRAPH_ID;

        packets.push_back(packet);
        objectInfo.push_back({meshSlotIndex, material != nullptr ? material->getBindlessIndex() : 0});
    }
}

// a bounding box derived from the transform is a cache, not a change to the mesh
static void s_refreshEntityBounds(ecs::Registry &registry, ecs::Entity entity)
{
    if (registry.hasAll<TransformComponent, StaticMeshComponent>(entity)) {
        const TransformComponent *transform = registry.tryRead<TransformComponent>(entity);
        registry.write<StaticMeshComponent>(entity, 0)->updateWorldBoundingBox(*transform);
        return;
    }

    if (registry.hasAll<TransformComponent, SkeletalMeshComponent>(entity)) {
        const TransformComponent *transform = registry.tryRead<TransformComponent>(entity);
        registry.write<SkeletalMeshComponent>(entity, 0)->updateWorldBoundingBox(*transform);
    }
}

FrustumDrawList::FrustumDrawList(RenderContext renderContext, uint32_t framesInFlight) : m_rc(renderContext)
{
    m_frames.resize(framesInFlight);
}

FrustumDrawList::~FrustumDrawList()
{
    for (FramePackets &frame : m_frames) {
        freeObjectInfoBufferIndex(frame);
    }
}

void FrustumDrawList::refreshWorldBounds(Scene &scene)
{
    RAPTURE_PROFILE_SCOPE("FrustumDrawList::refreshWorldBounds");

    auto &registry = scene.getRegistry();
    ecs::Journal &journal = registry.getJournal();

    ecs::Batch moved = journal.readSince(CHANNEL_TRANSFORM_WORLD, m_transformBookmark);
    ecs::Batch rebound = journal.readSince(CHANNEL_MESH_BINDING, m_meshBookmark);

    if (moved.needsRebuild() || rebound.needsRebuild()) {
        for (auto [entity, transform, meshComp] : registry.read<TransformComponent, StaticMeshComponent>()) {
            registry.write<StaticMeshComponent>(entity, 0)->updateWorldBoundingBox(transform);
        }

        for (auto [entity, transform, meshComp] : registry.read<TransformComponent, SkeletalMeshComponent>()) {
            registry.write<SkeletalMeshComponent>(entity, 0)->updateWorldBoundingBox(transform);
        }

        return;
    }

    for (ecs::Entity entity : moved) {
        s_refreshEntityBounds(registry, entity);
    }

    for (ecs::Entity entity : rebound) {
        s_refreshEntityBounds(registry, entity);
    }
}

void FrustumDrawList::collect(Scene &scene, const Frustum *frustum, uint32_t frameInFlight)
{
    RAPTURE_PROFILE_SCOPE("FrustumDrawList::populate");

    refreshWorldBounds(scene);

    if (frameInFlight >= m_frames.size()) {
        RP_CORE_ERROR("Frame {} has no packets", frameInFlight);
        return;
    }

    FramePackets &frame = m_frames[frameInFlight];
    frame.packets.clear();
    frame.objectInfo.clear();
    frame.vertexInputs.clear();
    frame.vertexInputIndexOfKey.clear();

    auto &registry = scene.getRegistry();
    SceneRenderData *renderData = scene.getRenderData();

    for (auto [entity, transform, meshComp, materialComp] :
         registry.read<TransformComponent, StaticMeshComponent, MaterialComponent>()) {
        RAPTURE_PROFILE_SCOPE("Draw Static Mesh");

        if (!meshComp.mesh || meshComp.isLoading) {
            continue;
        }

        Mesh &mesh = meshComp.mesh->geometry();
        if (!mesh.getVertexBuffer() || !mesh.getIndexBuffer()) {
            continue;
        }

        if (frustum != nullptr && frustum->testBoundingBox(meshComp.worldBoundingBox) == FrustumResult::Outside) {
            continue;
        }

        s_addDrawPackets(frame.packets, frame.objectInfo, frame.vertexInputs, frame.vertexInputIndexOfKey, mesh,
                              renderData->getMeshSlot(entity), materialComp);
    }

    for (auto [entity, transform, meshComp, materialComp] :
         registry.read<TransformComponent, SkeletalMeshComponent, MaterialComponent>()) {
        RAPTURE_PROFILE_SCOPE("Draw Skeletal Mesh");

        if (!meshComp.mesh || meshComp.isLoading) {
            continue;
        }

        Mesh &mesh = meshComp.mesh->geometry();
        if (!mesh.getVertexBuffer() || !mesh.getIndexBuffer()) {
            continue;
        }

        // TODO: bind pose bounds, so an animated mesh whose joints leave them culls too early
        if (frustum != nullptr && frustum->testBoundingBox(meshComp.worldBoundingBox) == FrustumResult::Outside) {
            continue;
        }

        s_addDrawPackets(frame.packets, frame.objectInfo, frame.vertexInputs, frame.vertexInputIndexOfKey, mesh,
                              renderData->getMeshSlot(entity), materialComp);
    }

    uploadObjectInfo(frame);
}

void FrustumDrawList::uploadObjectInfo(FramePackets &frame)
{
    if (frame.objectInfo.empty()) {
        return;
    }

    uint32_t required = static_cast<uint32_t>(frame.objectInfo.size());
    if (frame.objectInfoBuffer == nullptr || required > frame.objectInfoCapacity) {
        freeObjectInfoBufferIndex(frame);

        uint32_t capacity = std::max(INITIAL_OBJECT_INFO_CAPACITY, std::bit_ceil(required));
        frame.objectInfoBuffer =
            std::make_unique<StorageBuffer>(capacity * sizeof(ObjectInfo), BufferUsage::STREAM, m_rc.vulkanContext->getVmaAllocator());
        frame.objectInfoCapacity = capacity;

        std::shared_ptr<DescriptorBindingSSBO> binding = s_objectInfoBinding(m_rc);
        if (binding != nullptr) {
            frame.objectInfoBufferIndex = binding->add(*frame.objectInfoBuffer);
        }
        if (frame.objectInfoBufferIndex == UINT32_MAX) {
            RP_CORE_ERROR("Failed to add the object info buffer to its descriptor set");
        }
    }

    frame.objectInfoBuffer->addData(frame.objectInfo.data(), frame.objectInfo.size() * sizeof(ObjectInfo), 0);
}

void FrustumDrawList::freeObjectInfoBufferIndex(FramePackets &frame)
{
    if (frame.objectInfoBufferIndex == UINT32_MAX) {
        return;
    }
    std::shared_ptr<DescriptorBindingSSBO> binding = s_objectInfoBinding(m_rc);
    if (binding != nullptr) {
        binding->free(frame.objectInfoBufferIndex);
    }
    frame.objectInfoBufferIndex = UINT32_MAX;
}

std::span<const FrustumDrawList::DrawPacket> FrustumDrawList::getPackets(uint32_t frameInFlight) const
{
    if (frameInFlight >= m_frames.size()) {
        RP_CORE_ERROR("Frame {} has no packets", frameInFlight);
        return {};
    }
    return m_frames[frameInFlight].packets;
}

std::span<const FrustumDrawList::VertexInput> FrustumDrawList::getVertexInputs(uint32_t frameInFlight) const
{
    if (frameInFlight >= m_frames.size()) {
        RP_CORE_ERROR("Frame {} has no packets", frameInFlight);
        return {};
    }
    return m_frames[frameInFlight].vertexInputs;
}

uint32_t FrustumDrawList::getObjectInfoBufferIndex(uint32_t frameInFlight) const
{
    if (frameInFlight >= m_frames.size()) {
        RP_CORE_ERROR("Frame {} has no packets", frameInFlight);
        return UINT32_MAX;
    }
    return m_frames[frameInFlight].objectInfoBufferIndex;
}

void FrustumDrawList::bindVertexInput(CommandBuffer *commandBuffer, const VertexInput &vertexInput)
{
    RAPTURE_PROFILE_FUNCTION();

    auto &vc = Application::getInstance().getVulkanContext();
    VkCommandBuffer cmd = commandBuffer->getCommandBufferVk();

    vc.vkCmdSetVertexInputEXT(cmd, 1, &vertexInput.vertexBinding, static_cast<uint32_t>(vertexInput.vertexAttributes.size()),
                              vertexInput.vertexAttributes.data());

    VkBuffer vertexBuffer = vertexInput.vertexBuffer;
    VkDeviceSize vertexOffset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, &vertexOffset);

    vkCmdBindIndexBuffer(cmd, vertexInput.indexBuffer, 0, vertexInput.indexType);
}

} // namespace Rapture
