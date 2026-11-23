#include "renderer/deferred/GBufferPass.h"

#include "assets/materials/MaterialPipelineManager.h"
#include "gpu/descriptors/DescriptorManager.h"

#include "renderer/generators/terrain/TerrainGenerator.h"
#include <rapture/app/Application.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/MaterialInstance.h>
#include <rapture/core/ecs/entity_accessor.h>
#include <rapture/core/utils/EnginePaths.h>
#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/renderer/generators/terrain/TerrainTypes.h>
#include <rapture/scene/components/Components.h>
#include <rapture/scene/render_data/SceneRenderData.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string_view>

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

static constexpr std::string_view GLSL_SHADER_DIRECTORY = "glsl";
static constexpr std::string_view MESH_VERTEX_SHADER = "GBuffer.vs.glsl";
static constexpr std::string_view MESH_FRAGMENT_SHADER = "GBuffer.fs.glsl";
static constexpr std::string_view TERRAIN_VERTEX_SHADER = "terrain/terrain_gbuffer.vs.glsl";
static constexpr std::string_view TERRAIN_FRAGMENT_SHADER = "terrain/terrain_gbuffer.fs.glsl";
static constexpr std::string_view SKINNED_MESH_MACRO = "IS_SKINNED_MESH";

MaterialPipelineKind GBufferPass::s_meshPipelineKind = INVALID_MATERIAL_PIPELINE_KIND;
MaterialPipelineKind GBufferPass::s_skinnedMeshPipelineKind = INVALID_MATERIAL_PIPELINE_KIND;
MaterialPipelineKind GBufferPass::s_terrainPipelineKind = INVALID_MATERIAL_PIPELINE_KIND;

/**
 * @brief Create the G-buffer pipeline state around a compiled material shader
 */
static std::unique_ptr<GraphicsPipeline> s_createGBufferPipeline(Shader &shader, bool terrain)
{
    VulkanContext &vc = Application::getInstance().getVulkanContext();

    std::vector<VkDynamicState> dynamicStates = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    if (!terrain) {
        dynamicStates.push_back(VK_DYNAMIC_STATE_VERTEX_INPUT_EXT);
    } else if (vc.isExtendedDynamicState3Enabled()) {
        dynamicStates.push_back(VK_DYNAMIC_STATE_POLYGON_MODE_EXT);
    }

    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = static_cast<uint32_t>(dynamicStates.size());
    dynamicState.pDynamicStates = dynamicStates.data();

    // vertices are pulled in the vertex shader, and terrain builds them from gl_VertexIndex and the heightmap
    VkPipelineVertexInputStateCreateInfo vertexInputInfo{};
    vertexInputInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    inputAssembly.primitiveRestartEnable = VK_FALSE;

    // viewport and scissor are dynamic, these only fill the counts
    VkViewport viewport{0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f};
    VkRect2D scissor{{0, 0}, {1, 1}};

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.pViewports = &viewport;
    viewportState.scissorCount = 1;
    viewportState.pScissors = &scissor;

    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.depthClampEnable = VK_FALSE;
    rasterizer.rasterizerDiscardEnable = VK_FALSE;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.lineWidth = 1.0f;
    rasterizer.cullMode = VK_CULL_MODE_BACK_BIT;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.depthBiasEnable = VK_FALSE;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.sampleShadingEnable = VK_FALSE;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    const FramebufferSpecification framebufferSpec = GBufferPass::getFramebufferSpecification();

    VkPipelineColorBlendAttachmentState colorBlendAttachment{};
    colorBlendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    colorBlendAttachment.blendEnable = VK_FALSE;
    std::vector<VkPipelineColorBlendAttachmentState> colorBlendAttachments(framebufferSpec.colorAttachments.size(),
                                                                           colorBlendAttachment);

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.logicOpEnable = VK_FALSE;
    colorBlending.logicOp = VK_LOGIC_OP_COPY;
    colorBlending.attachmentCount = static_cast<uint32_t>(colorBlendAttachments.size());
    colorBlending.pAttachments = colorBlendAttachments.data();

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    depthStencil.depthBoundsTestEnable = VK_FALSE;
    depthStencil.stencilTestEnable = VK_FALSE;
    depthStencil.minDepthBounds = 0.0f;
    depthStencil.maxDepthBounds = 1.0f;

    GraphicsPipelineConfiguration config;
    config.dynamicState = dynamicState;
    config.inputAssemblyState = inputAssembly;
    config.viewportState = viewportState;
    config.rasterizationState = rasterizer;
    config.multisampleState = multisampling;
    config.colorBlendState = colorBlending;
    config.vertexInputState = vertexInputInfo;
    config.depthStencilState = depthStencil;
    config.framebufferSpec = framebufferSpec;
    config.shader = &shader;

    return std::make_unique<GraphicsPipeline>(config);
}

