#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/graph/GraphDomain.h>
#include <rapture/assets/materials/graph/MaterialGraph.h>
#include <rapture/assets/materials/graph/MaterialGraphCompiler.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using Rapture::CompileResult;
using Rapture::MaterialCompilerDiagnosticLevel;
using Rapture::MaterialGraph;
using Rapture::PinType;
using Rapture::PinValue;

static constexpr uint32_t SINK_ID = 100;

static constexpr uint32_t SINK_PIN_ALBEDO = 0;
static constexpr uint32_t SINK_PIN_ROUGHNESS = 2;
static constexpr uint32_t SINK_PIN_METALLIC = 3;
static constexpr uint32_t SINK_PIN_EMISSION = 5;

class MaterialGraphCompilerTest : public ::testing::Test {
  protected:
    void SetUp() override { Rapture::GraphDomainRegistry::registerBuiltins(); }

    static MaterialGraph makeGraphWithSink(std::string name)
    {
        MaterialGraph graph;
        graph.name = std::move(name);
        graph.nodes.push_back({.id = SINK_ID, .type = Rapture::MNT_SURFACE_OUTPUT});
        graph.outputNodeId = SINK_ID;
        return graph;
    }

    static CompileResult compileGraph(const MaterialGraph &graph)
    {
        Rapture::MaterialGraphCompiler compiler;
        return compiler.compile(graph);
    }

    static bool hasDiagnostic(const CompileResult &result, MaterialCompilerDiagnosticLevel level, uint32_t nodeId)
    {
        for (const auto &diagnostic : result.diagnostics) {
            if (diagnostic.level == level && diagnostic.nodeId == nodeId) {
                return true;
            }
        }
        return false;
    }

    static bool hasDiagnosticContaining(const CompileResult &result, MaterialCompilerDiagnosticLevel level, std::string_view text)
    {
        for (const auto &diagnostic : result.diagnostics) {
            if (diagnostic.level == level && diagnostic.message.find(text) != std::string::npos) {
                return true;
            }
        }
        return false;
    }

    static uint32_t floatBits(float value)
    {
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(float));
        return bits;
    }
};

TEST_F(MaterialGraphCompilerTest, EmitsTheExpectedFunctionForEveryPass)
{
    MaterialGraph graph = makeGraphWithSink("Small");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_TEXCOORD});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_SPLIT_VEC2});
    graph.nodes.push_back({.id = 3, .type = Rapture::MNT_CONSTANT_FLOAT, .inputValues = {PinValue(0.25f)}});
    graph.nodes.push_back({.id = 4, .type = Rapture::MNT_MULTIPLY_FLOAT});
    graph.nodes[0].inputValues = {std::nullopt, std::nullopt, std::nullopt, PinValue(0.75f)};
    graph.connections = {{1, 0, 2, 0}, {2, 0, 4, 0}, {3, 0, 4, 1}, {4, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);

    const std::string expectedGbuffer = "SurfaceData surf;\n"
                                        "float _n0=uintBitsToFloat(u_graphPool.data[base + 0]);\n"
                                        "vec2 _n1=si.uv;\n"
                                        "float _n2=(_n1).x;\n"
                                        "float _n3=_n2 * _n0;\n"
                                        "surf.albedo=vec3(1.0, 1.0, 1.0);\n"
                                        "surf.normal=normalize(si.worldNormal);\n"
                                        "surf.roughness=_n3;\n"
                                        "surf.metallic=uintBitsToFloat(u_graphPool.data[base + 1]);\n"
                                        "surf.ao=1.0;\n"
                                        "surf.specular=0.04;\n"
                                        "surf.emission=vec4(1.0, 1.0, 1.0, 1.0);\n"
                                        "surf.emissiveStrength=0.0;\n"
                                        "surf.height=0.5;\n"
                                        "surf.shadingModelId=SM_OPENPBR_STANDARD;\n"
                                        "return surf;\n";
    EXPECT_EQ(result.functions[Rapture::GP_GBUFFER].glslBody, expectedGbuffer);

    // roughness and metallic are not diffuse channels, so the nodes feeding them are not emitted
    const std::string expectedDiffuse = "SurfaceDataDiffuse surf;\n"
                                        "surf.albedo=vec3(1.0, 1.0, 1.0);\n"
                                        "surf.normal=normalize(si.worldNormal);\n"
                                        "surf.emission=vec4(1.0, 1.0, 1.0, 1.0);\n"
                                        "surf.emissiveStrength=0.0;\n"
                                        "return surf;\n";
    EXPECT_EQ(result.functions[Rapture::GP_DIFFUSE].glslBody, expectedDiffuse);

    EXPECT_EQ(result.defaults, (Rapture::GraphInstanceData{floatBits(0.25f), floatBits(0.75f)}));
}

