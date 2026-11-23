#include "windowless_application_environment.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/asset_manager/ReservedAssets.h>
#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/MaterialParameters.h>
#include <rapture/assets/materials/graph/MaterialGraphCompiler.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <variant>

static constexpr uint32_t GLTF_GRAPH_ID = 2;
static constexpr size_t GBUFFER_PASS = 0;
static constexpr size_t DIFFUSE_PASS = 1;

class GltfBaseMaterialGraph : public WindowlessGpuTest {
  protected:
    static Rapture::CompileResult compileGltfBaseGraph()
    {
        Rapture::Ref<Rapture::AMaterial> base = Rapture::AssetManager::getAsset<Rapture::AMaterial>(Rapture::RE_GLTF_BASE_MATERIAL);
        EXPECT_TRUE(static_cast<bool>(base));
        if (!base) {
            return {};
        }
        Rapture::MaterialGraphCompiler compiler;
        return compiler.compile(base->getGraph(), GLTF_GRAPH_ID);
    }
};

TEST_F(GltfBaseMaterialGraph, CompilesToTheExpectedGbufferFunction)
{
    Rapture::CompileResult result = compileGltfBaseGraph();
    ASSERT_TRUE(result.success);

    const std::string expected =
        "SurfaceData evalSurface_glTF_2(SurfaceInputs si, uint base){\n"
        "SurfaceData surf;\n"
        "vec4 _n0=vec4(uintBitsToFloat(u_graphPool.data[base + 11]), uintBitsToFloat(u_graphPool.data[base + 12]), "
        "uintBitsToFloat(u_graphPool.data[base + 13]), uintBitsToFloat(u_graphPool.data[base + 14]));\n"
        "uint _n1=u_graphPool.data[base + 15];\n"
        "vec2 _n2=si.uv;\n"
        "vec4 _n3=texture(u_textures[nonuniformEXT(_n1)], _n2);\n"
        "vec3 _n4=(_n3).xyz * (_n0).xyz;\n"
        "uint _n5=u_graphPool.data[base + 10];\n"
        "vec4 _n6=texture(u_textures[nonuniformEXT(_n5)], _n2);\n"
        "vec3 _n7=normalize(mat3(normalize(si.tangent), normalize(si.bitangent), normalize(si.worldNormal)) * "
        "reconstructNormalZ(((_n6).xyz).xy));\n"
        "float _n8=uintBitsToFloat(u_graphPool.data[base + 9]);\n"
        "uint _n9=u_graphPool.data[base + 8];\n"
        "vec4 _n10=texture(u_textures[nonuniformEXT(_n9)], _n2);\n"
        "float _n11=(_n10).y;\n"
        "float _n12=(_n10).z;\n"
        "float _n13=_n11 * _n8;\n"
        "float _n14=uintBitsToFloat(u_graphPool.data[base + 7]);\n"
        "float _n15=_n12 * _n14;\n"
        "float _n16=uintBitsToFloat(u_graphPool.data[base + 5]);\n"
        "uint _n17=u_graphPool.data[base + 6];\n"
        "vec4 _n18=texture(u_textures[nonuniformEXT(_n17)], _n2);\n"
        "float _n19=(_n18).x * _n16;\n"
        "vec3 _n20=vec3(uintBitsToFloat(u_graphPool.data[base + 1]), uintBitsToFloat(u_graphPool.data[base + 2]), "
        "uintBitsToFloat(u_graphPool.data[base + 3]));\n"
        "uint _n21=u_graphPool.data[base + 4];\n"
        "vec4 _n22=texture(u_textures[nonuniformEXT(_n21)], _n2);\n"
        "vec3 _n23=(_n22).xyz * _n20;\n"
        "float _n24=uintBitsToFloat(u_graphPool.data[base + 0]);\n"
        "surf.albedo=_n4;\n"
        "surf.normal=_n7;\n"
        "surf.roughness=_n13;\n"
        "surf.metallic=_n15;\n"
        "surf.ao=_n19;\n"
        "surf.specular=0.04;\n"
        "surf.emission=vec4(_n23, 1.0);\n"
        "surf.emissiveStrength=_n24;\n"
        "surf.shadingModelId=SM_OPENPBR_STANDARD;\n"
        "return surf;\n"
        "}\n";
    EXPECT_EQ(result.functions[GBUFFER_PASS].glslFunction, expected);
}

