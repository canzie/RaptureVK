#include "assets/materials/MaterialPipelineManager.h"

#include "core/jobs/JobSystem.h"
#include "renderer/deferred/GBufferPass.h"
#include <rapture/app/Application.h>
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>
#include <rapture/core/utils/EnginePaths.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/rp_assert.h>

#include <mutex>
#include <string_view>
#include <utility>

namespace Rapture {

static constexpr std::string_view GLSL_SHADER_DIRECTORY = "glsl";
static constexpr std::string_view GBUFFER_VERTEX_SHADER = "GBuffer.vs.glsl";
static constexpr std::string_view GBUFFER_FRAGMENT_SHADER = "GBuffer.fs.glsl";
static constexpr std::string_view TERRAIN_GBUFFER_VERTEX_SHADER = "terrain/terrain_gbuffer.vs.glsl";
static constexpr std::string_view TERRAIN_GBUFFER_FRAGMENT_SHADER = "terrain/terrain_gbuffer.fs.glsl";
static constexpr std::string_view SKINNED_MESH_MACRO = "IS_SKINNED_MESH";

static GraphDomain s_domainOfPipeline(MaterialRasterPipeline which)
{
    switch (which) {
    case MRP_GBUFFER:
    case MRP_SKINNED_GBUFFER:
        return GD_SURFACE;
    case MRP_TERRAIN_GBUFFER:
        return GD_TERRAIN;
    case MRP_COUNT:
        break;
    }
    RP_ASSERT(false, "raster pipeline {} has no domain", static_cast<uint32_t>(which));
    return GD_SURFACE;
}

/**
 * @brief Create the G-buffer pipeline state around a compiled material shader
 */
static std::unique_ptr<GraphicsPipeline> s_createGBufferPipeline(Shader &shader, MaterialRasterPipeline which)
{
    const bool terrain = s_domainOfPipeline(which) == GD_TERRAIN;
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
 * @brief Compile one raster pipeline of a base material from its G-buffer surface source
 */
static std::unique_ptr<MaterialPipeline> s_buildMaterialPipeline(MaterialRasterPipeline which,
                                                                 const std::string &gbufferSurfaceSource)
{
    const std::filesystem::path glslDirectory = EnginePaths::shaderDirectory() / GLSL_SHADER_DIRECTORY;

    ShaderCompileInfo compileInfo;
    compileInfo.includePath = glslDirectory;
    compileInfo.inMemoryIncludes.emplace(std::string(MATERIAL_SURFACE_INCLUDE), gbufferSurfaceSource);
    if (which == MRP_SKINNED_GBUFFER) {
        compileInfo.macros.emplace_back(std::string(SKINNED_MESH_MACRO));
    }

    const bool terrain = s_domainOfPipeline(which) == GD_TERRAIN;
    std::filesystem::path vertexPath = glslDirectory / (terrain ? TERRAIN_GBUFFER_VERTEX_SHADER : GBUFFER_VERTEX_SHADER);
    std::filesystem::path fragmentPath = glslDirectory / (terrain ? TERRAIN_GBUFFER_FRAGMENT_SHADER : GBUFFER_FRAGMENT_SHADER);

    auto built = std::make_unique<MaterialPipeline>();
    built->shader = std::make_unique<Shader>(vertexPath, fragmentPath, compileInfo);
    if (!built->shader->isReady()) {
        RP_CORE_ERROR("Failed to compile the material shader from {}", fragmentPath.string());
        return nullptr;
    }

    built->pipeline = s_createGBufferPipeline(*built->shader, which);
    return built;
}

MaterialPipelineManager::MaterialPipelineManager()
{
    m_domainFallbacks.fill(INVALID_GRAPH_ID);
}

MaterialPipelineManager::~MaterialPipelineManager()
{
    jobs().waitFor(m_buildsInFlight, 0);
}

void MaterialPipelineManager::buildRasterPipelines(GraphId graphId, GraphDomain domain, std::string gbufferSurfaceSource)
{
    uint64_t build = 0;
    {
        std::unique_lock lock(m_mutex);
        if (graphId >= m_graphs.size()) {
            m_graphs.resize(graphId + 1);
        }
        build = ++m_graphs[graphId].latestBuild;
    }

    m_buildsInFlight.increment();
    JobDeclaration buildJob(
        [this, graphId, domain, build, source = std::move(gbufferSurfaceSource)](JobContext &) {
            RasterPipelines built;
            for (uint32_t which = 0; which < MRP_COUNT; ++which) {
                MaterialRasterPipeline pipeline = static_cast<MaterialRasterPipeline>(which);
                if (s_domainOfPipeline(pipeline) == domain) {
                    built[which] = s_buildMaterialPipeline(pipeline, source);
                }
            }
            publishPipelines(graphId, build, std::move(built));
        },
        JobPriority::NORMAL, QueueAffinity::BACKGROUND, &m_buildsInFlight, "Material pipelines");
    buildJob.stackSize = FiberStackSize::SIZE_512_KB;
    jobs().run(buildJob);
}

void MaterialPipelineManager::publishPipelines(GraphId graphId, uint64_t build, RasterPipelines built)
{
    std::unique_lock lock(m_mutex);
    GraphPipelines &graph = m_graphs[graphId];
    // a newer build was requested while this one compiled, so this one is already stale
    if (build != graph.latestBuild) {
        return;
    }

    for (uint32_t which = 0; which < MRP_COUNT; ++which) {
        if (built[which] == nullptr) {
            continue;
        }
        if (graph.pipelines[which] != nullptr) {
            m_retired.push_back({std::move(graph.pipelines[which]), UINT64_MAX});
        }
        graph.pipelines[which] = std::move(built[which]);
    }
}

void MaterialPipelineManager::retirePipelines(GraphId graphId)
{
    std::unique_lock lock(m_mutex);
    if (graphId >= m_graphs.size()) {
        return;
    }
    for (std::unique_ptr<MaterialPipeline> &pipeline : m_graphs[graphId].pipelines) {
        if (pipeline != nullptr) {
            m_retired.push_back({std::move(pipeline), UINT64_MAX});
        }
    }
}

void MaterialPipelineManager::setDomainFallback(GraphDomain domain, GraphId graphId)
{
    jobs().waitFor(m_buildsInFlight, 0);

    std::unique_lock lock(m_mutex);
    RP_ASSERT(graphId < m_graphs.size(), "a domain fallback needs its pipelines requested first");
    m_domainFallbacks[domain] = graphId;
}

const MaterialPipeline *MaterialPipelineManager::getPipeline(GraphId graphId, MaterialRasterPipeline which) const
{
    std::shared_lock lock(m_mutex);
    if (graphId < m_graphs.size() && m_graphs[graphId].pipelines[which] != nullptr) {
        return m_graphs[graphId].pipelines[which].get();
    }

    GraphId fallback = m_domainFallbacks[s_domainOfPipeline(which)];
    if (fallback < m_graphs.size()) {
        return m_graphs[fallback].pipelines[which].get();
    }
    return nullptr;
}

void MaterialPipelineManager::destroyRetiredPipelines(uint64_t frameCount, uint32_t framesInFlight)
{
    std::unique_lock lock(m_mutex);
    // a pipeline replaced since the last sweep may be in the previous frame's commands, so its count starts now
    for (RetiredPipeline &retired : m_retired) {
        if (retired.retiredOnFrame == UINT64_MAX) {
            retired.retiredOnFrame = frameCount;
        }
    }
    std::erase_if(m_retired, [&](const RetiredPipeline &retired) { return frameCount > retired.retiredOnFrame + framesInFlight; });
}

} // namespace Rapture