TEST_F(MaterialGraphCompilerTest, EmitsEveryNodeAfterTheNodesItReads)
{
    MaterialGraph graph = makeGraphWithSink("Chain");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_NORMALIZE_VEC3});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_ADD_VEC3});
    graph.nodes.push_back({.id = 3, .type = Rapture::MNT_POSITION});
    graph.nodes.push_back({.id = 4, .type = Rapture::MNT_NORMAL});
    graph.connections = {{3, 0, 2, 0}, {4, 0, 2, 1}, {2, 0, 1, 0}, {1, 0, SINK_ID, SINK_PIN_ALBEDO}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    const std::string &glsl = result.functions[Rapture::GP_GBUFFER].glslBody;

    size_t position = glsl.find("=si.worldPos;");
    size_t normal = glsl.find("=si.worldNormal;");
    size_t add = glsl.find(" + ");
    size_t normalize = glsl.find("=normalize(_n");
    ASSERT_NE(position, std::string::npos);
    ASSERT_NE(normal, std::string::npos);
    ASSERT_NE(add, std::string::npos);
    ASSERT_NE(normalize, std::string::npos);
    EXPECT_LT(position, add);
    EXPECT_LT(normal, add);
    EXPECT_LT(add, normalize);
}

TEST_F(MaterialGraphCompilerTest, EmitsANodeReadByTwoConsumersOnce)
{
    MaterialGraph graph = makeGraphWithSink("Shared");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_TEXCOORD});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_SPLIT_VEC2});
    graph.connections = {{1, 0, 2, 0}, {2, 0, SINK_ID, SINK_PIN_ROUGHNESS}, {2, 1, SINK_ID, SINK_PIN_METALLIC}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    const std::string &glsl = result.functions[Rapture::GP_GBUFFER].glslBody;

    std::string_view uvRead = "=si.uv;";
    size_t first = glsl.find(uvRead);
    ASSERT_NE(first, std::string::npos);
    EXPECT_EQ(glsl.find(uvRead, first + 1), std::string::npos);
    EXPECT_NE(glsl.find("surf.roughness=_n1;"), std::string::npos);
    EXPECT_NE(glsl.find("surf.metallic=_n2;"), std::string::npos);
}

TEST_F(MaterialGraphCompilerTest, EmitsOnlyTheOutputsOfAMultiOutputNodeThatAreWired)
{
    MaterialGraph graph = makeGraphWithSink("Split");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_CONSTANT_VEC4});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_SPLIT_VEC4});
    graph.connections = {{1, 0, 2, 0}, {2, 2, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    const std::string &glsl = result.functions[Rapture::GP_GBUFFER].glslBody;

    EXPECT_NE(glsl.find("float _n1=(_n0).z;"), std::string::npos);
    EXPECT_EQ(glsl.find(").x;"), std::string::npos);
    EXPECT_EQ(glsl.find(").y;"), std::string::npos);
    EXPECT_EQ(glsl.find(").w;"), std::string::npos);
}

TEST_F(MaterialGraphCompilerTest, ReportsAndSkipsNodesThatDoNotReachTheOutput)
{
    MaterialGraph graph = makeGraphWithSink("Dead");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_CONSTANT_FLOAT, .inputValues = {PinValue(0.5f)}});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_CONSTANT_FLOAT, .inputValues = {PinValue(2.0f)}});
    graph.nodes.push_back({.id = 3, .type = Rapture::MNT_SIN_FLOAT});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}, {2, 0, 3, 0}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    EXPECT_FALSE(result.hasErrors());

    EXPECT_TRUE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::INFO, 2));
    EXPECT_TRUE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::INFO, 3));
    EXPECT_FALSE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::INFO, 1));
    EXPECT_FALSE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::INFO, SINK_ID));

    EXPECT_EQ(result.mapping.slots.count(Rapture::Graph_pinKey(2, 0)), 0u);
    EXPECT_EQ(result.defaults, (Rapture::GraphInstanceData{floatBits(0.5f)}));
    EXPECT_EQ(result.functions[Rapture::GP_GBUFFER].glslBody.find("sin("), std::string::npos);
}