/**
 * @brief Compile one base material's G-buffer shader and build its pipeline
 */
static std::unique_ptr<MaterialPipeline> s_buildGBufferMaterialPipeline(ShaderCompileInfo compileInfo, std::string_view vertexShader,
                                                                        std::string_view fragmentShader, bool terrain)
{
    const std::filesystem::path glslDirectory = EnginePaths::shaderDirectory() / GLSL_SHADER_DIRECTORY;
    compileInfo.includePath = glslDirectory;

    const std::filesystem::path fragmentPath = glslDirectory / fragmentShader;
    auto built = std::make_unique<MaterialPipeline>();
    auto shader = std::make_unique<Shader>(glslDirectory / vertexShader, fragmentPath, std::move(compileInfo));
    if (!shader->isReady()) {
        RP_CORE_ERROR("Failed to compile the material shader from {}", fragmentPath.string());
        return nullptr;
    }

    built->pipeline = s_createGBufferPipeline(*shader, terrain);
    built->shader = std::move(shader);
    return built;
}

void GBufferPass::registerMaterialPipelines(MaterialPipelineManager &pipelines)
{
    s_meshPipelineKind = pipelines.registerPipelineKind({
        .domain = GD_SURFACE,
        .graphPass = GP_GBUFFER,
        .buildPipeline =
            [](ShaderCompileInfo compileInfo) {
                return s_buildGBufferMaterialPipeline(std::move(compileInfo), MESH_VERTEX_SHADER, MESH_FRAGMENT_SHADER, false);
            },
    });
    s_skinnedMeshPipelineKind = pipelines.registerPipelineKind({
        .domain = GD_SURFACE,
        .graphPass = GP_GBUFFER,
        .buildPipeline =
            [](ShaderCompileInfo compileInfo) {
                compileInfo.macros.emplace_back(std::string(SKINNED_MESH_MACRO));
                return s_buildGBufferMaterialPipeline(std::move(compileInfo), MESH_VERTEX_SHADER, MESH_FRAGMENT_SHADER, false);
            },
    });
    s_terrainPipelineKind = pipelines.registerPipelineKind({
        .domain = GD_TERRAIN,
        .graphPass = GP_GBUFFER,
        .buildPipeline =
            [](ShaderCompileInfo compileInfo) {
                return s_buildGBufferMaterialPipeline(std::move(compileInfo), TERRAIN_VERTEX_SHADER, TERRAIN_FRAGMENT_SHADER, true);
            },
    });
}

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
        MaterialPipelineKind kind = hasJoints ? s_skinnedMeshPipelineKind : s_meshPipelineKind;
        m_pipelineOfPacket.push_back(materialPipelines.getPipeline<GraphicsPipeline>(packet.materialGraphId, kind));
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

    GraphicsPipeline *terrainPipeline = MaterialManager::getPipelineManager().getPipeline<GraphicsPipeline>(
        terrain.getMaterial()->getData().graphId, s_terrainPipelineKind);
    if (terrainPipeline == nullptr) {
        return;
    }

    terrainPipeline->bind(commandBuffer->getCommandBufferVk());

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

    m_rc->descriptorManager->bindSet(0, commandBuffer, *terrainPipeline); // Camera + chunk data SSBOs
    m_rc->descriptorManager->bindSet(1, commandBuffer, *terrainPipeline); // Materials
    m_rc->descriptorManager->bindSet(3, commandBuffer, *terrainPipeline); // Bindless textures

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

        vkCmdPushConstants(commandBuffer->getCommandBufferVk(), terrainPipeline->getPipelineLayoutVk(),
                           terrainPipeline->getPushConstantStages(), 0, sizeof(TerrainGBufferPushConstants), &pc);

        VkBuffer indirectBuffer = cullBuffers->indirectBuffers[lod]->getBufferVk();
        VkDeviceSize countOffset = lod * sizeof(uint32_t);
        uint32_t maxDrawCount = cullBuffers->indirectCapacities[lod];

        vkCmdDrawIndexedIndirectCount(commandBuffer->getCommandBufferVk(), indirectBuffer, 0, countBuffer, countOffset,
                                      maxDrawCount, sizeof(VkDrawIndexedIndirectCommand));
    }
}

} // namespace Rapture
