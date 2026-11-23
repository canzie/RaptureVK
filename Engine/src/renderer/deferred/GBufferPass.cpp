#include "renderer/deferred/GBufferPass.h"

#include "assets/materials/MaterialPipelineManager.h"
#include "gpu/descriptors/DescriptorManager.h"

#include "renderer/generators/terrain/TerrainGenerator.h"
#include <rapture/app/Application.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/MaterialInstance.h>
#include <rapture/core/ecs/entity_accessor.h>
#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/renderer/generators/terrain/TerrainTypes.h>
#include <rapture/scene/components/Components.h>
#include <rapture/scene/render_data/SceneRenderData.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace Rapture {

struct GBufferPushConstants {
    uint32_t batchInfoBufferIndex;
    uint32_t cameraSSBOIndex;
    uint32_t cameraSlotIndex;
    uint32_t meshSSBOIndex;
    uint32_t skeletonSSBOIndex;
};

struct TerrainGBufferPushConstants {
    uint32_t cameraSSBOIndex;
    uint32_t cameraSlotIndex;
    uint32_t chunkDataBufferIndex;
    uint32_t continentalnessIndex; // Also used for single heightmap when useMultiNoise = 0
    uint32_t erosionIndex;
    uint32_t peaksValleysIndex;
    uint32_t splineCurveIndex;
    uint32_t useMultiNoise;
    uint32_t lodResolution;
    float heightScale;
    float terrainWorldSize;
    uint32_t materialIndex;
};

static constexpr uint32_t GBUFFER_ATTACHMENT_COUNT = 4;

GBufferPass::GBufferPass(float width, float height, uint32_t framesInFlight)
    : m_width(width), m_height(height), m_framesInFlight(framesInFlight), m_currentFrame(0)
{

    auto &app = Application::getInstance();
    auto &vc = app.getVulkanContext();

    m_rc = &vc.getRenderContext();
    m_device = vc.getLogicalDevice();
    m_vmaAllocator = vc.getVmaAllocator();

    createTextures();
    m_drawList = std::make_unique<RenderPassDrawList>(*m_rc, framesInFlight);

    // Bind GBuffer textures to bindless set
    bindGBufferTexturesToBindlessSet();
}

GBufferPass::~GBufferPass()
{
    // Wait for device to finish operations
    auto &app = Application::getInstance();
    auto &vc = app.getVulkanContext();
    vc.waitIdle();

    // Clean up textures
    m_normalTextures.clear();
    m_albedoSpecTextures.clear();
    m_materialTextures.clear();
    m_shadingModelTextures.clear();
}

// order of the color attachments is important, it NEEDS to be the same order as the fragment shaders output attachments
FramebufferSpecification GBufferPass::getFramebufferSpecification()
{
    FramebufferSpecification spec;
    spec.depthAttachment = VK_FORMAT_D24_UNORM_S8_UINT;
    spec.stencilAttachment = VK_FORMAT_D24_UNORM_S8_UINT;
    spec.colorAttachments.push_back(VK_FORMAT_R16G16B16A16_SFLOAT); // rg=octahedral world normal ba=motion vector
    spec.colorAttachments.push_back(VK_FORMAT_R8G8B8A8_SRGB);       // rgb=base color a=packed emissive intensity
    spec.colorAttachments.push_back(VK_FORMAT_R8G8B8A8_UNORM);      // r=metallic g=roughness b=AO a=specular
    spec.colorAttachments.push_back(VK_FORMAT_R8G8B8A8_UNORM);      // r=shading model id gba=custom data

    return spec;
}