TEST_F(MaterialGraphCompilerTest, CoercesAValueToThePinTypeItIsWiredInto)
{
    struct CoercionCase {
        Rapture::NodeTypeId sourceType;
        uint32_t sinkPin;
        std::string_view expectedField;
    };
    const std::vector<CoercionCase> cases = {
        {Rapture::MNT_CONSTANT_FLOAT, SINK_PIN_ALBEDO, "surf.albedo=vec3(_n0);"},
        {Rapture::MNT_CONSTANT_INT, SINK_PIN_ROUGHNESS, "surf.roughness=float(_n0);"},
        {Rapture::MNT_CONSTANT_VEC2, SINK_PIN_ALBEDO, "surf.albedo=vec3(_n0, 0.0);"},
        {Rapture::MNT_CONSTANT_VEC2, SINK_PIN_EMISSION, "surf.emission=vec4(_n0, 0.0, 0.0);"},
        {Rapture::MNT_CONSTANT_VEC3, SINK_PIN_EMISSION, "surf.emission=vec4(_n0, 1.0);"},
        {Rapture::MNT_CONSTANT_VEC4, SINK_PIN_ALBEDO, "surf.albedo=(_n0).xyz;"},
        {Rapture::MNT_CONSTANT_VEC4, SINK_PIN_ROUGHNESS, "surf.roughness=(_n0).x;"},
        {Rapture::MNT_CONSTANT_VEC3, SINK_PIN_ALBEDO, "surf.albedo=_n0;"},
    };

    for (const auto &coercion : cases) {
        MaterialGraph graph = makeGraphWithSink("Coerce");
        graph.nodes.push_back({.id = 1, .type = coercion.sourceType});
        graph.connections = {{1, 0, SINK_ID, coercion.sinkPin}};

        CompileResult result = compileGraph(graph);
        ASSERT_TRUE(result.success);
        EXPECT_NE(result.functions[Rapture::GP_GBUFFER].glslBody.find(coercion.expectedField), std::string::npos)
            << "expected '" << coercion.expectedField << "' in\n"
            << result.functions[Rapture::GP_GBUFFER].glslBody;
    }
}

TEST_F(MaterialGraphCompilerTest, CoercesAVectorIntoAnIntPinThroughItsFirstChannel)
{
    MaterialGraph graph = makeGraphWithSink("VectorToInt");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_CONSTANT_VEC3});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_ADD_INT});
    graph.connections = {{1, 0, 2, 0}, {2, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    EXPECT_NE(result.functions[Rapture::GP_GBUFFER].glslBody.find("int _n1=int((_n0).x) + 0;"), std::string::npos)
        << result.functions[Rapture::GP_GBUFFER].glslBody;
}

TEST_F(MaterialGraphCompilerTest, BakesTheDefaultOfAnUnwiredUnauthoredPinAsALiteral)
{
    MaterialGraph graph = makeGraphWithSink("Literals");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_MIX_FLOAT});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    EXPECT_NE(result.functions[Rapture::GP_GBUFFER].glslBody.find("float _n0=mix(0.0, 1.0, 0.5);"), std::string::npos)
        << result.functions[Rapture::GP_GBUFFER].glslBody;
    EXPECT_TRUE(result.mapping.slots.empty());
    EXPECT_TRUE(result.defaults.empty());
}

