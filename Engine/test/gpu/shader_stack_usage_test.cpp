#ifdef __linux__

#include "windowless_application_environment.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/asset_manager/ReservedAssets.h>
#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>
#include <rapture/core/utils/EnginePaths.h>
#include <rapture/gpu/pipelines/ComputePipeline.h>
#include <rapture/gpu/pipelines/GraphicsPipeline.h>
#include <rapture/gpu/shaders/Shader.h>
#include <rapture/gpu/shaders/ShaderCompilation.h>

#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

static constexpr size_t MEASURED_STACK_BYTES = 16 * 1024 * 1024;
static constexpr size_t LARGE_FIBER_STACK_BYTES = 512 * 1024;
static constexpr uint8_t STACK_PAINT_BYTE = 0xCD;

static constexpr uint32_t GENERATED_CHAIN_STATEMENTS = 4000;
static constexpr uint32_t GENERATED_NESTING_DEPTH = 400;

struct StackMeasurement {
    size_t peakBytes = 0;
    double milliseconds = 0.0;
};

static void *s_runStackMeasuredWork(void *work)
{
    (*static_cast<const std::function<void()> *>(work))();
    return nullptr;
}

static size_t s_measureRawPeakStackBytes(const std::function<void()> &work, double *outMilliseconds)
{
    const size_t guardBytes = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    void *mapping = mmap(nullptr, MEASURED_STACK_BYTES + guardBytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapping == MAP_FAILED) {
        return SIZE_MAX;
    }
    mprotect(mapping, guardBytes, PROT_NONE);
    uint8_t *stackBase = static_cast<uint8_t *>(mapping) + guardBytes;
    std::memset(stackBase, STACK_PAINT_BYTE, MEASURED_STACK_BYTES);

    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstack(&attributes, stackBase, MEASURED_STACK_BYTES);

    auto start = std::chrono::steady_clock::now();
    pthread_t thread;
    int createResult = pthread_create(&thread, &attributes, s_runStackMeasuredWork, const_cast<std::function<void()> *>(&work));
    if (createResult == 0) {
        pthread_join(thread, nullptr);
    }
    auto end = std::chrono::steady_clock::now();
    pthread_attr_destroy(&attributes);

    size_t untouchedBytes = 0;
    while (untouchedBytes < MEASURED_STACK_BYTES && stackBase[untouchedBytes] == STACK_PAINT_BYTE) {
        untouchedBytes++;
    }

    munmap(mapping, MEASURED_STACK_BYTES + guardBytes);

    if (createResult != 0) {
        return SIZE_MAX;
    }
    if (outMilliseconds != nullptr) {
        *outMilliseconds = std::chrono::duration<double, std::milli>(end - start).count();
    }
    return MEASURED_STACK_BYTES - untouchedBytes;
}

// The thread's own TLS and descriptor sit at the top of the supplied stack, so an empty run is subtracted
static StackMeasurement s_measurePeakStackOfWork(const std::function<void()> &work)
{
    static const size_t emptyThreadBytes = s_measureRawPeakStackBytes([] {}, nullptr);

    StackMeasurement measurement;
    size_t rawBytes = s_measureRawPeakStackBytes(work, &measurement.milliseconds);
    measurement.peakBytes = rawBytes > emptyThreadBytes ? rawBytes - emptyThreadBytes : 0;
    return measurement;
}

static void s_reportStackMeasurement(std::string_view label, const StackMeasurement &measurement)
{
    std::printf("[ stack    ] %-48.*s %8.1f KB peak  %8.2f ms\n", static_cast<int>(label.size()), label.data(),
                static_cast<double>(measurement.peakBytes) / 1024.0, measurement.milliseconds);
}

static std::filesystem::path s_writeGeneratedShader(std::string_view fileName, const std::string &source)
{
    std::filesystem::path directory = std::filesystem::temp_directory_path() / "rapture_shader_stack_test";
    std::filesystem::create_directories(directory);
    std::filesystem::path path = directory / fileName;
    std::ofstream file(path, std::ios::trunc);
    file << source;
    return path;
}

static std::string s_buildLongStatementChainShader()
{
    std::string source = "#version 460\n"
                         "layout(local_size_x = 64) in;\n"
                         "layout(set = 4, binding = 0) buffer Values { float values[]; };\n"
                         "void main() {\n"
                         "float v0 = values[gl_GlobalInvocationID.x];\n";
    for (uint32_t i = 1; i <= GENERATED_CHAIN_STATEMENTS; i++) {
        source += "float v" + std::to_string(i) + " = fract(v" + std::to_string(i - 1) + " * " + std::to_string(1.0 + i * 0.0001) +
                  " + sin(v" + std::to_string(i - 1) + "));\n";
    }
    source += "values[gl_GlobalInvocationID.x] = v" + std::to_string(GENERATED_CHAIN_STATEMENTS) + ";\n}\n";
    return source;
}