CommandBufferLease GBufferPass::record(const RenderPassContext &context, const SecondaryBufferInheritance &inheritance)
{
    RAPTURE_PROFILE_FUNCTION();

    Scene &activeScene = *context.scene;
    ecs::EntityAccessor camera = context.camera;
    TerrainGenerator *terrain = context.terrain;
    uint32_t currentFrame = context.frameInFlight;

    m_currentFrame = currentFrame;

    auto &app = Application::getInstance();
    auto &vc = app.getVulkanContext();

    CommandBufferLease commandBufferLease = m_rc->commandPoolManager->leaseSecondary(vc.getGraphicsQueueIndex());
    CommandBuffer *commandBuffer = commandBufferLease.get();

    commandBuffer->beginSecondary(inheritance);

    if (terrain && terrain->isInitialized()) {
        recordTerrainCommands(commandBuffer, activeScene, camera, *terrain, currentFrame);
    }

    recordEntityCommands(commandBuffer, context);

    commandBuffer->end();

    return commandBufferLease;
}

void GBufferPass::recordEntityCommands(CommandBuffer *secondaryCb, const RenderPassContext &context)
{
    RAPTURE_PROFILE_FUNCTION();

    Scene &activeScene = *context.scene;
    ecs::EntityAccessor camera = context.camera;
    uint32_t currentFrame = context.frameInFlight;
    FrustumDrawList *cameraDrawList = context.cameraDrawList;

    MaterialPipelineManager &materialPipelines = MaterialManager::getPipelineManager();

    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width = static_cast<float>(m_width);
    viewport.height = static_cast<float>(m_height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(secondaryCb->getCommandBufferVk(), 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.offset = {0, 0};
    scissor.extent = {static_cast<uint32_t>(m_width), static_cast<uint32_t>(m_height)};
    vkCmdSetScissor(secondaryCb->getCommandBufferVk(), 0, 1, &scissor);

    auto &renderData = *(activeScene.getRenderData());
    uint32_t meshSSBOIndex = renderData.getMeshes().getDescriptorIndex(currentFrame);
    uint32_t cameraSSBOIndex = renderData.getCameras().getDescriptorIndex(currentFrame);
    uint32_t cameraSlot = renderData.getCameraSlot(camera.getEntity());
    if (cameraSlot == UINT32_MAX) {
        RP_CORE_WARN("gbuffer: camera entity {} has no slot, drawing from slot 0", static_cast<uint32_t>(camera.getEntity()));
    }
    uint32_t cameraSlotIndex = (cameraSlot != UINT32_MAX) ? cameraSlot : 0;
    uint32_t skeletonSSBOIndex = renderData.getSkeletonInstanceManager().getBindlessIndex();

    std::span<const FrustumDrawList::DrawPacket> packets = cameraDrawList->getPackets(currentFrame);
    std::span<const FrustumDrawList::VertexInput> vertexInputs = cameraDrawList->getVertexInputs(currentFrame);

    m_pipelineOfPacket.clear();
    for (const FrustumDrawList::DrawPacket &packet : packets) {
        bool hasJoints = vertexInputs[packet.vertexInputIndex].hasJoints;
        const MaterialPipeline *materialPipeline =
            materialPipelines.getPipeline(packet.materialGraphId, hasJoints ? MRP_SKINNED_GBUFFER : MRP_GBUFFER);
        m_pipelineOfPacket.push_back(materialPipeline != nullptr ? materialPipeline->pipeline.get() : nullptr);
    }
    m_drawList->build(*cameraDrawList, currentFrame, m_pipelineOfPacket);

    GBufferPushConstants pushConstants{};
    pushConstants.batchInfoBufferIndex = cameraDrawList->getObjectInfoBufferIndex(currentFrame);
    pushConstants.cameraSSBOIndex = cameraSSBOIndex;
    pushConstants.cameraSlotIndex = cameraSlotIndex;
    pushConstants.meshSSBOIndex = meshSSBOIndex;
    pushConstants.skeletonSSBOIndex = skeletonSSBOIndex;

    GraphicsPipeline *boundPipeline = nullptr;
    uint32_t boundVertexInput = UINT32_MAX;

    for (const IndirectDrawCall &call : m_drawList->getIndirectDrawCalls()) {
        RAPTURE_PROFILE_SCOPE("Indirect Draw Call");

        if (call.pipeline == nullptr) {
            continue;
        }

        if (call.pipeline != boundPipeline) {
            call.pipeline->bind(secondaryCb->getCommandBufferVk());

            // every material pipeline shares the set layouts, so the sets stay bound across later pipeline switches
            if (boundPipeline == nullptr) {
                m_rc->descriptorManager->bindSet(0, secondaryCb, *call.pipeline); // camera stuff
                m_rc->descriptorManager->bindSet(1, secondaryCb, *call.pipeline); // materials
                m_rc->descriptorManager->bindSet(2, secondaryCb, *call.pipeline); // model data
                m_rc->descriptorManager->bindSet(3, secondaryCb, *call.pipeline); // bindless textures for the material stuff
            }
            vkCmdPushConstants(secondaryCb->getCommandBufferVk(), call.pipeline->getPipelineLayoutVk(),
                               call.pipeline->getPushConstantStages(), 0, sizeof(GBufferPushConstants), &pushConstants);
            boundPipeline = call.pipeline;
        }

        if (call.vertexInputIndex != boundVertexInput) {
            FrustumDrawList::bindVertexInput(secondaryCb, vertexInputs[call.vertexInputIndex]);
            boundVertexInput = call.vertexInputIndex;
        }

        m_drawList->recordIndirectDrawCall(secondaryCb, call);
    }
}

void GBufferPass::updateAttachments(const RenderPassContext &context)
{
    uint32_t frame = context.frameInFlight;
    m_currentFrame = frame;

    RenderPassAttachment colorAttachment;
    colorAttachment.loadOp = RenderPassAttachmentLoadOp::CLEAR;
    colorAttachment.storeOp = RenderPassAttachmentStoreOp::STORE;
    colorAttachment.clearColor = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);

    m_attachments.colorAttachments.clear();
    m_attachments.colorAttachments.reserve(GBUFFER_ATTACHMENT_COUNT);

    colorAttachment.target = m_normalTextures[frame].get();
    m_attachments.colorAttachments.push_back(colorAttachment);

    colorAttachment.target = m_albedoSpecTextures[frame].get();
    m_attachments.colorAttachments.push_back(colorAttachment);

    colorAttachment.target = m_materialTextures[frame].get();
    m_attachments.colorAttachments.push_back(colorAttachment);

    colorAttachment.target = m_shadingModelTextures[frame].get();
    m_attachments.colorAttachments.push_back(colorAttachment);

    // the prepass laid this frame's depth down already, so it is loaded rather than cleared
    m_attachments.depthAttachment.target = context.targets->depthStencil;
    m_attachments.depthAttachment.loadOp = RenderPassAttachmentLoadOp::LOAD;
    m_attachments.depthAttachment.storeOp = RenderPassAttachmentStoreOp::STORE;

    m_attachments.stencilAttachment = m_attachments.depthAttachment;
}

void GBufferPass::onResize(uint32_t width, uint32_t height)
{
    // TODO: the renderer currently destroys and rebuilds every pass on resize, so only the size is
    // updated here. Recreate the textures and pipelines in place once passes outlive a resize, which
    // is also what shader/pipeline hot reloading needs.
    m_width = static_cast<float>(width);
    m_height = static_cast<float>(height);
}

void GBufferPass::createTextures()
{
    TextureSpecification normalSpec;
    normalSpec.graphicsQueueOnly = true;
    normalSpec.width = static_cast<uint32_t>(m_width);
    normalSpec.height = static_cast<uint32_t>(m_height);
    normalSpec.format = TextureFormat::RGBA16F;
    normalSpec.type = TextureType::TEXTURE2D;
    normalSpec.srgb = false;

    TextureSpecification albedoSpec;
    albedoSpec.graphicsQueueOnly = true;
    albedoSpec.width = static_cast<uint32_t>(m_width);
    albedoSpec.height = static_cast<uint32_t>(m_height);
    albedoSpec.format = TextureFormat::RGBA8;
    albedoSpec.type = TextureType::TEXTURE2D;
    albedoSpec.srgb = true;

    TextureSpecification materialSpec;
    materialSpec.graphicsQueueOnly = true;
    materialSpec.width = static_cast<uint32_t>(m_width);
    materialSpec.height = static_cast<uint32_t>(m_height);
    materialSpec.format = TextureFormat::RGBA8;
    materialSpec.type = TextureType::TEXTURE2D;
    materialSpec.srgb = false;

    TextureSpecification shadingModelSpec;
    shadingModelSpec.graphicsQueueOnly = true;
    shadingModelSpec.width = static_cast<uint32_t>(m_width);
    shadingModelSpec.height = static_cast<uint32_t>(m_height);
    shadingModelSpec.format = TextureFormat::RGBA8;
    shadingModelSpec.type = TextureType::TEXTURE2D;
    shadingModelSpec.srgb = false;

    // Create textures for each frame in flight
    for (uint32_t i = 0; i < m_framesInFlight; i++) {
        m_normalTextures.push_back(std::make_unique<Texture>(normalSpec));
        m_albedoSpecTextures.push_back(std::make_unique<Texture>(albedoSpec));
        m_materialTextures.push_back(std::make_unique<Texture>(materialSpec));
        m_shadingModelTextures.push_back(std::make_unique<Texture>(shadingModelSpec));
    }
}

void GBufferPass::bindGBufferTexturesToBindlessSet()
{

    // Resize the index vectors
    m_normalTextureIndices.resize(m_framesInFlight);
    m_albedoTextureIndices.resize(m_framesInFlight);
    m_materialTextureIndices.resize(m_framesInFlight);
    m_shadingModelTextureIndices.resize(m_framesInFlight);

    // Add each texture to the bindless set and store the indices
    for (uint32_t i = 0; i < m_framesInFlight; i++) {
        m_normalTextureIndices[i] = m_normalTextures[i]->getBindlessIndex();
        m_albedoTextureIndices[i] = m_albedoSpecTextures[i]->getBindlessIndex();
        m_materialTextureIndices[i] = m_materialTextures[i]->getBindlessIndex();
        m_shadingModelTextureIndices[i] = m_shadingModelTextures[i]->getBindlessIndex();

        if (m_normalTextureIndices[i] == UINT32_MAX || m_albedoTextureIndices[i] == UINT32_MAX ||
            m_materialTextureIndices[i] == UINT32_MAX || m_shadingModelTextureIndices[i] == UINT32_MAX) {
            RP_CORE_ERROR("Failed to add GBuffer texture(s) to bindless array for frame {}", i);
        }
    }
}

void GBufferPass::recordTerrainCommands(CommandBuffer *commandBuffer, Scene &activeScene, ecs::EntityAccessor camera,
                                        TerrainGenerator &terrain, uint32_t currentFrame)
{
    (void)activeScene;
    RAPTURE_PROFILE_FUNCTION();

    if (!terrain.isInitialized()) {
        return;
    }

    if (!camera.isValid()) {
        return;
    }

    auto *cameraComp = camera.tryRead<CameraComponent>();
    if (cameraComp == nullptr) {
        return;
    }

    // Without a material there is no graph to shade with, and the index would read past the buffer
    uint32_t materialIndex = terrain.getMaterialIndex();
    if (materialIndex == UINT32_MAX) {
        return;
    }

    const MaterialPipeline *terrainPipeline =
        MaterialManager::getPipelineManager().getPipeline(terrain.getMaterial()->getData().graphId, MRP_TERRAIN_GBUFFER);
    if (terrainPipeline == nullptr) {
        return;
    }

    terrainPipeline->pipeline->bind(commandBuffer->getCommandBufferVk());

    auto &app = Application::getInstance();
    auto &vc = app.getVulkanContext();
    if (vc.isExtendedDynamicState3Enabled() && vc.vkCmdSetPolygonModeEXT) {
        VkPolygonMode mode = terrain.isWireframe() ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
        vc.vkCmdSetPolygonModeEXT(commandBuffer->getCommandBufferVk(), mode);
    }

    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width = static_cast<float>(m_width);
    viewport.height = static_cast<float>(m_height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer->getCommandBufferVk(), 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.offset = {0, 0};
    scissor.extent = {static_cast<uint32_t>(m_width), static_cast<uint32_t>(m_height)};
    vkCmdSetScissor(commandBuffer->getCommandBufferVk(), 0, 1, &scissor);

    m_rc->descriptorManager->bindSet(0, commandBuffer, *terrainPipeline->pipeline); // Camera + chunk data SSBOs
    m_rc->descriptorManager->bindSet(1, commandBuffer, *terrainPipeline->pipeline); // Materials
    m_rc->descriptorManager->bindSet(3, commandBuffer, *terrainPipeline->pipeline); // Bindless textures

    const auto &terrainConfig = terrain.getConfig();

    uint32_t chunkDataBufferIndex = terrain.getChunkDataBuffer()->getBindlessIndex();
    uint32_t continentalnessIndex = terrain.getNoiseTexture(CONTINENTALNESS)->getBindlessIndex();
    uint32_t erosionIndex = 0;
    uint32_t peaksValleysIndex = 0;
    uint32_t splineCurveIndex = 0;

    if (terrainConfig.hmType == HM_CEPV) {
        erosionIndex = terrain.getNoiseTexture(EROSION)->getBindlessIndex();
        peaksValleysIndex = terrain.getNoiseTexture(PEAKS_VALLEYS)->getBindlessIndex();
        splineCurveIndex = terrain.getSplineCurveTexture()->getBindlessIndex();
    }
    auto *cullBuffers = terrain.getCullBuffers(currentFrame);
    if (!cullBuffers || !cullBuffers->drawCountBuffer) {
        return;
    }

    VkBuffer countBuffer = cullBuffers->drawCountBuffer->getBufferVk();

    for (uint32_t lod = 0; lod < TERRAIN_LOD_COUNT; ++lod) {
        if (!cullBuffers->indirectBuffers[lod]) {
            continue;
        }

        vkCmdBindIndexBuffer(commandBuffer->getCommandBufferVk(), terrain.getIndexBuffer(lod), 0, VK_INDEX_TYPE_UINT32);

        TerrainGBufferPushConstants pc{};
        auto &terrainRenderData = *(activeScene.getRenderData());
        pc.cameraSSBOIndex = terrainRenderData.getCameras().getDescriptorIndex(currentFrame);
        uint32_t cameraSlot = terrainRenderData.getCameraSlot(camera.getEntity());
        pc.cameraSlotIndex = (cameraSlot != UINT32_MAX) ? cameraSlot : 0;
        pc.chunkDataBufferIndex = chunkDataBufferIndex;
        pc.continentalnessIndex = continentalnessIndex;
        pc.erosionIndex = erosionIndex;
        pc.peaksValleysIndex = peaksValleysIndex;
        pc.splineCurveIndex = splineCurveIndex;
        pc.useMultiNoise = terrainConfig.hmType == HM_CEPV ? 1u : 0u;
        pc.lodResolution = getTerrainLODResolution(lod);
        pc.heightScale = terrainConfig.heightScale;
        pc.terrainWorldSize = terrainConfig.terrainWorldSize;
        pc.materialIndex = materialIndex;

        vkCmdPushConstants(commandBuffer->getCommandBufferVk(), terrainPipeline->pipeline->getPipelineLayoutVk(),
                           terrainPipeline->pipeline->getPushConstantStages(), 0, sizeof(TerrainGBufferPushConstants), &pc);

        VkBuffer indirectBuffer = cullBuffers->indirectBuffers[lod]->getBufferVk();
        VkDeviceSize countOffset = lod * sizeof(uint32_t);
        uint32_t maxDrawCount = cullBuffers->indirectCapacities[lod];

        vkCmdDrawIndexedIndirectCount(commandBuffer->getCommandBufferVk(), indirectBuffer, 0, countBuffer, countOffset,
                                      maxDrawCount, sizeof(VkDrawIndexedIndirectCommand));
    }
}

} // namespace Rapture