TEST_F(MaterialGraphCompilerTest, PacksAuthoredValuesInDependencyOrder)
{
    MaterialGraph graph = makeGraphWithSink("Layout");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_CONSTANT_VEC3, .inputValues = {PinValue(glm::vec3(1.0f, 2.0f, 3.0f))}});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_CONSTANT_FLOAT, .inputValues = {PinValue(0.5f)}});
    graph.nodes.push_back({.id = 3, .type = Rapture::MNT_CONSTANT_VEC4, .inputValues = {PinValue(glm::vec4(4.0f, 5.0f, 6.0f, 7.0f))}});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ALBEDO}, {2, 0, SINK_ID, SINK_PIN_ROUGHNESS}, {3, 0, SINK_ID, SINK_PIN_EMISSION}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    ASSERT_EQ(result.mapping.slots.size(), 3u);

    const auto &vec4Slot = result.mapping.slots.at(Rapture::Graph_pinKey(3, 0));
    const auto &floatSlot = result.mapping.slots.at(Rapture::Graph_pinKey(2, 0));
    const auto &vec3Slot = result.mapping.slots.at(Rapture::Graph_pinKey(1, 0));
    EXPECT_EQ(vec4Slot.offset, 0u);
    EXPECT_EQ(vec4Slot.type, PinType::VEC4);
    EXPECT_EQ(floatSlot.offset, 4u);
    EXPECT_EQ(floatSlot.type, PinType::FLOAT);
    EXPECT_EQ(vec3Slot.offset, 5u);
    EXPECT_EQ(vec3Slot.type, PinType::VEC3);

    EXPECT_EQ(result.defaults, (Rapture::GraphInstanceData{floatBits(4.0f), floatBits(5.0f), floatBits(6.0f), floatBits(7.0f),
                                                           floatBits(0.5f), floatBits(1.0f), floatBits(2.0f), floatBits(3.0f)}));
}

TEST_F(MaterialGraphCompilerTest, PacksAnAuthoredIntAsItsIntegerValue)
{
    MaterialGraph graph = makeGraphWithSink("Int");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_CONSTANT_INT, .inputValues = {PinValue(-3)}});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    EXPECT_EQ(result.defaults, (Rapture::GraphInstanceData{static_cast<uint32_t>(-3)}));
    EXPECT_NE(result.functions[Rapture::GP_GBUFFER].glslBody.find("int _n0=int(u_graphPool.data[base + 0]);"), std::string::npos);
}

TEST_F(MaterialGraphCompilerTest, GivesNoSlotToAWiredPinEvenWhenItHasAnAuthoredValue)
{
    MaterialGraph graph = makeGraphWithSink("WiredAuthored");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_TEXCOORD});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_SPLIT_VEC2});
    graph.nodes.push_back({.id = 3, .type = Rapture::MNT_MULTIPLY_FLOAT, .inputValues = {PinValue(9.0f), PinValue(2.0f)}});
    graph.connections = {{1, 0, 2, 0}, {2, 0, 3, 0}, {3, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    EXPECT_EQ(result.mapping.slots.count(Rapture::Graph_pinKey(3, 0)), 0u);
    ASSERT_EQ(result.mapping.slots.count(Rapture::Graph_pinKey(3, 1)), 1u);
    EXPECT_EQ(result.defaults, (Rapture::GraphInstanceData{floatBits(2.0f)}));
}

TEST_F(MaterialGraphCompilerTest, ReadsAnAuthoredSinkPinFromItsSlot)
{
    MaterialGraph graph = makeGraphWithSink("SinkValue");
    graph.nodes[0].inputValues = {PinValue(glm::vec3(0.1f, 0.2f, 0.3f))};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    const auto &slot = result.mapping.slots.at(Rapture::Graph_pinKey(SINK_ID, SINK_PIN_ALBEDO));
    EXPECT_EQ(slot.offset, 0u);
    EXPECT_NE(result.functions[Rapture::GP_GBUFFER].glslBody.find("surf.albedo=vec3(uintBitsToFloat(u_graphPool.data[base + 0]), "
                                                               "uintBitsToFloat(u_graphPool.data[base + 1]), "
                                                               "uintBitsToFloat(u_graphPool.data[base + 2]));"),
              std::string::npos)
        << result.functions[Rapture::GP_GBUFFER].glslBody;
}

TEST_F(MaterialGraphCompilerTest, GivesAParameterANamedSlotHoldingItsDefault)
{
    MaterialGraph graph = makeGraphWithSink("Parameter");
    graph.parameters.push_back({.id = 1, .name = "rough", .type = PinType::FLOAT, .defaultValue = PinValue(0.3f)});
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 1});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    ASSERT_EQ(result.parameters.size(), 1u);
    EXPECT_EQ(result.parameters[0].name, "rough");
    EXPECT_EQ(result.parameters[0].type, PinType::FLOAT);
    EXPECT_EQ(result.parameters[0].offset, 0u);
    EXPECT_TRUE(result.mapping.slots.empty());
    EXPECT_EQ(result.defaults, (Rapture::GraphInstanceData{floatBits(0.3f)}));
    EXPECT_NE(result.functions[Rapture::GP_GBUFFER].glslBody.find("float _n0=uintBitsToFloat(u_graphPool.data[base + 0]);"),
              std::string::npos)
        << result.functions[Rapture::GP_GBUFFER].glslBody;
}