static std::string s_buildDeeplyNestedExpressionShader()
{
    std::string expression = "values[gl_GlobalInvocationID.x]";
    for (uint32_t i = 1; i <= GENERATED_NESTING_DEPTH; i++) {
        expression = "sin(" + expression + " * " + std::to_string(1.0 + i * 0.0001) + ")";
    }
    return "#version 460\n"
           "layout(local_size_x = 64) in;\n"
           "layout(set = 4, binding = 0) buffer Values { float values[]; };\n"
           "void main() {\n"
           "values[gl_GlobalInvocationID.x] = " +
           expression + ";\n}\n";
}

static std::unique_ptr<Rapture::GraphicsPipeline> s_createGBufferPipeline(Rapture::Shader &shader)
{
    std::vector<VkDynamicState> dynamicStates = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_VERTEX_INPUT_EXT};

    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = static_cast<uint32_t>(dynamicStates.size());
    dynamicState.pDynamicStates = dynamicStates.data();

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkViewport viewport{0.0f, 0.0f, 64.0f, 64.0f, 0.0f, 1.0f};
    VkRect2D scissor{{0, 0}, {64, 64}};
    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.pViewports = &viewport;
    viewportState.scissorCount = 1;
    viewportState.pScissors = &scissor;

    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.lineWidth = 1.0f;
    rasterizer.cullMode = VK_CULL_MODE_BACK_BIT;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    Rapture::FramebufferSpecification framebuffer;
    framebuffer.depthAttachment = VK_FORMAT_D24_UNORM_S8_UINT;
    framebuffer.stencilAttachment = VK_FORMAT_D24_UNORM_S8_UINT;
    framebuffer.colorAttachments = {VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_R8G8B8A8_UNORM,
                                    VK_FORMAT_R8G8B8A8_UNORM};

    std::vector<VkPipelineColorBlendAttachmentState> blendAttachments(framebuffer.colorAttachments.size());
    for (VkPipelineColorBlendAttachmentState &attachment : blendAttachments) {
        attachment = {};
        attachment.colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    }
    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.attachmentCount = static_cast<uint32_t>(blendAttachments.size());
    colorBlending.pAttachments = blendAttachments.data();

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    depthStencil.maxDepthBounds = 1.0f;

    Rapture::GraphicsPipelineConfiguration config;
    config.dynamicState = dynamicState;
    config.inputAssemblyState = inputAssembly;
    config.viewportState = viewportState;
    config.rasterizationState = rasterizer;
    config.multisampleState = multisampling;
    config.colorBlendState = colorBlending;
    config.vertexInputState = vertexInput;
    config.depthStencilState = depthStencil;
    config.framebufferSpec = framebuffer;
    config.shader = &shader;
    return std::make_unique<Rapture::GraphicsPipeline>(config);
}

class ShaderStackUsage : public WindowlessGpuTest {
  protected:
    static std::filesystem::path glslDirectory() { return Rapture::EnginePaths::shaderDirectory() / "glsl"; }

    static void expectFitsLargeFiber(std::string_view label, const StackMeasurement &measurement)
    {
        s_reportStackMeasurement(label, measurement);
        EXPECT_LT(measurement.peakBytes, LARGE_FIBER_STACK_BYTES) << label;
    }

    /**
     * @brief Compile info for a G-buffer pass shader drawing one base material
     * @param base The base material whose G-buffer surface the shader includes
     * @return The compile info
     */
    static Rapture::ShaderCompileInfo materialCompileInfo(Rapture::ReservedAsset base)
    {
        Rapture::ShaderCompileInfo compileInfo;
        compileInfo.includePath = glslDirectory();

        Rapture::Ref<Rapture::AMaterial> material = Rapture::AssetManager::getAsset<Rapture::AMaterial>(base);
        EXPECT_TRUE(static_cast<bool>(material));
        if (material) {
            compileInfo.inMemoryIncludes.emplace(std::string(Rapture::MATERIAL_SURFACE_INCLUDE),
                                                 Rapture::MaterialManager::getSurfaceGraphManager().getMaterialSurfaceSource(
                                                     material->getGraphId(), Rapture::GP_GBUFFER));
        }
        return compileInfo;
    }

    static Rapture::ShaderCompileInfo materialSwitchCompileInfo(std::initializer_list<Rapture::ReservedAsset> bases)
    {
        Rapture::ShaderCompileInfo compileInfo;
        compileInfo.includePath = glslDirectory();

        std::vector<Rapture::GraphId> graphIds;
        for (Rapture::ReservedAsset base : bases) {
            Rapture::Ref<Rapture::AMaterial> material = Rapture::AssetManager::getAsset<Rapture::AMaterial>(base);
            EXPECT_TRUE(static_cast<bool>(material));
            if (material) {
                graphIds.push_back(material->getGraphId());
            }
        }
        std::string source = Rapture::MaterialManager::getSurfaceGraphManager().getMaterialSurfaceSwitchSource(graphIds, Rapture::GP_GBUFFER);
        EXPECT_FALSE(source.empty());
        compileInfo.inMemoryIncludes.emplace(std::string(Rapture::MATERIAL_SURFACE_INCLUDE), std::move(source));
        return compileInfo;
    }

