#include <rapture/renderer/SceneGeometryDraw.h>

#include <rapture/app/Application.h>
#include <rapture/assets/meshes/Mesh.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/renderer/Frustum.h>
#include <rapture/scene/Scene.h>
#include <rapture/scene/components/Components.h>
#include <rapture/scene/render_data/SceneRenderData.h>

namespace Rapture {

static void s_addMeshToBatch(MDIBatchMap &batchMap, Mesh &mesh, uint32_t meshSlotIndex, const MaterialComponent &materials)
{
    auto vboAlloc = mesh.getVertexAllocation();
    auto iboAlloc = mesh.getIndexAllocation();
    if (!vboAlloc || !iboAlloc) {
        return;
    }

    const std::vector<MeshSection> &sections = mesh.getSections();
    for (uint32_t slot = 0; slot < sections.size(); slot++) {
        const MaterialInstance *material = materials.materialAt(slot);
        GraphId materialGraphId = material != nullptr ? material->getData().graphId : INVALID_GRAPH_ID;
        MDIBatch *batch = batchMap.obtainBatch(vboAlloc, iboAlloc, mesh.getVertexBuffer()->getBufferLayout(),
                                               mesh.getIndexBuffer()->getIndexType(), materialGraphId);
        batch->addMeshSection(mesh, sections[slot], meshSlotIndex, material != nullptr ? material->getBindlessIndex() : 0);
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

SceneGeometryDraw::SceneGeometryDraw(RenderContext renderContext, uint32_t framesInFlight) : m_rc(renderContext)
{
    m_batchMaps.resize(framesInFlight);
    for (uint32_t frame = 0; frame < framesInFlight; frame++) {
        m_batchMaps[frame] = std::make_unique<MDIBatchMap>(m_rc);
    }

    m_populatedBatches.resize(framesInFlight);
}

void SceneGeometryDraw::refreshWorldBounds(Scene &scene)
{
    RAPTURE_PROFILE_SCOPE("SceneGeometryDraw::refreshWorldBounds");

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

void SceneGeometryDraw::populate(Scene &scene, const Frustum *frustum, uint32_t frameInFlight)
{
    RAPTURE_PROFILE_SCOPE("SceneGeometryDraw::populate");

    refreshWorldBounds(scene);

    if (frameInFlight >= m_batchMaps.size()) {
        RP_CORE_ERROR("Frame {} has no batches", frameInFlight);
        return;
    }

    MDIBatchMap &batchMap = *m_batchMaps[frameInFlight];
    batchMap.beginFrame();

    std::vector<MDIBatch *> &populated = m_populatedBatches[frameInFlight];
    populated.clear();

    auto &registry = scene.getRegistry();
    SceneRenderData *renderData = scene.getRenderData();

    for (auto [entity, transform, meshComp, materialComp] :
         registry.read<TransformComponent, StaticMeshComponent, MaterialComponent>()) {
        RAPTURE_PROFILE_SCOPE("Batch Static Mesh");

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

        s_addMeshToBatch(batchMap, mesh, renderData->getMeshSlot(entity), materialComp);
    }

    for (auto [entity, transform, meshComp, materialComp] :
         registry.read<TransformComponent, SkeletalMeshComponent, MaterialComponent>()) {
        RAPTURE_PROFILE_SCOPE("Batch Skeletal Mesh");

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

        s_addMeshToBatch(batchMap, mesh, renderData->getMeshSlot(entity), materialComp);
    }

    for (const auto &[batchKey, batch] : batchMap.getBatches()) {
        if (batch->getDrawCount() == 0) {
            continue;
        }

        // uploaded here rather than at bind time, since several passes bind the same batch and can
        // do so from separate jobs
        batch->uploadBuffers();
        populated.push_back(batch.get());
    }
}

std::span<MDIBatch *const> SceneGeometryDraw::batches(uint32_t frameInFlight) const
{
    if (frameInFlight >= m_populatedBatches.size()) {
        RP_CORE_ERROR("Frame {} has no batches", frameInFlight);
        return {};
    }

    return m_populatedBatches[frameInFlight];
}

void SceneGeometryDraw::bindBatch(CommandBuffer *commandBuffer, MDIBatch *batch)
{
    RAPTURE_PROFILE_FUNCTION();

    auto &vc = Application::getInstance().getVulkanContext();
    VkCommandBuffer cmd = commandBuffer->getCommandBufferVk();

    auto bindingDescription = batch->getBufferLayout().getBindingDescription2EXT();
    auto attributeDescriptions = batch->getBufferLayout().getAttributeDescriptions2EXT();
    vc.vkCmdSetVertexInputEXT(cmd, 1, &bindingDescription, static_cast<uint32_t>(attributeDescriptions.size()),
                              attributeDescriptions.data());

    VkBuffer vertexBuffer = batch->getVertexBuffer();
    VkDeviceSize vertexOffset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, &vertexOffset);

    vkCmdBindIndexBuffer(cmd, batch->getIndexBuffer(), 0, batch->getIndexType());
}

} // namespace Rapture