TEST_F(MaterialGraphCompilerTest, PacksParametersAndInlineValuesInDependencyOrder)
{
    MaterialGraph graph = makeGraphWithSink("Mixed");
    graph.parameters.push_back({.id = 1, .name = "tint", .type = PinType::VEC3, .defaultValue = PinValue(glm::vec3(1.0f, 2.0f, 3.0f))});
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_VEC3, .parameterId = 1});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_CONSTANT_FLOAT, .inputValues = {PinValue(0.5f)}});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ALBEDO}, {2, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    EXPECT_EQ(result.mapping.slots.at(Rapture::Graph_pinKey(2, 0)).offset, 0u);
    ASSERT_EQ(result.parameters.size(), 1u);
    EXPECT_EQ(result.parameters[0].offset, 1u);
    EXPECT_EQ(result.defaults, (Rapture::GraphInstanceData{floatBits(0.5f), floatBits(1.0f), floatBits(2.0f), floatBits(3.0f)}));
}

TEST_F(MaterialGraphCompilerTest, FeedsATextureParameterIntoATextureSample)
{
    MaterialGraph graph = makeGraphWithSink("TextureParameter");
    graph.parameters.push_back({.id = 1, .name = "map", .type = PinType::TEXTURE});
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_TEXTURE, .parameterId = 1});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_TEXTURE_SAMPLE});
    graph.connections = {{1, 0, 2, 0}, {2, 0, SINK_ID, SINK_PIN_ALBEDO}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    ASSERT_EQ(result.parameters.size(), 1u);
    EXPECT_EQ(result.parameters[0].type, PinType::TEXTURE);
    EXPECT_EQ(result.defaults, (Rapture::GraphInstanceData{0u}));
    ASSERT_EQ(result.textureSlots.size(), 1u);
    EXPECT_EQ(result.textureSlots[0].offset, 0u);
    EXPECT_EQ(result.textureSlots[0].texture, Rapture::INVALID_ASSET_HANDLE);

    const std::string &glsl = result.functions[Rapture::GP_GBUFFER].glslBody;
    EXPECT_NE(glsl.find("uint _n0=u_graphPool.data[base + 0];"), std::string::npos) << glsl;
    EXPECT_NE(glsl.find("vec4 _n1=texture(u_textures[nonuniformEXT(_n0)], vec2(0.0, 0.0));"), std::string::npos) << glsl;
}

TEST_F(MaterialGraphCompilerTest, RejectsATextureWiredIntoANonTexturePin)
{
    MaterialGraph graph = makeGraphWithSink("TextureAsFloat");
    graph.parameters.push_back({.id = 1, .name = "map", .type = PinType::TEXTURE});
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_TEXTURE, .parameterId = 1});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::ERROR, SINK_ID));
}

TEST_F(MaterialGraphCompilerTest, RejectsAParameterWithoutAName)
{
    MaterialGraph graph = makeGraphWithSink("Unnamed");
    graph.parameters.push_back({.id = 1, .type = PinType::FLOAT});
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 1});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasDiagnosticContaining(result, MaterialCompilerDiagnosticLevel::ERROR, "no name"));
}