    static void expectGlslangCompileFitsLargeFiber(const std::filesystem::path &path)
    {
        Rapture::ShaderCompileInfo compileInfo;
        compileInfo.includePath = glslDirectory();
        expectGlslangCompileFitsLargeFiber(path, compileInfo);
    }

    static void expectGlslangCompileFitsLargeFiber(const std::filesystem::path &path, const Rapture::ShaderCompileInfo &compileInfo)
    {
        std::vector<char> spirv;
        StackMeasurement measurement = s_measurePeakStackOfWork([&] {
            Rapture::ShaderCompiler compiler;
            spirv = compiler.Compile(path, compileInfo);
        });

        EXPECT_FALSE(spirv.empty()) << path;
        expectFitsLargeFiber("glslang " + path.filename().string(), measurement);
    }

    static void expectComputePipelineFitsLargeFiber(std::string_view label, const std::filesystem::path &path)
    {
        Rapture::ShaderCompileInfo compileInfo;
        compileInfo.includePath = glslDirectory();
        Rapture::Shader shader(path, compileInfo);
        ASSERT_EQ(shader.getStatus(), Rapture::ShaderStatus::READY) << path;

        std::unique_ptr<Rapture::ComputePipeline> pipeline;
        StackMeasurement measurement = s_measurePeakStackOfWork(
            [&] { pipeline = std::make_unique<Rapture::ComputePipeline>(Rapture::ComputePipelineConfiguration{&shader}); });

        EXPECT_NE(pipeline->getPipelineVk(), VK_NULL_HANDLE);
        expectFitsLargeFiber(label, measurement);
    }
};

TEST_F(ShaderStackUsage, GlslangCompilesEngineShadersWithinALargeFiberStack)
{
    expectGlslangCompileFitsLargeFiber(glslDirectory() / "GBuffer.vs.glsl");
    expectGlslangCompileFitsLargeFiber(glslDirectory() / "GBuffer.fs.glsl", materialCompileInfo(Rapture::RE_GLTF_BASE_MATERIAL));
    expectGlslangCompileFitsLargeFiber(
        glslDirectory() / "terrain/terrain_gbuffer.fs.glsl",
        materialSwitchCompileInfo({Rapture::RE_DEFAULT_MATERIAL, Rapture::RE_GLTF_BASE_MATERIAL, Rapture::RE_GRID_MATERIAL}));
    expectGlslangCompileFitsLargeFiber(glslDirectory() / "DeferredLighting.fs.glsl");
    expectGlslangCompileFitsLargeFiber(glslDirectory() / "ddgi/ProbeTrace.cs.glsl");
}

TEST_F(ShaderStackUsage, GlslangCompilesGeneratedStressShadersWithinALargeFiberStack)
{
    expectGlslangCompileFitsLargeFiber(s_writeGeneratedShader("long_chain.cs.glsl", s_buildLongStatementChainShader()));
    expectGlslangCompileFitsLargeFiber(s_writeGeneratedShader("deep_nesting.cs.glsl", s_buildDeeplyNestedExpressionShader()));
}

TEST_F(ShaderStackUsage, DriverCreatesComputePipelinesWithinALargeFiberStack)
{
    expectComputePipelineFitsLargeFiber("driver ProbeTrace.cs.glsl", glslDirectory() / "ddgi/ProbeTrace.cs.glsl");
    expectComputePipelineFitsLargeFiber("driver long_chain.cs.glsl",
                                        s_writeGeneratedShader("long_chain.cs.glsl", s_buildLongStatementChainShader()));
    expectComputePipelineFitsLargeFiber("driver deep_nesting.cs.glsl",
                                        s_writeGeneratedShader("deep_nesting.cs.glsl", s_buildDeeplyNestedExpressionShader()));
}

TEST_F(ShaderStackUsage, DriverCreatesTheGBufferPipelineWithinALargeFiberStack)
{
    Rapture::ShaderCompileInfo compileInfo = materialCompileInfo(Rapture::RE_GLTF_BASE_MATERIAL);
    Rapture::Shader shader(glslDirectory() / "GBuffer.vs.glsl", glslDirectory() / "GBuffer.fs.glsl", compileInfo);
    ASSERT_EQ(shader.getStatus(), Rapture::ShaderStatus::READY);

    std::unique_ptr<Rapture::GraphicsPipeline> pipeline;
    StackMeasurement measurement = s_measurePeakStackOfWork([&] { pipeline = s_createGBufferPipeline(shader); });

    EXPECT_NE(pipeline->getPipelineVk(), VK_NULL_HANDLE);
    expectFitsLargeFiber("driver GBuffer pipeline", measurement);
}

#endif // __linux__
