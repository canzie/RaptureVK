#include "windowless_application_environment.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/asset_manager/ReservedAssets.h>
#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/graph/GraphDomain.h>
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>
#include <rapture/core/utils/EnginePaths.h>
#include <rapture/gpu/shaders/ShaderCompilation.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

class MaterialSurfaceSource : public WindowlessGpuTest {
  protected:
    static Rapture::GraphId graphIdOfBase(Rapture::ReservedAsset reserved)
    {
        Rapture::Ref<Rapture::AMaterial> base = Rapture::AssetManager::getAsset<Rapture::AMaterial>(reserved);
        EXPECT_TRUE(static_cast<bool>(base));
        if (!base) {
            return Rapture::INVALID_GRAPH_ID;
        }
        return base->getGraphId();
    }

    /**
     * @brief Write a fragment shader that reads one base's pass through the material surface include
     * @param domain The domain the base belongs to
     * @param pass The pass the include holds
     * @return The path of the written shader
     */
    static std::filesystem::path writeShaderCallingTheMaterialFunction(const Rapture::GraphDomainDefinition &domain,
                                                                        const Rapture::GraphPassDefinition &pass)
    {
        std::string source = "#version 460\n"
                             "#extension GL_EXT_nonuniform_qualifier : require\n"
                             "#include \"common/MaterialCommon.glsl\"\n"
                             "#include \"" +
                             std::string(Rapture::MATERIAL_SURFACE_INCLUDE) +
                             "\"\n"
                             "layout(location = 0) out vec4 outColor;\n"
                             "void main() {\n"
                             "    " +
                             std::string(domain.inputStructName) +
                             " si;\n"
                             "    " +
                             std::string(pass.structName) + " surf = " + std::string(pass.materialFunctionName) +
                             "(si, 0u);\n"
                             "    outColor = vec4(surf.albedo, 1.0);\n"
                             "}\n";

        std::filesystem::path directory = std::filesystem::temp_directory_path() / "rapture_material_surface_test";
        std::filesystem::create_directories(directory);
        std::filesystem::path path = directory / (std::string(pass.structName) + ".fs.glsl");
        std::ofstream file(path, std::ios::trunc);
        file << source;
        return path;
    }

    static void expectEveryPassCompiles(Rapture::ReservedAsset reserved)
    {
        Rapture::GraphId graphId = graphIdOfBase(reserved);
        ASSERT_NE(graphId, Rapture::INVALID_GRAPH_ID);

        Rapture::SurfaceGraphManager &graphs = Rapture::MaterialManager::getSurfaceGraphManager();
        Rapture::Ref<Rapture::AMaterial> base = Rapture::AssetManager::getAsset<Rapture::AMaterial>(reserved);
        const Rapture::GraphDomainDefinition *domain = Rapture::GraphDomainRegistry::forId(base->getGraph().domain);
        ASSERT_NE(domain, nullptr);

        Rapture::ShaderCompiler compiler;
        for (uint32_t passIndex = 0; passIndex < Rapture::GP_COUNT; ++passIndex) {
            const Rapture::GraphPassDefinition &pass = domain->passes[passIndex];
            std::string surfaceSource = graphs.getMaterialSurfaceSource(graphId, static_cast<Rapture::GraphPass>(passIndex));
            ASSERT_FALSE(surfaceSource.empty());

            Rapture::ShaderCompileInfo compileInfo;
            compileInfo.includePath = Rapture::EnginePaths::shaderDirectory() / "glsl";
            compileInfo.inMemoryIncludes.emplace(std::string(Rapture::MATERIAL_SURFACE_INCLUDE), surfaceSource);

            std::vector<char> spirv = compiler.Compile(writeShaderCallingTheMaterialFunction(*domain, pass), compileInfo);
            EXPECT_FALSE(spirv.empty()) << pass.structName << ":\n" << surfaceSource;
        }
    }
};

TEST_F(MaterialSurfaceSource, GltfBaseCompilesForEveryPass)
{
    expectEveryPassCompiles(Rapture::RE_GLTF_BASE_MATERIAL);
}