TEST_F(MaterialGraphCompilerTest, RejectsTwoParametersWithTheSameName)
{
    MaterialGraph graph = makeGraphWithSink("SameName");
    graph.parameters.push_back({.id = 1, .name = "value", .type = PinType::FLOAT});
    graph.parameters.push_back({.id = 2, .name = "value", .type = PinType::FLOAT});
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 1});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 2});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}, {2, 0, SINK_ID, SINK_PIN_METALLIC}};

    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasDiagnosticContaining(result, MaterialCompilerDiagnosticLevel::ERROR, "'value'"));
}

TEST_F(MaterialGraphCompilerTest, KeepsParametersThroughASerializeRoundTrip)
{
    MaterialGraph graph = makeGraphWithSink("RoundTrip");
    graph.parameters.push_back(
        {.id = 7, .name = "tint", .type = PinType::VEC3, .defaultValue = PinValue(glm::vec3(1.0f, 2.0f, 3.0f)), .locked = true});
    graph.parameters.push_back({.id = 9, .name = "map", .type = PinType::TEXTURE, .defaultValue = PinValue(Rapture::AssetHandle{42})});
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_VEC3, .parameterId = 7});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_PARAMETER_TEXTURE, .parameterId = 9});

    std::optional<MaterialGraph> restored = MaterialGraph::deserialize(graph.serialize());
    ASSERT_TRUE(restored.has_value());

    const Rapture::GraphNode *tintNode = restored->findNode(1);
    ASSERT_NE(tintNode, nullptr);
    EXPECT_EQ(tintNode->parameterId, 7u);

    const Rapture::GraphParameter *tint = restored->findParameter(7);
    ASSERT_NE(tint, nullptr);
    EXPECT_EQ(tint->name, "tint");
    EXPECT_EQ(tint->type, PinType::VEC3);
    EXPECT_EQ(tint->defaultValue.v3, glm::vec3(1.0f, 2.0f, 3.0f));
    EXPECT_TRUE(tint->locked);

    const Rapture::GraphParameter *map = restored->findParameter(9);
    ASSERT_NE(map, nullptr);
    EXPECT_EQ(map->name, "map");
    EXPECT_EQ(map->type, PinType::TEXTURE);
    EXPECT_EQ(map->defaultValue.texture, Rapture::AssetHandle{42});
    EXPECT_FALSE(map->locked);
}

TEST_F(MaterialGraphCompilerTest, SharesOneSlotBetweenNodesReadingTheSameParameter)
{
    MaterialGraph graph = makeGraphWithSink("SharedParameter");
    graph.parameters.push_back({.id = 1, .name = "value", .type = PinType::FLOAT, .defaultValue = PinValue(0.4f)});
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 1});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 1});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}, {2, 0, SINK_ID, SINK_PIN_METALLIC}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    ASSERT_EQ(result.parameters.size(), 1u);
    EXPECT_EQ(result.defaults, (Rapture::GraphInstanceData{floatBits(0.4f)}));
}

TEST_F(MaterialGraphCompilerTest, RejectsAParameterNodeWhoseParameterHoldsAnotherType)
{
    MaterialGraph graph = makeGraphWithSink("MismatchedParameter");
    graph.parameters.push_back({.id = 1, .name = "tint", .type = PinType::VEC3});
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 1});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::ERROR, 1));
}

TEST_F(MaterialGraphCompilerTest, ExposesNoParameterForADeadParameterNode)
{
    MaterialGraph graph = makeGraphWithSink("DeadParameter");
    graph.parameters.push_back({.id = 1, .name = "unused", .type = PinType::FLOAT});
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 1});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 1});

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    EXPECT_TRUE(result.parameters.empty());
    EXPECT_TRUE(result.defaults.empty());
}

TEST_F(MaterialGraphCompilerTest, EmitsTheSameGlslForGraphsThatDifferOnlyInName)
{
    MaterialGraph named = makeGraphWithSink("1 my-graph");
    named.parameters.push_back({.id = 1, .name = "userTyped", .type = PinType::FLOAT});
    named.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 1});
    named.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}};
    MaterialGraph renamed = named;
    renamed.name = "other";

    CompileResult namedResult = compileGraph(named);
    CompileResult renamedResult = compileGraph(renamed);
    ASSERT_TRUE(namedResult.success);
    ASSERT_TRUE(renamedResult.success);
    for (size_t pass = 0; pass < namedResult.functions.size(); ++pass) {
        EXPECT_EQ(namedResult.functions[pass].glslBody, renamedResult.functions[pass].glslBody);
        EXPECT_EQ(namedResult.functions[pass].glslBody.find("my"), std::string::npos);
        EXPECT_EQ(namedResult.functions[pass].glslBody.find("userTyped"), std::string::npos);
    }
}