TEST_F(GltfBaseMaterialGraph, CompilesToTheExpectedDiffuseFunction)
{
    Rapture::CompileResult result = compileGltfBaseGraph();
    ASSERT_TRUE(result.success);

    const std::string expected =
        "SurfaceDataDiffuse evalSurfaceDiffuse_glTF_2(SurfaceInputs si, uint base){\n"
        "SurfaceDataDiffuse surf;\n"
        "vec4 _n0=vec4(uintBitsToFloat(u_graphPool.data[base + 11]), uintBitsToFloat(u_graphPool.data[base + 12]), "
        "uintBitsToFloat(u_graphPool.data[base + 13]), uintBitsToFloat(u_graphPool.data[base + 14]));\n"
        "uint _n1=u_graphPool.data[base + 15];\n"
        "vec2 _n2=si.uv;\n"
        "vec4 _n3=texture(u_textures[nonuniformEXT(_n1)], _n2);\n"
        "vec3 _n4=(_n3).xyz * (_n0).xyz;\n"
        "uint _n5=u_graphPool.data[base + 10];\n"
        "vec4 _n6=texture(u_textures[nonuniformEXT(_n5)], _n2);\n"
        "vec3 _n7=normalize(mat3(normalize(si.tangent), normalize(si.bitangent), normalize(si.worldNormal)) * "
        "reconstructNormalZ(((_n6).xyz).xy));\n"
        "vec3 _n8=vec3(uintBitsToFloat(u_graphPool.data[base + 1]), uintBitsToFloat(u_graphPool.data[base + 2]), "
        "uintBitsToFloat(u_graphPool.data[base + 3]));\n"
        "uint _n9=u_graphPool.data[base + 4];\n"
        "vec4 _n10=texture(u_textures[nonuniformEXT(_n9)], _n2);\n"
        "vec3 _n11=(_n10).xyz * _n8;\n"
        "float _n12=uintBitsToFloat(u_graphPool.data[base + 0]);\n"
        "surf.albedo=_n4;\n"
        "surf.normal=_n7;\n"
        "surf.emission=vec4(_n11, 1.0);\n"
        "surf.emissiveStrength=_n12;\n"
        "return surf;\n"
        "}\n";
    EXPECT_EQ(result.functions[DIFFUSE_PASS].glslFunction, expected);
}

TEST_F(GltfBaseMaterialGraph, ExposesEveryGltfParameterAtItsType)
{
    Rapture::CompileResult result = compileGltfBaseGraph();
    ASSERT_TRUE(result.success);

    const std::map<std::string, Rapture::PinType> expected = {
        {Rapture::MP_ALBEDO, Rapture::PinType::VEC4},
        {Rapture::MP_ROUGHNESS, Rapture::PinType::FLOAT},
        {Rapture::MP_METALLIC, Rapture::PinType::FLOAT},
        {Rapture::MP_AO, Rapture::PinType::FLOAT},
        {Rapture::MP_EMISSIVE, Rapture::PinType::VEC3},
        {Rapture::MP_EMISSIVE_STRENGTH, Rapture::PinType::FLOAT},
        {Rapture::MP_ALBEDO_MAP, Rapture::PinType::TEXTURE},
        {Rapture::MP_NORMAL_MAP, Rapture::PinType::TEXTURE},
        {Rapture::MP_METALLIC_ROUGHNESS_MAP, Rapture::PinType::TEXTURE},
        {Rapture::MP_AO_MAP, Rapture::PinType::TEXTURE},
        {Rapture::MP_EMISSIVE_MAP, Rapture::PinType::TEXTURE},
    };

    std::map<std::string, Rapture::PinType> exposed;
    for (const Rapture::CompiledParameter &parameter : result.parameters) {
        exposed[parameter.name] = parameter.type;
    }
    EXPECT_EQ(exposed, expected);
    EXPECT_TRUE(result.mapping.slots.empty());
}

TEST_F(GltfBaseMaterialGraph, StoresEachTextureParameterAsItsDefaultTexturesBindlessIndex)
{
    Rapture::CompileResult result = compileGltfBaseGraph();
    ASSERT_TRUE(result.success);

    Rapture::Ref<Rapture::AMaterial> base = Rapture::AssetManager::getAsset<Rapture::AMaterial>(Rapture::RE_GLTF_BASE_MATERIAL);
    const Rapture::MaterialGraph &graph = base->getGraph();

    uint32_t textureParameters = 0;
    for (const Rapture::CompiledParameter &parameter : result.parameters) {
        if (parameter.type != Rapture::PinType::TEXTURE) {
            continue;
        }
        textureParameters++;

        auto node = std::find_if(graph.nodes.begin(), graph.nodes.end(),
                                 [&](const Rapture::GraphNode &candidate) { return candidate.parameter.name == parameter.name; });
        ASSERT_NE(node, graph.nodes.end());
        const auto *texture = std::get_if<Rapture::Ref<Rapture::ATexture>>(&node->parameter.defaultValue);
        ASSERT_NE(texture, nullptr);
        ASSERT_TRUE(static_cast<bool>(*texture));
        ASSERT_LT(parameter.offset, result.defaults.size());
        EXPECT_EQ(result.defaults[parameter.offset], (*texture)->getBindlessIndex());
    }
    EXPECT_EQ(textureParameters, 5u);
    EXPECT_EQ(result.textureRefs.size(), 5u);
}