TEST_F(MaterialSurfaceSource, DefaultBaseCompilesForEveryPass)
{
    expectEveryPassCompiles(Rapture::RE_DEFAULT_MATERIAL);
}

TEST_F(MaterialSurfaceSource, GridBaseCompilesForEveryPass)
{
    expectEveryPassCompiles(Rapture::RE_GRID_MATERIAL);
}

TEST_F(MaterialSurfaceSource, NamesTheFunctionByThePassNotTheGraph)
{
    Rapture::GraphId graphId = graphIdOfBase(Rapture::RE_GLTF_BASE_MATERIAL);
    ASSERT_NE(graphId, Rapture::INVALID_GRAPH_ID);

    std::string source = Rapture::MaterialManager::getSurfaceGraphManager().getMaterialSurfaceSource(graphId, Rapture::GP_GBUFFER);
    EXPECT_NE(source.find("SurfaceData evalMaterialSurface(SurfaceInputs si, uint base){\n"), std::string::npos) << source;
    EXPECT_EQ(source.find("evalSurface_"), std::string::npos) << source;
    EXPECT_EQ(source.find("glTF"), std::string::npos) << source;
}

TEST_F(MaterialSurfaceSource, IsEmptyForAnUnknownGraph)
{
    Rapture::SurfaceGraphManager &graphs = Rapture::MaterialManager::getSurfaceGraphManager();
    EXPECT_TRUE(graphs.getMaterialSurfaceSource(Rapture::INVALID_GRAPH_ID, Rapture::GP_GBUFFER).empty());
}

TEST_F(MaterialSurfaceSource, SwitchSourceDispatchesEveryGraphAndRunsTheLastForAnUnknownId)
{
    Rapture::GraphId gltf = graphIdOfBase(Rapture::RE_GLTF_BASE_MATERIAL);
    Rapture::GraphId grid = graphIdOfBase(Rapture::RE_GRID_MATERIAL);
    ASSERT_NE(gltf, Rapture::INVALID_GRAPH_ID);
    ASSERT_NE(grid, Rapture::INVALID_GRAPH_ID);

    std::vector<Rapture::GraphId> graphIds{gltf, grid};
    std::string source =
        Rapture::MaterialManager::getSurfaceGraphManager().getMaterialSurfaceSwitchSource(graphIds, Rapture::GP_GBUFFER);
    ASSERT_FALSE(source.empty());

    std::string gltfName = "evalMaterialSurface_" + std::to_string(gltf);
    std::string gridName = "evalMaterialSurface_" + std::to_string(grid);
    EXPECT_NE(source.find("SurfaceData " + gltfName + "(SurfaceInputs si, uint base){\n"), std::string::npos) << source;
    EXPECT_NE(source.find("SurfaceData " + gridName + "(SurfaceInputs si, uint base){\n"), std::string::npos) << source;
    EXPECT_NE(source.find("SurfaceData evalMaterialSurface(uint graphId, SurfaceInputs si, uint base){\n"), std::string::npos) << source;
    EXPECT_NE(source.find("case " + std::to_string(gltf) + "u: return " + gltfName + "(si, base);\n"), std::string::npos) << source;
    EXPECT_NE(source.find("default:\ncase " + std::to_string(grid) + "u: return " + gridName + "(si, base);\n"), std::string::npos)
        << source;
    EXPECT_EQ(source.find("struct SurfaceData"), source.rfind("struct SurfaceData")) << source;
}

TEST_F(MaterialSurfaceSource, SwitchSourceIsEmptyWithoutGraphsOrWithAnUnknownOne)
{
    Rapture::SurfaceGraphManager &graphs = Rapture::MaterialManager::getSurfaceGraphManager();
    EXPECT_TRUE(graphs.getMaterialSurfaceSwitchSource({}, Rapture::GP_GBUFFER).empty());

    std::vector<Rapture::GraphId> graphIds{graphIdOfBase(Rapture::RE_DEFAULT_MATERIAL), Rapture::INVALID_GRAPH_ID};
    EXPECT_TRUE(graphs.getMaterialSurfaceSwitchSource(graphIds, Rapture::GP_GBUFFER).empty());
}