TEST_F(MaterialGraphCompilerTest, RejectsATexturePinWithNoTextureWiredOrSet)
{
    MaterialGraph graph = makeGraphWithSink("NoTexture");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_TEXTURE_SAMPLE});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ALBEDO}};

    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::ERROR, 1));
}

TEST_F(MaterialGraphCompilerTest, CompilesWithADeadNodeMissingItsTexture)
{
    MaterialGraph graph = makeGraphWithSink("UnfinishedNode");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_TEXTURE_SAMPLE});

    CompileResult result = compileGraph(graph);
    EXPECT_TRUE(result.success);
    EXPECT_FALSE(result.hasErrors());
    EXPECT_TRUE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::INFO, 1));
}

TEST_F(MaterialGraphCompilerTest, RejectsANonTextureWiredIntoATexturePin)
{
    MaterialGraph graph = makeGraphWithSink("FloatAsTexture");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_CONSTANT_FLOAT});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_TEXTURE_SAMPLE});
    graph.connections = {{1, 0, 2, 0}, {2, 0, SINK_ID, SINK_PIN_ALBEDO}};

    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::ERROR, 2));
}

TEST_F(MaterialGraphCompilerTest, RejectsANodeOfAnUnregisteredType)
{
    MaterialGraph graph = makeGraphWithSink("Unregistered");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_NONE});

    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::ERROR, 1));
}

TEST_F(MaterialGraphCompilerTest, RejectsAConnectionToAMissingNode)
{
    MaterialGraph missingSource = makeGraphWithSink("MissingSource");
    missingSource.connections = {{99, 0, SINK_ID, SINK_PIN_ROUGHNESS}};
    CompileResult sourceResult = compileGraph(missingSource);
    EXPECT_FALSE(sourceResult.success);
    EXPECT_TRUE(hasDiagnostic(sourceResult, MaterialCompilerDiagnosticLevel::ERROR, SINK_ID));

    MaterialGraph missingDestination = makeGraphWithSink("MissingDestination");
    missingDestination.nodes.push_back({.id = 1, .type = Rapture::MNT_CONSTANT_FLOAT});
    missingDestination.connections = {{1, 0, 99, 0}};
    CompileResult destinationResult = compileGraph(missingDestination);
    EXPECT_FALSE(destinationResult.success);
    EXPECT_TRUE(hasDiagnostic(destinationResult, MaterialCompilerDiagnosticLevel::ERROR, 1));
}

TEST_F(MaterialGraphCompilerTest, RejectsAConnectionToAPinTheNodeDoesNotHave)
{
    MaterialGraph badOutput = makeGraphWithSink("BadOutputPin");
    badOutput.nodes.push_back({.id = 1, .type = Rapture::MNT_CONSTANT_FLOAT});
    badOutput.connections = {{1, 5, SINK_ID, SINK_PIN_ROUGHNESS}};
    CompileResult outputResult = compileGraph(badOutput);
    EXPECT_FALSE(outputResult.success);
    EXPECT_TRUE(hasDiagnostic(outputResult, MaterialCompilerDiagnosticLevel::ERROR, 1));

    MaterialGraph badInput = makeGraphWithSink("BadInputPin");
    badInput.nodes.push_back({.id = 1, .type = Rapture::MNT_CONSTANT_FLOAT});
    badInput.connections = {{1, 0, SINK_ID, 20}};
    CompileResult inputResult = compileGraph(badInput);
    EXPECT_FALSE(inputResult.success);
    EXPECT_TRUE(hasDiagnostic(inputResult, MaterialCompilerDiagnosticLevel::ERROR, SINK_ID));
}

TEST_F(MaterialGraphCompilerTest, RejectsAnInputPinWithTwoIncomingConnections)
{
    MaterialGraph graph = makeGraphWithSink("DoubleWired");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_CONSTANT_FLOAT});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_CONSTANT_FLOAT});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}, {2, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::ERROR, SINK_ID));
}

