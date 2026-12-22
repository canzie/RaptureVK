#include "renderer/gi/ddgi/DynamicDiffuseGI.h"

#include <rapture/core/utils/EnginePaths.h>

#include "assets/materials/MaterialPipelineManager.h"
#include "gpu/descriptors/DescriptorManager.h"
#include "renderer/gi/ddgi/DDGICommon.h"
#include <rapture/app/Application.h>
#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>
#include <rapture/gpu/command_buffers/CommandPool.h>
#include <rapture/gpu/descriptors/DescriptorBinding.h>
#include <rapture/gpu/descriptors/DescriptorSet.h>
#include <rapture/gpu/textures/Texture.h>
#include <rapture/gpu/textures/TextureCommon.h>
#include <rapture/scene/Scene.h>
#include <rapture/scene/components/Components.h>
#include <rapture/scene/instances/Environment.h>
#include <rapture/scene/render_data/SceneRenderData.h>

#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/core/utils/rp_assert.h>

#include <array>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <initializer_list>
#include <memory>
#include <random>
#include <string_view>
#include <thread>

namespace Rapture {

static constexpr std::string_view PROBE_HIT_SHADING_SHADER = "glsl/ddgi/ProbeHitShading.cs.glsl";
static constexpr std::string_view PROBE_HIT_RANGES_MACRO = "DDGI_PROBE_HIT_RANGES";
static constexpr std::string_view PROBE_HIT_SCATTER_MACRO = "DDGI_PROBE_HIT_SCATTER";

// Matches local_size_x of the scatter kernel (ProbeHitSort.cs.glsl)
static constexpr uint32_t PROBE_HIT_SCATTER_GROUP_SIZE = 64;

// Mirror of ProbeHitSortKey (ProbeHitCommon.glsl)
struct ProbeHitSortKey {
    alignas(4) uint32_t graph;
    alignas(4) uint32_t rankInGraph;
};

// Mirror of ProbeRayHit (ProbeHitCommon.glsl)
struct ProbeRayHit {
    alignas(4) uint32_t instanceCustomIndex;
    alignas(4) uint32_t geometryIndex;
    alignas(4) uint32_t primitiveIndex;
    alignas(4) uint32_t packedBarycentrics;
    alignas(4) float hitDistance;
};

// Push constants for DDGI compute shaders
struct DDGITracePushConstants {
    uint32_t skyboxTextureIndex;
    uint32_t tlasIndex;
    uint32_t probeOffsetHandle;
    uint32_t probeClassificationHandle;
    float skyIntensity;
    uint32_t volumeSlot;
    uint32_t probeHitSortKeyBufferIndex;
    uint32_t probeRayHitBufferIndex;
    uint32_t graphRangeBufferIndex;
};

struct DDGIProbeHitSortPushConstants {
    uint32_t probeHitSortKeyBufferIndex;
    uint32_t graphRangeBufferIndex;
    uint32_t rayListBufferIndex;
    uint32_t shadingDispatchBufferIndex;
    uint32_t rayCount;
};

struct DDGIProbeHitShadingPushConstants {
    uint32_t lightDataSSBOIndex;
    uint32_t lightStaticCount;
    uint32_t lightDynamicOffset;
    uint32_t lightDynamicCount;
    uint32_t prevRadianceIndex;
    uint32_t prevVisibilityIndex;
    uint32_t probeOffsetHandle;
    uint32_t probeClassificationHandle;
    uint32_t volumeSlot;
    uint32_t probeRayHitBufferIndex;
    uint32_t graphRangeBufferIndex;
    uint32_t rayListBufferIndex;
    uint32_t graph;
};

struct DDGIBlendPushConstants {
    uint32_t prevTextureIndex;
    uint32_t rayDataIndex;
    uint32_t probeClassificationHandle;
    uint32_t volumeSlot;
};

struct DDGIClassifyPushConstants {
    uint32_t rayDataIndex;
    uint32_t probeOffsetHandle;
    uint32_t volumeSlot;
};

struct DDGIRelocatePushConstants {
    uint32_t rayDataIndex;
    uint32_t volumeSlot;
    uint32_t prevOffsetIndex;
};

static constexpr VkPipelineStageFlags PROBE_TEXTURE_READER_STAGES =
    VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;

static void s_recordMemoryBarrier(CommandBuffer *commandBuffer, VkPipelineStageFlags srcStages, VkAccessFlags srcAccess,
                                  VkPipelineStageFlags dstStages, VkAccessFlags dstAccess)
{
    VkMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    barrier.srcAccessMask = srcAccess;
    barrier.dstAccessMask = dstAccess;
    vkCmdPipelineBarrier(commandBuffer->getCommandBufferVk(), srcStages, dstStages, 0, 1, &barrier, 0, nullptr, 0, nullptr);
}

MaterialPipelineKind DynamicDiffuseGI::s_probeHitShadingPipelineKind = INVALID_MATERIAL_PIPELINE_KIND;

/**
 * @brief Compile one base material's probe hit shading shader and build its pipeline
 */
static std::unique_ptr<MaterialPipeline> s_buildProbeHitShadingPipeline(ShaderCompileInfo compileInfo)
{
    compileInfo.includePath = EnginePaths::shaderDirectory() / "glsl";

    const std::filesystem::path shaderPath = EnginePaths::shaderDirectory() / PROBE_HIT_SHADING_SHADER;
    auto shader = std::make_unique<Shader>(shaderPath, std::move(compileInfo));
    if (!shader->isReady()) {
        RP_CORE_ERROR("Failed to compile the material shader from {}", shaderPath.string());
        return nullptr;
    }

    ComputePipelineConfiguration config;
    config.shader = shader.get();
    auto built = std::make_unique<MaterialPipeline>();
    built->pipeline = std::make_unique<ComputePipeline>(config);
    built->shader = std::move(shader);
    return built;
}

void DynamicDiffuseGI::registerMaterialPipelines(MaterialPipelineManager &pipelines)
{
    s_probeHitShadingPipelineKind = pipelines.registerPipelineKind({
        .domain = GD_SURFACE,
        .graphPass = GP_DIFFUSE,
        .source = MPS_GRAPH,
        .buildPipeline = s_buildProbeHitShadingPipeline,
    });
}

DynamicDiffuseGI::DynamicDiffuseGI(uint32_t framesInFlight)
    : m_DDGI_ProbeTraceShader(nullptr), m_DDGI_ProbeIrradianceBlendingShader(nullptr), m_DDGI_ProbeDistanceBlendingShader(nullptr),
      m_DDGI_ProbeRelocationShader(nullptr), m_DDGI_ProbeClassificationShader(nullptr), m_DDGI_ProbeTracePipeline(nullptr),
      m_DDGI_ProbeIrradianceBlendingPipeline(nullptr), m_DDGI_ProbeDistanceBlendingPipeline(nullptr),
      m_DDGI_ProbeRelocationPipeline(nullptr), m_DDGI_ProbeClassificationPipeline(nullptr), m_framesInFlight(framesInFlight),
      m_meshCount(0), m_skyboxTexture(nullptr), m_skyIntensity(1.0f), m_probeTraceDescriptorSet(nullptr)
{
    m_defaultSkyboxTexture = Texture::createDefaultWhiteCubemapTexture();
    m_skyboxTexture = m_defaultSkyboxTexture.get();

    auto &app = Application::getInstance();
    auto &vc = app.getVulkanContext();
    m_rc = &vc.getRenderContext();
    m_allocator = vc.getVmaAllocator();
    m_graphicsQueue = vc.getGraphicsQueue();
    m_device = vc.getLogicalDevice();

    createPipelines();

    initProbeInfoBuffer();
    initTextures();
    initProbeHitBuffers();
}

DynamicDiffuseGI::~DynamicDiffuseGI() {}

void DynamicDiffuseGI::createPipelines()
{

    auto shaderDir = EnginePaths::shaderDirectory();

    ShaderImportConfig shaderIrradianceBlendConfig;
    shaderIrradianceBlendConfig.compileInfo.macros.push_back({"DDGI_BLEND_RADIANCE"});
    shaderIrradianceBlendConfig.compileInfo.macros.push_back({"DDGI_ENABLE_PROBE_CLASSIFICATION"});
    shaderIrradianceBlendConfig.compileInfo.includePath = shaderDir / "glsl/ddgi/";
    ShaderImportConfig shaderDistanceBlendConfig;
    shaderDistanceBlendConfig.compileInfo.macros.push_back({"DDGI_BLEND_DISTANCE"});
    shaderDistanceBlendConfig.compileInfo.macros.push_back({"DDGI_ENABLE_PROBE_CLASSIFICATION"});
    shaderDistanceBlendConfig.compileInfo.includePath = shaderDir / "glsl/ddgi/";

    ShaderImportConfig shaderBaseProbeConfig;
    shaderBaseProbeConfig.compileInfo.includePath = shaderDir / "glsl/ddgi/";

    // the probe ray shaders pull in common/ headers, so they resolve includes from the glsl root
    ShaderImportConfig probeTraceConfigImport;
    probeTraceConfigImport.compileInfo.includePath = shaderDir / "glsl/";
    ShaderImportConfig probeHitRangesConfig;
    probeHitRangesConfig.compileInfo.includePath = shaderDir / "glsl/";
    probeHitRangesConfig.compileInfo.macros.emplace_back(std::string(PROBE_HIT_RANGES_MACRO));
    ShaderImportConfig probeHitScatterConfig;
    probeHitScatterConfig.compileInfo.includePath = shaderDir / "glsl/";
    probeHitScatterConfig.compileInfo.macros.emplace_back(std::string(PROBE_HIT_SCATTER_MACRO));

    m_DDGI_ProbeTraceShader =
        AssetManager::importAsset<AShader>(shaderDir / "glsl/ddgi/ProbeTrace.cs.glsl", probeTraceConfigImport);
    m_DDGI_ProbeIrradianceBlendingShader =
        AssetManager::importAsset<AShader>(shaderDir / "glsl/ddgi/ProbeBlending.cs.glsl", shaderIrradianceBlendConfig);
    m_DDGI_ProbeDistanceBlendingShader =
        AssetManager::importAsset<AShader>(shaderDir / "glsl/ddgi/ProbeBlending.cs.glsl", shaderDistanceBlendConfig);
    m_DDGI_ProbeRelocationShader =
        AssetManager::importAsset<AShader>(shaderDir / "glsl/ddgi/ProbeRelocation.cs.glsl", shaderBaseProbeConfig);
    m_DDGI_ProbeClassificationShader =
        AssetManager::importAsset<AShader>(shaderDir / "glsl/ddgi/ProbeClassification.cs.glsl", shaderBaseProbeConfig);
    m_probeHitRangesShader = AssetManager::importAsset<AShader>(shaderDir / "glsl/ddgi/ProbeHitSort.cs.glsl", probeHitRangesConfig);
    m_probeHitScatterShader = AssetManager::importAsset<AShader>(shaderDir / "glsl/ddgi/ProbeHitSort.cs.glsl", probeHitScatterConfig);

    ComputePipelineConfiguration probeTraceConfig;
    probeTraceConfig.shader = m_DDGI_ProbeTraceShader.operator->();
    ComputePipelineConfiguration probeIrradianceBlendingConfig;
    probeIrradianceBlendingConfig.shader = m_DDGI_ProbeIrradianceBlendingShader.operator->();
    ComputePipelineConfiguration probeDistanceBlendingConfig;
    probeDistanceBlendingConfig.shader = m_DDGI_ProbeDistanceBlendingShader.operator->();
    ComputePipelineConfiguration probeRelocationConfig;
    probeRelocationConfig.shader = m_DDGI_ProbeRelocationShader.operator->();
    ComputePipelineConfiguration probeClassificationConfig;
    probeClassificationConfig.shader = m_DDGI_ProbeClassificationShader.operator->();
    ComputePipelineConfiguration probeHitRangesPipelineConfig;
    probeHitRangesPipelineConfig.shader = m_probeHitRangesShader.operator->();
    ComputePipelineConfiguration probeHitScatterPipelineConfig;
    probeHitScatterPipelineConfig.shader = m_probeHitScatterShader.operator->();

    m_DDGI_ProbeTracePipeline = std::make_unique<ComputePipeline>(probeTraceConfig);
    m_DDGI_ProbeIrradianceBlendingPipeline = std::make_unique<ComputePipeline>(probeIrradianceBlendingConfig);
    m_DDGI_ProbeDistanceBlendingPipeline = std::make_unique<ComputePipeline>(probeDistanceBlendingConfig);
    m_DDGI_ProbeRelocationPipeline = std::make_unique<ComputePipeline>(probeRelocationConfig);
    m_DDGI_ProbeClassificationPipeline = std::make_unique<ComputePipeline>(probeClassificationConfig);
    m_probeHitRangesPipeline = std::make_unique<ComputePipeline>(probeHitRangesPipelineConfig);
    m_probeHitScatterPipeline = std::make_unique<ComputePipeline>(probeHitScatterPipelineConfig);
}

DDGIProbeTextureIndices DynamicDiffuseGI::getPublishedProbeTextureIndices() const
{
    return m_probeTextureSets[m_publishedSetIndex.load(std::memory_order_acquire)].indices;
}

void DynamicDiffuseGI::clearTextures()
{
    CommandBufferLease commandBufferLease =
        m_rc->commandPoolManager->leasePrimary(Application::getInstance().getVulkanContext().getGraphicsQueueIndex());
    CommandBuffer *commandBuffer = commandBufferLease.get();

    if (commandBuffer->begin(VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT) != VK_SUCCESS) {
        RP_CORE_ERROR("Failed to begin command buffer");
        return;
    }

    VkImageSubresourceRange subresourceRange;
    subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    subresourceRange.baseMipLevel = 0;
    subresourceRange.levelCount = 1;
    subresourceRange.baseArrayLayer = 0;
    subresourceRange.layerCount = m_ProbeVolume.gridDimensions.y;

    std::vector<Texture *> probeTextures;
    for (ProbeTextureSet &set : m_probeTextureSets) {
        probeTextures.push_back(set.irradiance.get());
        probeTextures.push_back(set.visibility.get());
        probeTextures.push_back(set.offset.get());
        probeTextures.push_back(set.classification.get());
    }

    std::vector<VkImageMemoryBarrier> layoutTransitions;
    for (Texture *texture : probeTextures) {
        layoutTransitions.push_back(
            texture->getImageMemoryBarrier(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT));
    }

    vkCmdPipelineBarrier(commandBuffer->getCommandBufferVk(), VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                         0, nullptr, 0, nullptr, static_cast<uint32_t>(layoutTransitions.size()), layoutTransitions.data());

    VkClearColorValue clearColor = {{0.0f, 0.0f, 0.0f, 0.0f}};
    VkClearColorValue clearColorUint = {{0u, 0u, 0u, 0u}};

    for (ProbeTextureSet &set : m_probeTextureSets) {
        vkCmdClearColorImage(commandBuffer->getCommandBufferVk(), set.irradiance->getImage(), VK_IMAGE_LAYOUT_GENERAL, &clearColor, 1,
                             &subresourceRange);
        vkCmdClearColorImage(commandBuffer->getCommandBufferVk(), set.visibility->getImage(), VK_IMAGE_LAYOUT_GENERAL, &clearColor, 1,
                             &subresourceRange);
        vkCmdClearColorImage(commandBuffer->getCommandBufferVk(), set.classification->getImage(), VK_IMAGE_LAYOUT_GENERAL,
                             &clearColorUint, 1, &subresourceRange);
        // relocation reads the previous offset and writes it back when the clamp rejects the new one,
        // so anything left here is kept for the lifetime of the volume
        vkCmdClearColorImage(commandBuffer->getCommandBufferVk(), set.offset->getImage(), VK_IMAGE_LAYOUT_GENERAL, &clearColor, 1,
                             &subresourceRange);
    }

    std::vector<VkImageMemoryBarrier> readTransitions;
    for (Texture *texture : probeTextures) {
        readTransitions.push_back(texture->getImageMemoryBarrier(VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                                                 VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT));
    }
    readTransitions.push_back(m_RayDataTexture->getImageMemoryBarrier(VK_IMAGE_LAYOUT_UNDEFINED,
                                                                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 0));

    vkCmdPipelineBarrier(commandBuffer->getCommandBufferVk(), VK_PIPELINE_STAGE_TRANSFER_BIT, PROBE_TEXTURE_READER_STAGES, 0, 0,
                         nullptr, 0, nullptr, static_cast<uint32_t>(readTransitions.size()), readTransitions.data());

    if (commandBuffer->end() != VK_SUCCESS) {
        RP_CORE_ERROR("Failed to end command buffer");
        return;
    }

    m_graphicsQueue->submitQueue(commandBuffer);
}

void DynamicDiffuseGI::populateProbesCompute(Scene &scene, uint32_t frameIndex)
{
    bool expectedRecording = false;
    if (!m_isProbeUpdateRecording.compare_exchange_strong(expectedRecording, true, std::memory_order_acquire)) {
        return;
    }

    recordAndSubmitProbeUpdate(scene, frameIndex);

    m_isProbeUpdateRecording.store(false, std::memory_order_release);
}

void DynamicDiffuseGI::recordAndSubmitProbeUpdate(Scene &scene, uint32_t frameIndex)
{
    RAPTURE_PROFILE_FUNCTION();

    {
        // Compute a completely new random rotation each frame using James Arvo's method
        // from Graphics Gems 3 (pg 117-120). This prevents flickering by generating
        // a fresh uniform random rotation rather than accumulating incremental rotations.
        static std::mt19937 rng(std::random_device{}());
        std::uniform_real_distribution<float> dist(0.0f, 1.0f);

        const float RTXGI_2PI = 2.0f * glm::pi<float>();

        // Setup a random rotation matrix using 3 uniform random variables
        float u1 = RTXGI_2PI * dist(rng);
        float cos1 = std::cos(u1);
        float sin1 = std::sin(u1);

        float u2 = RTXGI_2PI * dist(rng);
        float cos2 = std::cos(u2);
        float sin2 = std::sin(u2);

        float u3 = dist(rng);
        float sq3 = 2.0f * std::sqrt(u3 * (1.0f - u3));

        float s2 = 2.0f * u3 * sin2 * sin2 - 1.0f;
        float c2 = 2.0f * u3 * cos2 * cos2 - 1.0f;
        float sc = 2.0f * u3 * sin2 * cos2;

        // Create the random rotation matrix (GLM is column-major)
        glm::mat3 transform;
        transform[0][0] = cos1 * c2 - sin1 * sc;
        transform[1][0] = sin1 * c2 + cos1 * sc;
        transform[2][0] = sq3 * cos2;

        transform[0][1] = cos1 * sc - sin1 * s2;
        transform[1][1] = sin1 * sc + cos1 * s2;
        transform[2][1] = sq3 * sin2;

        transform[0][2] = cos1 * (sq3 * cos2) - sin1 * (sq3 * sin2);
        transform[1][2] = sin1 * (sq3 * cos2) + cos1 * (sq3 * sin2);
        transform[2][2] = 1.0f - 2.0f * u3;

        glm::quat rotationQuat = glm::quat_cast(transform);
        m_ProbeVolume.probeRayRotation = glm::vec4(rotationQuat.x, rotationQuat.y, rotationQuat.z, rotationQuat.w);
        m_isVolumeDirty = true;
    }

    if (m_isVolumeDirty) {
        updateProbeVolume(frameIndex);
    }
    updateSkybox(scene);

    auto tlas = scene.getTLAS();
    if (!tlas || !tlas->isBuilt() || tlas->getInstanceCount() == 0) {
        return;
    }

    const uint32_t publishedSetIndex = m_publishedSetIndex.load(std::memory_order_acquire);
    const uint32_t writtenSetIndex = (publishedSetIndex + 1) % PROBE_TEXTURE_SET_COUNT;
    const ProbeTextureSet &publishedSet = m_probeTextureSets[publishedSetIndex];
    ProbeTextureSet &writtenSet = m_probeTextureSets[writtenSetIndex];

    auto &vc = Application::getInstance().getVulkanContext();

    CommandBufferLease commandBufferLease = m_rc->commandPoolManager->leasePrimary(vc.getGraphicsQueueIndex());
    CommandBuffer *commandBuffer = commandBufferLease.get();

    if (commandBuffer->begin() != VK_SUCCESS) {
        RP_CORE_ERROR("Failed to begin command buffer");
        return;
    }

    beginWritingProbeTextureSet(commandBuffer, writtenSet);

    {
        RAPTURE_PROFILE_GPU_SCOPE(commandBuffer->getCommandBufferVk(), "DynamicDiffuseGI::populateProbesCompute");
        {
            RAPTURE_PROFILE_GPU_SCOPE(commandBuffer->getCommandBufferVk(), "DynamicDiffuseGI::traceProbeRays");
            traceProbeRays(scene, commandBuffer, frameIndex, publishedSet);
        }
        {
            RAPTURE_PROFILE_GPU_SCOPE(commandBuffer->getCommandBufferVk(), "DynamicDiffuseGI::sortProbeHitsByGraph");
            sortProbeHitsByGraph(commandBuffer);
        }
        {
            RAPTURE_PROFILE_GPU_SCOPE(commandBuffer->getCommandBufferVk(), "DynamicDiffuseGI::shadeProbeHits");
            shadeProbeHits(scene, commandBuffer, frameIndex, publishedSet);
        }
    }

    if (m_RayDataTextureFlattened) {
        m_RayDataTextureFlattened->update(commandBuffer);
    }

    {
        RAPTURE_PROFILE_GPU_SCOPE(commandBuffer->getCommandBufferVk(), "DynamicDiffuseGI::relocateProbes");
        relocateProbes(commandBuffer, frameIndex, publishedSet, writtenSet);
    }

    if (m_ProbeOffsetTextureFlattened) {
        m_ProbeOffsetTextureFlattened->update(commandBuffer);
    }

    {
        RAPTURE_PROFILE_GPU_SCOPE(commandBuffer->getCommandBufferVk(), "DynamicDiffuseGI::classifyProbes");
        classifyProbes(commandBuffer, frameIndex, writtenSet);
    }

    if (m_ProbeClassificationTextureFlattened) {
        m_ProbeClassificationTextureFlattened->update(commandBuffer);
    }

    {
        RAPTURE_PROFILE_GPU_SCOPE(commandBuffer->getCommandBufferVk(), "DynamicDiffuseGI::blendTextures");
        blendTextures(commandBuffer, frameIndex, publishedSet, writtenSet);
    }

    if (m_IrradianceTextureFlattened) {
        m_IrradianceTextureFlattened->update(commandBuffer);
    }
    if (m_DistanceTextureFlattened) {
        m_DistanceTextureFlattened->update(commandBuffer);
    }

    RAPTURE_PROFILE_GPU_COLLECT(commandBuffer->getCommandBufferVk());

    if (commandBuffer->end() != VK_SUCCESS) {
        RP_CORE_ERROR("Failed to end command buffer");
        return;
    }

    if (m_graphicsQueue->submitQueue(commandBuffer) == 0) {
        return;
    }

    m_publishedSetIndex.store(writtenSetIndex, std::memory_order_release);
}

void DynamicDiffuseGI::beginWritingProbeTextureSet(CommandBuffer *commandBuffer, ProbeTextureSet &writtenSet)
{
    constexpr VkAccessFlags writeAccess = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;

    std::array<VkImageMemoryBarrier, 4> writeTransitions = {
        writtenSet.irradiance->getImageMemoryBarrier(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL, 0, writeAccess),
        writtenSet.visibility->getImageMemoryBarrier(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL, 0, writeAccess),
        writtenSet.offset->getImageMemoryBarrier(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL, 0, writeAccess),
        writtenSet.classification->getImageMemoryBarrier(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL, 0,
                                                         writeAccess),
    };

    // waits for every reader of the set from the time it was published
    vkCmdPipelineBarrier(commandBuffer->getCommandBufferVk(), PROBE_TEXTURE_READER_STAGES, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0,
                         nullptr, 0, nullptr, static_cast<uint32_t>(writeTransitions.size()), writeTransitions.data());
}

void DynamicDiffuseGI::classifyProbes(CommandBuffer *commandBuffer, uint32_t frameIndex, ProbeTextureSet &writtenSet)
{
    RAPTURE_PROFILE_FUNCTION();

    // Bind pipeline and descriptor sets
    m_DDGI_ProbeClassificationPipeline->bind(commandBuffer->getCommandBufferVk());
    m_rc->descriptorManager->bindSet(0, commandBuffer, *m_DDGI_ProbeClassificationPipeline);
    m_rc->descriptorManager->bindSet(3, commandBuffer, *m_DDGI_ProbeClassificationPipeline);
    writtenSet.classificationDescriptorSet->bind(commandBuffer->getCommandBufferVk(), *m_DDGI_ProbeClassificationPipeline);

    // Push constants
    DDGIClassifyPushConstants pushConstants = {};
    pushConstants.rayDataIndex = m_RayDataTexture->getBindlessIndex();
    pushConstants.probeOffsetHandle = writtenSet.indices.offset;
    pushConstants.volumeSlot = frameIndex;
    vkCmdPushConstants(commandBuffer->getCommandBufferVk(), m_DDGI_ProbeClassificationPipeline->getPipelineLayoutVk(),
                       VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(DDGIClassifyPushConstants), &pushConstants);

    // Dispatch
    uint32_t totalProbes = m_ProbeVolume.gridDimensions.x * m_ProbeVolume.gridDimensions.y * m_ProbeVolume.gridDimensions.z;
    uint32_t workGroupsX = (totalProbes + 31) / 32; // Match shader local_size_x
    vkCmdDispatch(commandBuffer->getCommandBufferVk(), workGroupsX, 1, 1);

    // Barrier to ensure classification texture is ready for reading by next stages
    VkImageMemoryBarrier classificationReadBarrier = writtenSet.classification->getImageMemoryBarrier(
        VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
    vkCmdPipelineBarrier(commandBuffer->getCommandBufferVk(), VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, PROBE_TEXTURE_READER_STAGES, 0, 0,
                         nullptr, 0, nullptr, 1, &classificationReadBarrier);
}

void DynamicDiffuseGI::relocateProbes(CommandBuffer *commandBuffer, uint32_t frameIndex, const ProbeTextureSet &publishedSet,
                                      ProbeTextureSet &writtenSet)
{
    RAPTURE_PROFILE_FUNCTION();

    // Bind pipeline and descriptor sets
    m_DDGI_ProbeRelocationPipeline->bind(commandBuffer->getCommandBufferVk());
    m_rc->descriptorManager->bindSet(0, commandBuffer, *m_DDGI_ProbeRelocationPipeline);
    m_rc->descriptorManager->bindSet(3, commandBuffer, *m_DDGI_ProbeRelocationPipeline);
    writtenSet.relocationDescriptorSet->bind(commandBuffer->getCommandBufferVk(), *m_DDGI_ProbeRelocationPipeline);

    // Push constants
    DDGIRelocatePushConstants pushConstants = {};
    pushConstants.rayDataIndex = m_RayDataTexture->getBindlessIndex();
    pushConstants.volumeSlot = frameIndex;
    pushConstants.prevOffsetIndex = publishedSet.indices.offset;
    vkCmdPushConstants(commandBuffer->getCommandBufferVk(), m_DDGI_ProbeRelocationPipeline->getPipelineLayoutVk(),
                       VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(DDGIRelocatePushConstants), &pushConstants);

    // Dispatch
    uint32_t totalProbes = m_ProbeVolume.gridDimensions.x * m_ProbeVolume.gridDimensions.y * m_ProbeVolume.gridDimensions.z;
    uint32_t workGroupsX = (totalProbes + 31) / 32; // Match shader local_size_x
    vkCmdDispatch(commandBuffer->getCommandBufferVk(), workGroupsX, 1, 1);

    // Barrier to ensure offset texture is ready for reading
    VkImageMemoryBarrier offsetReadBarrier = writtenSet.offset->getImageMemoryBarrier(
        VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
    vkCmdPipelineBarrier(commandBuffer->getCommandBufferVk(), VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, PROBE_TEXTURE_READER_STAGES, 0, 0,
                         nullptr, 0, nullptr, 1, &offsetReadBarrier);
}

void DynamicDiffuseGI::updateSkybox(Scene &scene)
{
    Environment *environment = scene.environment();
    Texture *skyboxTexture = environment != nullptr ? environment->skyboxTexture() : nullptr;

    Texture *newTexture = (skyboxTexture != nullptr && skyboxTexture->isReady()) ? skyboxTexture : m_defaultSkyboxTexture.get();

    m_skyIntensity = environment != nullptr ? environment->skyIntensity() : 1.0f;

    RAPTURE_PROFILE_FUNCTION();

    if (m_skyboxTexture != newTexture) {
        m_skyboxTexture = newTexture;
    }
}

void DynamicDiffuseGI::traceProbeRays(Scene &scene, CommandBuffer *commandBuffer, uint32_t frameIndex,
                                      const ProbeTextureSet &publishedSet)
{
    RAPTURE_PROFILE_FUNCTION();

    // NOTE: probeRayRotation is regenerated every frame in populateProbesCompute
    // (fresh uniform-random rotation, Arvo's method). Convergence relies on the
    // hysteresis blend averaging these stochastic estimates over time.

    // the published probe textures it reads are already in the shader read layout
    VkImageMemoryBarrier rayDataWriteBarrier = m_RayDataTexture->getImageMemoryBarrier(
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT);

    vkCmdPipelineBarrier(commandBuffer->getCommandBufferVk(), VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &rayDataWriteBarrier);

    // the previous update's sort and shading are done with the hit counts before they are cleared
    s_recordMemoryBarrier(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
                          VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdFillBuffer(commandBuffer->getCommandBufferVk(), m_probeHitGraphRangeBuffer->getBufferVk(),
                    m_probeHitGraphRangeBuffer->getOffset(), MAX_GRAPHS * sizeof(uint32_t), 0);
    s_recordMemoryBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);

    m_DDGI_ProbeTracePipeline->bind(commandBuffer->getCommandBufferVk());

    // Set 0: Common resources (camera, lights, shadows, probe volume)
    m_rc->descriptorManager->bindSet(0, commandBuffer, *m_DDGI_ProbeTracePipeline);
    // Set 1: Material header SSBO, read to find the graph of a hit
    m_rc->descriptorManager->bindSet(1, commandBuffer, *m_DDGI_ProbeTracePipeline);
    // Set 3: Bindless arrays
    m_rc->descriptorManager->bindSet(3, commandBuffer, *m_DDGI_ProbeTracePipeline);
    // Set 4: DDGI specific storage images
    m_probeTraceDescriptorSet->bind(commandBuffer->getCommandBufferVk(), *m_DDGI_ProbeTracePipeline);

    DDGITracePushConstants pushConstants = {};
    pushConstants.skyboxTextureIndex = m_skyboxTexture ? m_skyboxTexture->getBindlessIndex() : 0;
    pushConstants.tlasIndex = scene.getTLAS()->getBindlessIndex();
    pushConstants.probeOffsetHandle = publishedSet.indices.offset;
    pushConstants.probeClassificationHandle = publishedSet.indices.classification;
    pushConstants.skyIntensity = m_skyIntensity;
    pushConstants.volumeSlot = frameIndex;
    pushConstants.probeHitSortKeyBufferIndex = m_probeHitSortKeyBuffer->getBindlessIndex();
    pushConstants.probeRayHitBufferIndex = m_probeRayHitBuffer->getBindlessIndex();
    pushConstants.graphRangeBufferIndex = m_probeHitGraphRangeBuffer->getBindlessIndex();

    vkCmdPushConstants(commandBuffer->getCommandBufferVk(), m_DDGI_ProbeTracePipeline->getPipelineLayoutVk(),
                       VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(DDGITracePushConstants), &pushConstants);

    // Workgroup size is 16x16x1 based on shader, dispatch based on probe grid dimensions
    vkCmdDispatch(commandBuffer->getCommandBufferVk(), m_ProbeVolume.gridDimensions.x, m_ProbeVolume.gridDimensions.z,
                  m_ProbeVolume.gridDimensions.y);

    s_recordMemoryBarrier(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                          VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
}

void DynamicDiffuseGI::sortProbeHitsByGraph(CommandBuffer *commandBuffer)
{
    RAPTURE_PROFILE_FUNCTION();

    DDGIProbeHitSortPushConstants pushConstants = {};
    pushConstants.probeHitSortKeyBufferIndex = m_probeHitSortKeyBuffer->getBindlessIndex();
    pushConstants.graphRangeBufferIndex = m_probeHitGraphRangeBuffer->getBindlessIndex();
    pushConstants.rayListBufferIndex = m_probeHitRayListBuffer->getBindlessIndex();
    pushConstants.shadingDispatchBufferIndex = m_probeHitShadingDispatchBuffer->getBindlessIndex();
    pushConstants.rayCount = m_probeRayCount;

    m_probeHitRangesPipeline->bind(commandBuffer->getCommandBufferVk());
    m_rc->descriptorManager->bindSet(1, commandBuffer, *m_probeHitRangesPipeline);
    m_rc->descriptorManager->bindSet(3, commandBuffer, *m_probeHitRangesPipeline);
    vkCmdPushConstants(commandBuffer->getCommandBufferVk(), m_probeHitRangesPipeline->getPipelineLayoutVk(),
                       VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(DDGIProbeHitSortPushConstants), &pushConstants);
    vkCmdDispatch(commandBuffer->getCommandBufferVk(), 1, 1, 1);

    s_recordMemoryBarrier(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                          VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);

    m_probeHitScatterPipeline->bind(commandBuffer->getCommandBufferVk());
    m_rc->descriptorManager->bindSet(1, commandBuffer, *m_probeHitScatterPipeline);
    m_rc->descriptorManager->bindSet(3, commandBuffer, *m_probeHitScatterPipeline);
    vkCmdPushConstants(commandBuffer->getCommandBufferVk(), m_probeHitScatterPipeline->getPipelineLayoutVk(),
                       VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(DDGIProbeHitSortPushConstants), &pushConstants);
    vkCmdDispatch(commandBuffer->getCommandBufferVk(), (m_probeRayCount + PROBE_HIT_SCATTER_GROUP_SIZE - 1) / PROBE_HIT_SCATTER_GROUP_SIZE,
                  1, 1);

    // covers the shading dispatch sizes written by the ranges kernel as well
    s_recordMemoryBarrier(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                          VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
                          VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT);
}

void DynamicDiffuseGI::shadeProbeHits(Scene &scene, CommandBuffer *commandBuffer, uint32_t frameIndex,
                                      const ProbeTextureSet &publishedSet)
{
    RAPTURE_PROFILE_FUNCTION();

    auto &lightStore = scene.getRenderData()->getLights();

    DDGIProbeHitShadingPushConstants pushConstants = {};
    pushConstants.lightDataSSBOIndex = lightStore.getDescriptorIndex(frameIndex);
    pushConstants.lightStaticCount = lightStore.getPartition(MOBILITY_STATIC).getCount();
    pushConstants.lightDynamicOffset = lightStore.getGlobalSlot(MOBILITY_DYNAMIC, 0);
    pushConstants.lightDynamicCount = lightStore.getPartition(MOBILITY_DYNAMIC).getCount();
    pushConstants.prevRadianceIndex = publishedSet.indices.irradiance;
    pushConstants.prevVisibilityIndex = publishedSet.indices.visibility;
    pushConstants.probeOffsetHandle = publishedSet.indices.offset;
    pushConstants.probeClassificationHandle = publishedSet.indices.classification;
    pushConstants.volumeSlot = frameIndex;
    pushConstants.probeRayHitBufferIndex = m_probeRayHitBuffer->getBindlessIndex();
    pushConstants.graphRangeBufferIndex = m_probeHitGraphRangeBuffer->getBindlessIndex();
    pushConstants.rayListBufferIndex = m_probeHitRayListBuffer->getBindlessIndex();

    const MaterialPipelineManager &materialPipelines = MaterialManager::getPipelineManager();
    const uint32_t graphCount = MaterialManager::getSurfaceGraphManager().getGraphCount();
    for (GraphId graph = 0; graph < graphCount; ++graph) {
        ComputePipeline *shadingPipeline = materialPipelines.getPipeline<ComputePipeline>(graph, s_probeHitShadingPipelineKind);
        if (shadingPipeline == nullptr) {
            continue;
        }
        ComputePipeline &pipeline = *shadingPipeline;

        pipeline.bind(commandBuffer->getCommandBufferVk());
        m_rc->descriptorManager->bindSet(0, commandBuffer, pipeline);
        m_rc->descriptorManager->bindSet(1, commandBuffer, pipeline);
        m_rc->descriptorManager->bindSet(3, commandBuffer, pipeline);
        m_probeTraceDescriptorSet->bind(commandBuffer->getCommandBufferVk(), pipeline);

        pushConstants.graph = graph;
        vkCmdPushConstants(commandBuffer->getCommandBufferVk(), pipeline.getPipelineLayoutVk(), VK_SHADER_STAGE_COMPUTE_BIT, 0,
                           sizeof(DDGIProbeHitShadingPushConstants), &pushConstants);

        VkDeviceSize dispatchOffset = m_probeHitShadingDispatchBuffer->getOffset() + graph * sizeof(VkDispatchIndirectCommand);
        vkCmdDispatchIndirect(commandBuffer->getCommandBufferVk(), m_probeHitShadingDispatchBuffer->getBufferVk(), dispatchOffset);
    }

    VkImageMemoryBarrier rayDataReadBarrier = m_RayDataTexture->getImageMemoryBarrier(
        VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);

    vkCmdPipelineBarrier(commandBuffer->getCommandBufferVk(), VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &rayDataReadBarrier);
}

void DynamicDiffuseGI::blendTextures(CommandBuffer *commandBuffer, uint32_t frameIndex, const ProbeTextureSet &publishedSet,
                                     ProbeTextureSet &writtenSet)
{

    RAPTURE_PROFILE_FUNCTION();

    // Irradiance blending shader
    m_DDGI_ProbeIrradianceBlendingPipeline->bind(commandBuffer->getCommandBufferVk());

    // Use the new descriptor manager system for blending shaders
    m_rc->descriptorManager->bindSet(0, commandBuffer, *m_DDGI_ProbeIrradianceBlendingPipeline); // probe volume
    m_rc->descriptorManager->bindSet(3, commandBuffer, *m_DDGI_ProbeIrradianceBlendingPipeline); // bindless
    writtenSet.irradianceBlendingDescriptorSet->bind(commandBuffer->getCommandBufferVk(), *m_DDGI_ProbeIrradianceBlendingPipeline);

    // Set push constants for radiance blending
    DDGIBlendPushConstants radianceBlendConstants = {};
    radianceBlendConstants.prevTextureIndex = publishedSet.indices.irradiance;
    radianceBlendConstants.rayDataIndex = m_RayDataTexture->getBindlessIndex();
    radianceBlendConstants.probeClassificationHandle = writtenSet.indices.classification;
    radianceBlendConstants.volumeSlot = frameIndex;

    vkCmdPushConstants(commandBuffer->getCommandBufferVk(), m_DDGI_ProbeIrradianceBlendingPipeline->getPipelineLayoutVk(),
                       VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(DDGIBlendPushConstants), &radianceBlendConstants);

    vkCmdDispatch(commandBuffer->getCommandBufferVk(), m_ProbeVolume.gridDimensions.x, m_ProbeVolume.gridDimensions.z,
                  m_ProbeVolume.gridDimensions.y);

    // Distance blending shader
    m_DDGI_ProbeDistanceBlendingPipeline->bind(commandBuffer->getCommandBufferVk());

    m_rc->descriptorManager->bindSet(0, commandBuffer, *m_DDGI_ProbeDistanceBlendingPipeline); // probe volume
    m_rc->descriptorManager->bindSet(3, commandBuffer, *m_DDGI_ProbeDistanceBlendingPipeline); // bindless
    writtenSet.distanceBlendingDescriptorSet->bind(commandBuffer->getCommandBufferVk(), *m_DDGI_ProbeDistanceBlendingPipeline);

    // Set push constants for visibility blending
    DDGIBlendPushConstants visibilityBlendConstants = {};
    visibilityBlendConstants.prevTextureIndex = publishedSet.indices.visibility;
    visibilityBlendConstants.rayDataIndex = m_RayDataTexture->getBindlessIndex();
    visibilityBlendConstants.probeClassificationHandle = writtenSet.indices.classification;
    visibilityBlendConstants.volumeSlot = frameIndex;

    vkCmdPushConstants(commandBuffer->getCommandBufferVk(), m_DDGI_ProbeDistanceBlendingPipeline->getPipelineLayoutVk(),
                       VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(DDGIBlendPushConstants), &visibilityBlendConstants);

    vkCmdDispatch(commandBuffer->getCommandBufferVk(), m_ProbeVolume.gridDimensions.x, m_ProbeVolume.gridDimensions.z,
                  m_ProbeVolume.gridDimensions.y);

    // === BARRIER PHASE 6: After blending shaders - transition to shader read ===
    // Transition probe textures back to shader read mode for next frame and final lighting
    std::vector<VkImageMemoryBarrier> postBlendingBarriers;

    VkImageMemoryBarrier radianceReadBarrier = writtenSet.irradiance->getImageMemoryBarrier(
        VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);

    postBlendingBarriers.push_back(radianceReadBarrier);

    VkImageMemoryBarrier visibilityReadBarrier = writtenSet.visibility->getImageMemoryBarrier(
        VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);

    postBlendingBarriers.push_back(visibilityReadBarrier);

    vkCmdPipelineBarrier(
        commandBuffer->getCommandBufferVk(),
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, // After blending operations
        PROBE_TEXTURE_READER_STAGES,          // For next frame and final lighting
        0, 0, nullptr, 0, nullptr, static_cast<uint32_t>(postBlendingBarriers.size()), postBlendingBarriers.data());
}

void DynamicDiffuseGI::initTextures()
{

    TextureSpecification irradianceSpec;
    irradianceSpec.width = m_ProbeVolume.gridDimensions.x * m_ProbeVolume.probeNumIrradianceTexels;
    irradianceSpec.height = m_ProbeVolume.gridDimensions.z * m_ProbeVolume.probeNumIrradianceTexels;
    irradianceSpec.depth = m_ProbeVolume.gridDimensions.y;
    irradianceSpec.type = TextureType::TEXTURE2D_ARRAY;
    irradianceSpec.format = TextureFormat::RGBA16F; // Changed from R11G11B10F to eliminate blue channel precision loss
    irradianceSpec.filter = TextureFilter::Linear;
    irradianceSpec.storageImage = true;
    irradianceSpec.wrap = TextureWrap::ClampToEdge;
    irradianceSpec.srgb = false;

    TextureSpecification distanceSpec;
    distanceSpec.width = m_ProbeVolume.gridDimensions.x * m_ProbeVolume.probeNumDistanceTexels;
    distanceSpec.height = m_ProbeVolume.gridDimensions.z * m_ProbeVolume.probeNumDistanceTexels;
    distanceSpec.depth = m_ProbeVolume.gridDimensions.y;
    distanceSpec.type = TextureType::TEXTURE2D_ARRAY;
    distanceSpec.format = TextureFormat::RG16F;
    distanceSpec.filter = TextureFilter::Linear;
    distanceSpec.storageImage = true;
    distanceSpec.srgb = false;
    distanceSpec.wrap = TextureWrap::ClampToEdge;

    TextureSpecification rayDataSpec;
    rayDataSpec.width = m_ProbeVolume.probeNumRays;
    rayDataSpec.height = m_ProbeVolume.gridDimensions.x * m_ProbeVolume.gridDimensions.z;
    rayDataSpec.depth = m_ProbeVolume.gridDimensions.y;
    rayDataSpec.type = TextureType::TEXTURE2D_ARRAY;
    rayDataSpec.format = TextureFormat::RGBA32F;
    rayDataSpec.filter = TextureFilter::Nearest;
    rayDataSpec.storageImage = true;
    rayDataSpec.srgb = false;
    rayDataSpec.wrap = TextureWrap::ClampToEdge;

    TextureSpecification probeClassificationSpec = rayDataSpec;
    probeClassificationSpec.width = m_ProbeVolume.gridDimensions.x;
    probeClassificationSpec.height = m_ProbeVolume.gridDimensions.z;
    probeClassificationSpec.depth = m_ProbeVolume.gridDimensions.y;
    probeClassificationSpec.format = TextureFormat::R8UI;

    TextureSpecification probeOffsetSpec = probeClassificationSpec;
    probeOffsetSpec.format = TextureFormat::RGBA32F;

    // Create the textures
    m_RayDataTexture = std::make_shared<Texture>(rayDataSpec);

    for (ProbeTextureSet &set : m_probeTextureSets) {
        initProbeTextureSet(set, irradianceSpec, distanceSpec, probeClassificationSpec, probeOffsetSpec);
    }

    // Flattened debug views disabled - the per-frame flatten passes also read the atlas (and transition it from
    // UNDEFINED, which may discard contents) and cost fps. Re-enable only when the Texture Viewer is needed.
    // m_RayDataTextureFlattened = TextureFlattener::createFlattenTexture(m_RayDataTexture, "[DDGI] Flattened Ray Data");
    // m_IrradianceTextureFlattened = TextureFlattener::createFlattenTexture(m_RadianceTexture, "[DDGI] Irradiance Flattened");
    // m_DistanceTextureFlattened = TextureFlattener::createFlattenTexture(m_VisibilityTexture, "[DDGI] Distance Flattened");
    // m_ProbeClassificationTextureFlattened = TextureFlattener::createFlattenTexture(
    //     m_ProbeClassificationTexture, "[DDGI] Probe Classification Flattened", FlattenerDataType::UINT);
    // m_ProbeOffsetTextureFlattened = TextureFlattener::createFlattenTexture(m_ProbeOffsetTexture, "[DDGI] Probe Offset
    // Flattened");

    clearTextures();

    // --- Create custom descriptor sets for each compute shader ---

    // For Probe Tracing
    {
        DescriptorSetBindings bindings;
        bindings.setNumber = 4;
        bindings.bindings.push_back({VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, true,
                                     (DescriptorSetBindingLocation)DDGIDescriptorSetBindingLocation::RAY_DATA});
        m_probeTraceDescriptorSet = std::make_shared<DescriptorSet>(bindings);
        m_probeTraceDescriptorSet->getTextureBinding((DescriptorSetBindingLocation)DDGIDescriptorSetBindingLocation::RAY_DATA)
            ->add(*m_RayDataTexture);
    }

    RP_CORE_INFO("DDGI: Created custom descriptor sets for compute pipelines.");
}

static std::unique_ptr<DescriptorSet> s_createProbeStorageImageDescriptorSet(DDGIDescriptorSetBindingLocation location,
                                                                             Texture &texture)
{
    DescriptorSetBindings bindings;
    bindings.setNumber = 4;
    bindings.bindings.push_back(
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, true, (DescriptorSetBindingLocation)location});

    auto descriptorSet = std::make_unique<DescriptorSet>(bindings);
    descriptorSet->getTextureBinding((DescriptorSetBindingLocation)location)->add(texture);
    return descriptorSet;
}

void DynamicDiffuseGI::initProbeTextureSet(ProbeTextureSet &set, const TextureSpecification &irradianceSpec,
                                           const TextureSpecification &distanceSpec,
                                           const TextureSpecification &classificationSpec,
                                           const TextureSpecification &offsetSpec)
{
    set.irradiance = std::make_unique<Texture>(irradianceSpec);
    set.visibility = std::make_unique<Texture>(distanceSpec);
    set.offset = std::make_unique<Texture>(offsetSpec);
    set.classification = std::make_unique<Texture>(classificationSpec);

    set.indices.irradiance = set.irradiance->getBindlessIndex();
    set.indices.visibility = set.visibility->getBindlessIndex();
    set.indices.offset = set.offset->getBindlessIndex();
    set.indices.classification = set.classification->getBindlessIndex();

    set.irradianceBlendingDescriptorSet =
        s_createProbeStorageImageDescriptorSet(DDGIDescriptorSetBindingLocation::PROBE_IRRADIANCE_ATLAS, *set.irradiance);
    set.distanceBlendingDescriptorSet =
        s_createProbeStorageImageDescriptorSet(DDGIDescriptorSetBindingLocation::PROBE_DISTANCE_ATLAS, *set.visibility);
    set.relocationDescriptorSet =
        s_createProbeStorageImageDescriptorSet(DDGIDescriptorSetBindingLocation::PROBE_RELOCATION, *set.offset);
    set.classificationDescriptorSet =
        s_createProbeStorageImageDescriptorSet(DDGIDescriptorSetBindingLocation::PROBE_CLASSIFICATION, *set.classification);
}

void DynamicDiffuseGI::initProbeHitBuffers()
{
    const glm::uvec3 grid = m_ProbeVolume.gridDimensions;
    m_probeRayCount = grid.x * grid.y * grid.z * static_cast<uint32_t>(m_ProbeVolume.probeNumRays);

    m_probeHitSortKeyBuffer = std::make_unique<StorageBuffer>(m_probeRayCount * sizeof(ProbeHitSortKey), BufferUsage::STATIC, m_allocator);
    m_probeRayHitBuffer = std::make_unique<StorageBuffer>(m_probeRayCount * sizeof(ProbeRayHit), BufferUsage::STATIC, m_allocator);
    m_probeHitGraphRangeBuffer = std::make_unique<StorageBuffer>(2 * MAX_GRAPHS * sizeof(uint32_t), BufferUsage::STATIC, m_allocator);
    m_probeHitRayListBuffer = std::make_unique<StorageBuffer>(m_probeRayCount * sizeof(uint32_t), BufferUsage::STATIC, m_allocator);
    m_probeHitShadingDispatchBuffer = std::make_unique<StorageBuffer>(MAX_GRAPHS * sizeof(VkDispatchIndirectCommand), BufferUsage::STATIC,
                                                                      m_allocator, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);

    for (StorageBuffer *buffer : {m_probeHitSortKeyBuffer.get(), m_probeRayHitBuffer.get(), m_probeHitGraphRangeBuffer.get(), m_probeHitRayListBuffer.get(),
                                  m_probeHitShadingDispatchBuffer.get()}) {
        const uint32_t bindlessIndex = buffer->getBindlessIndex();
        RP_ASSERT(bindlessIndex != UINT32_MAX, "probe hit buffer of {} bytes got no bindless index", buffer->getSize());
        (void)bindlessIndex;
    }
}

void DynamicDiffuseGI::updateProbeVolume(uint32_t frameIndex)
{

    RAPTURE_PROFILE_FUNCTION();

    if (m_ProbeInfoBuffers.empty()) {
        RP_CORE_ERROR("Probe info buffers not initialized");
        return;
    }

    if (!m_isVolumeDirty) {
        return;
    }

    uint32_t slot = frameIndex % m_framesInFlight;
    m_ProbeInfoBuffers[slot]->addData(&m_ProbeVolume, sizeof(ProbeVolume), 0);

    m_isVolumeDirty = false;
}

void DynamicDiffuseGI::initProbeInfoBuffer()
{

    ProbeVolume probeVolume;

    probeVolume.probeRayRotation = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);

    probeVolume.origin = glm::vec3(-0.4f, 5.4f, -0.25f);

    probeVolume.rotation = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);

    probeVolume.spacing = glm::vec3(1.02f, 0.5f, 0.45f);
    probeVolume.gridDimensions = glm::uvec3(22, 22, 22);

    probeVolume.probeNumRays = 256;
    probeVolume.probeStaticRayCount = 32;
    probeVolume.probeNumIrradianceTexels = 8;
    probeVolume.probeNumDistanceTexels = 16;
    probeVolume.probeNumIrradianceInteriorTexels = probeVolume.probeNumIrradianceTexels - 2;
    probeVolume.probeNumDistanceInteriorTexels = probeVolume.probeNumDistanceTexels - 2;

    probeVolume.probeHysteresis = 0.97f;
    probeVolume.probeMaxRayDistance = 10000.0f;
    // Self-shadow bias scale (B). The view-bias term is no longer used with the new unified formula.
    probeVolume.probeNormalBias = 1.0f; // B parameter from the paper (works well for most scenes)
    probeVolume.probeViewBias = 0.3f;   // Unused
    probeVolume.probeDistanceExponent = 50.0f;
    probeVolume.probeIrradianceEncodingGamma = 5.0f;

    probeVolume.probeBrightnessThreshold = 1.0f;

    probeVolume.probeMinFrontfaceDistance = 0.3f;

    probeVolume.probeRandomRayBackfaceThreshold = 0.1f;
    probeVolume.probeFixedRayBackfaceThreshold = 0.25f;

    probeVolume.probeRelocationEnabled = 1.0f;
    probeVolume.probeClassificationEnabled = 1.0f;
    probeVolume.probeChangeThreshold = 0.2f;
    probeVolume.probeMinValidSamples = 16.0f;

    m_ProbeVolume = probeVolume;

    m_ProbeInfoBuffers.resize(m_framesInFlight);
    for (uint32_t i = 0; i < m_framesInFlight; i++) {
        m_ProbeInfoBuffers[i] = std::make_shared<UniformBuffer>(sizeof(ProbeVolume), BufferUsage::STREAM, m_allocator);
        m_ProbeInfoBuffers[i]->addData(&probeVolume, sizeof(ProbeVolume), 0);
    }

    auto probeInfoSet = m_rc->descriptorManager->getDescriptorSet(DescriptorSetBindingLocation::DDGI_PROBE_INFO);
    if (probeInfoSet) {
        m_probeInfoBinding = probeInfoSet->getUniformBufferBinding(DescriptorSetBindingLocation::DDGI_PROBE_INFO);
        if (m_probeInfoBinding) {
            for (uint32_t i = 0; i < m_framesInFlight; i++) {
                m_probeInfoBinding->add(*m_ProbeInfoBuffers[i]);
            }
            RP_CORE_INFO("Added {} probe volume UBOs to descriptor set 0, binding 5", m_framesInFlight);
        } else {
            RP_CORE_ERROR("Failed to get uniform buffer binding for probe info");
        }
    } else {
        RP_CORE_ERROR("Failed to get descriptor set for probe info");
    }
}

} // namespace Rapture