TEST_F(MaterialGraphCompilerTest, RejectsACycle)
{
    MaterialGraph graph = makeGraphWithSink("Cycle");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_ADD_FLOAT});
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_ADD_FLOAT});
    graph.connections = {{1, 0, 2, 0}, {2, 0, 1, 0}, {2, 0, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasDiagnosticContaining(result, MaterialCompilerDiagnosticLevel::ERROR, "cycle"));
}

TEST_F(MaterialGraphCompilerTest, RejectsAGraphWithoutItsOutputNode)
{
    MaterialGraph graph = makeGraphWithSink("NoOutput");
    graph.outputNodeId = 42;

    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(result.hasErrors());
}

TEST_F(MaterialGraphCompilerTest, RejectsAnOutputNodeOfTheWrongType)
{
    MaterialGraph graph = makeGraphWithSink("WrongSink");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_CONSTANT_FLOAT});
    graph.outputNodeId = 1;

    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::ERROR, 1));
}

TEST_F(MaterialGraphCompilerTest, SamplesAnImageAtTheMeshCoordinateUntilItsCoordinateIsWired)
{
    MaterialGraph graph = makeGraphWithSink("Image");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_IMAGE, .settingValues = {Rapture::PinValue(Rapture::AssetHandle(77))}});
    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ALBEDO}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    ASSERT_EQ(result.textureSlots.size(), 1u);
    EXPECT_EQ(result.textureSlots[0].texture, Rapture::AssetHandle(77));
    EXPECT_EQ(result.textureSlots[0].noiseNodeId, Rapture::INVALID_GRAPH_NODE_ID);
    const std::string unwired = result.functions[0].glslBody;
    EXPECT_NE(unwired.find("texture(u_textures"), std::string::npos);
    EXPECT_EQ(unwired.find('{'), std::string::npos);

    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_CONSTANT_VEC2, .inputValues = {Rapture::PinValue(glm::vec2(0.5f))}});
    graph.connections.push_back({2, 0, 1, 0});
    CompileResult wired = compileGraph(graph);
    ASSERT_TRUE(wired.success);
    EXPECT_NE(wired.functions[0].glslBody, unwired);
}

TEST_F(MaterialGraphCompilerTest, RejectsALiveImageWithoutATexture)
{
    MaterialGraph graph = makeGraphWithSink("EmptyImage");
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_IMAGE});
    EXPECT_TRUE(compileGraph(graph).success);

    graph.connections = {{1, 0, SINK_ID, SINK_PIN_ALBEDO}};
    CompileResult result = compileGraph(graph);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasDiagnostic(result, MaterialCompilerDiagnosticLevel::ERROR, 1));
}

TEST_F(MaterialGraphCompilerTest, NamesTheNoiseNodeWhoseTextureASlotTakes)
{
    MaterialGraph graph = makeGraphWithSink("Noise");
    graph.nodes.push_back({.id = 5, .type = Rapture::MNT_TEXTURE_RIDGED});
    graph.nodes.push_back({.id = 6, .type = Rapture::MNT_TEXTURE_PERLIN});
    graph.connections = {{5, 1, SINK_ID, SINK_PIN_ROUGHNESS}};

    CompileResult result = compileGraph(graph);
    ASSERT_TRUE(result.success);
    ASSERT_EQ(result.textureSlots.size(), 1u);
    EXPECT_EQ(result.textureSlots[0].noiseNodeId, 5u);
}

TEST_F(MaterialGraphCompilerTest, RejectsMoreNodesThanAGraphMayHold)
{
    MaterialGraph graph = makeGraphWithSink("Full");
    for (uint32_t id = SINK_ID + 1; graph.nodes.size() < Rapture::MAX_GRAPH_NODES; ++id) {
        graph.nodes.push_back({.id = id, .type = Rapture::MNT_CONSTANT_FLOAT});
    }
    EXPECT_TRUE(compileGraph(graph).success);

    graph.nodes.push_back({.id = UINT32_MAX - 1, .type = Rapture::MNT_CONSTANT_FLOAT});
    EXPECT_FALSE(compileGraph(graph).success);
}
