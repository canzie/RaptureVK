#include "windowless_application_environment.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/MaterialInstance.h>
#include <rapture/assets/materials/graph/MaterialNodeRegistry.h>
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>
#include <rapture/assets/textures/ATexture.h>
#include <rapture/renderer/generators/textures/ProceduralTextures.h>
#include <rapture/messages/MessageLog.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

static constexpr uint32_t SINK_ID = 100;
static constexpr uint32_t SINK_PIN_ALBEDO = 0;
static constexpr uint32_t SINK_PIN_ROUGHNESS = 2;

class BaseMaterialGraphEdit : public WindowlessGpuTest {
  protected:
    static Rapture::MaterialGraph makeRoughnessGraph()
    {
        Rapture::MaterialGraph graph;
        graph.name = "SetGraphTest";
        graph.nodes.push_back({.id = SINK_ID, .type = Rapture::MNT_SURFACE_OUTPUT});
        graph.parameters.push_back({.id = 1, .name = "rough", .type = Rapture::PinType::FLOAT, .defaultValue = Rapture::PinValue(0.5f)});
        graph.nodes.push_back({.id = 1, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 1});
        graph.connections = {{1, 0, SINK_ID, SINK_PIN_ROUGHNESS}};
        graph.outputNodeId = SINK_ID;
        return graph;
    }

    static Rapture::Ref<Rapture::AMaterial> createBase(const std::string &name, Rapture::MaterialGraph graph)
    {
        std::vector<Rapture::GraphDiagnostic> diagnostics;
        Rapture::GraphId graphId = Rapture::MaterialManager::getSurfaceGraphManager().registerGraph(graph, diagnostics);
        EXPECT_NE(graphId, Rapture::INVALID_GRAPH_ID);
        std::filesystem::path folder = std::filesystem::temp_directory_path() / "rapture_base_material_set_graph_test";
        std::filesystem::create_directories(folder);
        return Rapture::MaterialManager::createMaterial(name, graphId, std::move(graph), folder);
    }
};

TEST_F(BaseMaterialGraphEdit, KeepsAnInstancesOverrideWhenItsParameterMoves)
{
    Rapture::Ref<Rapture::AMaterial> base = createBase("SetGraphMoved", makeRoughnessGraph());
    ASSERT_TRUE(static_cast<bool>(base));
    Rapture::MaterialInstance instance(base, "Instance");
    instance.setParameter<float>("rough", 0.25f);

    // a vec3 parameter ahead of it pushes the roughness parameter to a later slot
    Rapture::MaterialGraph edited = makeRoughnessGraph();
    edited.parameters.push_back({.id = 2, .name = "tint", .type = Rapture::PinType::VEC3, .defaultValue = Rapture::PinValue(glm::vec3(1.0f))});
    edited.nodes.push_back({.id = 2, .type = Rapture::MNT_PARAMETER_VEC3, .parameterId = 2});
    edited.connections.push_back({2, 0, SINK_ID, SINK_PIN_ALBEDO});

    const uint32_t roughOffsetBefore = base->findParameter("rough")->offset;
    base->setGraph(edited);
    ASSERT_TRUE(base.get()->compileGraph());
    ASSERT_NE(base->findParameter("tint"), nullptr);
    EXPECT_NE(base->findParameter("rough")->offset, roughOffsetBefore);

    EXPECT_FLOAT_EQ(instance.getParameter<float>("rough"), 0.25f);
    EXPECT_EQ(instance.getParameter<glm::vec3>("tint"), glm::vec3(1.0f));
}

TEST_F(BaseMaterialGraphEdit, DropsAnOverrideWhoseParameterChangedType)
{
    Rapture::Ref<Rapture::AMaterial> base = createBase("SetGraphRetyped", makeRoughnessGraph());
    ASSERT_TRUE(static_cast<bool>(base));
    Rapture::MaterialInstance instance(base, "Instance");
    instance.setParameter<float>("rough", 0.25f);

    Rapture::MaterialGraph edited = makeRoughnessGraph();
    edited.nodes[1].type = Rapture::MNT_PARAMETER_VEC2;
    edited.parameters[0].type = Rapture::PinType::VEC2;
    edited.parameters[0].defaultValue = Rapture::PinValue(glm::vec2(0.75f));

    base->setGraph(edited);
    ASSERT_TRUE(base.get()->compileGraph());
    EXPECT_EQ(instance.getParameter<glm::vec2>("rough"), glm::vec2(0.75f));
}

TEST_F(BaseMaterialGraphEdit, KeepsDrawingWithTheLastCompiledGraphWhenTheNewOneFailsToCompile)
{
    Rapture::Ref<Rapture::AMaterial> base = createBase("SetGraphBroken", makeRoughnessGraph());
    ASSERT_TRUE(static_cast<bool>(base));
    Rapture::MaterialInstance instance(base, "Instance");
    instance.setParameter<float>("rough", 0.25f);

    Rapture::MaterialGraph broken = makeRoughnessGraph();
    broken.outputNodeId = 999;

    const Rapture::GraphId graphId = base->getGraphId();
    base->setGraph(broken);
    EXPECT_FALSE(base.get()->compileGraph());
    EXPECT_FALSE(base->isGraphCompiled());
    EXPECT_EQ(base->getGraph().outputNodeId, 999u);
    EXPECT_EQ(base->getGraphId(), graphId);
    EXPECT_EQ(instance.getData().graphId, graphId);
    EXPECT_FLOAT_EQ(instance.getParameter<float>("rough"), 0.25f);
}

TEST_F(BaseMaterialGraphEdit, StaysCompiledWhenTheSameGraphIsSetAgain)
{
    Rapture::Ref<Rapture::AMaterial> base = createBase("SetGraphSame", makeRoughnessGraph());
    ASSERT_TRUE(static_cast<bool>(base));

    base->setGraph(base->getGraph());
    EXPECT_TRUE(base->isGraphCompiled());
}

TEST_F(BaseMaterialGraphEdit, LoadsAGraphThatDoesNotCompileAndCompilesItOnceFixed)
{
    Rapture::MaterialGraph broken = makeRoughnessGraph();
    broken.outputNodeId = Rapture::INVALID_GRAPH_NODE_ID;
    const Rapture::BaseMaterial authored("SavedBroken", Rapture::INVALID_GRAPH_ID, broken);

    std::unique_ptr<Rapture::BaseMaterial> loaded = Rapture::BaseMaterial::deserialize(authored.serialize());
    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(loaded->getGraphId(), Rapture::INVALID_GRAPH_ID);
    EXPECT_FALSE(loaded->isGraphCompiled());
    EXPECT_EQ(loaded->getGraph().nodes.size(), broken.nodes.size());

    loaded->setGraph(makeRoughnessGraph());
    EXPECT_FALSE(Rapture::GraphDiagnostic::containsError(loaded->compileGraph()));
    EXPECT_TRUE(loaded->isGraphCompiled());
    EXPECT_NE(loaded->getGraphId(), Rapture::INVALID_GRAPH_ID);
    EXPECT_NE(loaded->findParameter("rough"), nullptr);
}

TEST_F(BaseMaterialGraphEdit, ReportsABrokenGraphOnTheAssetOnceItIsLoaded)
{
    Rapture::MaterialGraph broken = makeRoughnessGraph();
    broken.nodes.push_back({.id = 5, .type = Rapture::MNT_PARAMETER_FLOAT, .parameterId = 77});
    broken.connections = {{5, 0, SINK_ID, SINK_PIN_ROUGHNESS}};
    const Rapture::BaseMaterial authored("ReportsBroken", Rapture::INVALID_GRAPH_ID, broken);

    Rapture::AMaterial asset(Rapture::BaseMaterial::deserialize(authored.serialize()));
    asset.setHandle(4242);
    const uint64_t before = Rapture::MessageLog::revision();
    asset.onLoaded();

    std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(before);
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_EQ(messages[0].level, Rapture::MESSAGE_LEVEL_ERROR);
    EXPECT_EQ(messages[0].location.name, "ReportsBroken");
    const auto *node = std::get_if<Rapture::GraphNodeLocation>(&messages[0].location.location);
    ASSERT_NE(node, nullptr);
    EXPECT_EQ(node->asset, 4242u);
    EXPECT_EQ(node->nodeId, 5u);
}

TEST_F(BaseMaterialGraphEdit, KeepsAnInstancesOverridesWhileItsBaseDoesNotCompile)
{
    Rapture::Ref<Rapture::AMaterial> compiled = createBase("OverrideSource", makeRoughnessGraph());
    ASSERT_TRUE(static_cast<bool>(compiled));

    Rapture::MaterialGraph broken = makeRoughnessGraph();
    broken.outputNodeId = Rapture::INVALID_GRAPH_NODE_ID;
    Rapture::Ref<Rapture::AMaterial> base =
        Rapture::MaterialManager::createMaterial("OverrideBroken", Rapture::INVALID_GRAPH_ID, broken,
                                                 std::filesystem::temp_directory_path() / "rapture_base_material_set_graph_test");
    ASSERT_TRUE(static_cast<bool>(base));

    // an instance file names its base first, so pointing it at the broken base stands in for the base having been saved broken
    Rapture::MaterialInstance source(compiled, "Instance");
    source.setParameter<float>("rough", 0.25f);
    std::vector<uint8_t> blob = source.serialize();
    const Rapture::AssetHandle compiledHandle = compiled.get()->handle();
    const Rapture::AssetHandle brokenHandle = base.get()->handle();
    auto handleBytes = std::search(blob.begin(), blob.end(), reinterpret_cast<const uint8_t *>(&compiledHandle),
                                   reinterpret_cast<const uint8_t *>(&compiledHandle) + sizeof(compiledHandle));
    ASSERT_NE(handleBytes, blob.end());
    std::memcpy(&*handleBytes, &brokenHandle, sizeof(brokenHandle));

    std::unique_ptr<Rapture::MaterialInstance> loaded = Rapture::MaterialInstance::deserialize(blob);
    ASSERT_NE(loaded, nullptr);
    std::unique_ptr<Rapture::MaterialInstance> savedAgain = Rapture::MaterialInstance::deserialize(loaded->serialize());
    ASSERT_NE(savedAgain, nullptr);

    base->setGraph(makeRoughnessGraph());
    ASSERT_TRUE(base.get()->compileGraph());
    EXPECT_FLOAT_EQ(loaded->getParameter<float>("rough"), 0.25f);
    EXPECT_FLOAT_EQ(savedAgain->getParameter<float>("rough"), 0.25f);
}

static void s_expectSettingsMatchGenerator(Rapture::NodeTypeId type, std::unique_ptr<Rapture::ProceduralTexture> generator)
{
    const Rapture::NodeDefinition *definition = Rapture::MaterialNodeRegistry::getNodeSet().findDefinition(type);
    ASSERT_NE(definition, nullptr);
    ASSERT_NE(generator, nullptr) << definition->name;

    using BaseType = Rapture::PushConstantMemberInfo::BaseType;
    const std::vector<Rapture::ProceduralParameter> &parameters = generator->getParameters();
    ASSERT_EQ(definition->settings.size(), parameters.size()) << definition->name;
    for (size_t i = 0; i < parameters.size(); ++i) {
        const Rapture::PinDef &setting = definition->settings[i];
        EXPECT_EQ(setting.name, parameters[i].displayName) << definition->name;
        if (setting.type == Rapture::PinType::INT) {
            EXPECT_NE(parameters[i].type, BaseType::FLOAT) << setting.name;
            EXPECT_EQ(setting.defaultValue.i, generator->getParameterInt(i)) << setting.name;
            EXPECT_EQ(setting.min->i, static_cast<int32_t>(parameters[i].minValue)) << setting.name;
            EXPECT_EQ(setting.max->i, static_cast<int32_t>(parameters[i].maxValue)) << setting.name;
        } else {
            EXPECT_EQ(parameters[i].type, BaseType::FLOAT) << setting.name;
            EXPECT_FLOAT_EQ(setting.defaultValue.f, static_cast<float>(generator->getParameterFloat(i))) << setting.name;
            EXPECT_FLOAT_EQ(setting.min->f, parameters[i].minValue) << setting.name;
            EXPECT_FLOAT_EQ(setting.max->f, parameters[i].maxValue) << setting.name;
        }
    }
}

TEST_F(BaseMaterialGraphEdit, SettingsOfEveryNoiseNodeMatchItsGenerator)
{
    using Rapture::ProceduralTexture;
    s_expectSettingsMatchGenerator(Rapture::MNT_TEXTURE_WHITE_NOISE, ProceduralTexture::createWhiteNoiseGenerator());
    s_expectSettingsMatchGenerator(Rapture::MNT_TEXTURE_PERLIN, ProceduralTexture::createPerlinNoiseGenerator());
    s_expectSettingsMatchGenerator(Rapture::MNT_TEXTURE_SIMPLEX, ProceduralTexture::createSimplexNoiseGenerator());
    s_expectSettingsMatchGenerator(Rapture::MNT_TEXTURE_RIDGED, ProceduralTexture::createRidgedNoiseGenerator());
}

TEST_F(BaseMaterialGraphEdit, GeneratesTheTextureOfANoiseNodeAfterLoading)
{
    Rapture::MaterialGraph graph = makeRoughnessGraph();
    graph.nodes.push_back({.id = 2, .type = Rapture::MNT_TEXTURE_PERLIN, .settingValues = {Rapture::PinValue(6)}});
    graph.connections.push_back({2, 0, SINK_ID, SINK_PIN_ALBEDO});
    const Rapture::BaseMaterial authored("SavedNoise", Rapture::INVALID_GRAPH_ID, graph);

    std::unique_ptr<Rapture::BaseMaterial> loaded = Rapture::BaseMaterial::deserialize(authored.serialize());
    ASSERT_NE(loaded, nullptr);
    EXPECT_FALSE(Rapture::GraphDiagnostic::containsError(loaded->compileGraph()));
    ASSERT_NE(loaded->getGraphId(), Rapture::INVALID_GRAPH_ID);

    const std::vector<Rapture::GraphTextureSlot> slots =
        Rapture::MaterialManager::getSurfaceGraphManager().getTextureSlots(loaded->getGraphId());
    ASSERT_EQ(slots.size(), 1u);
    Rapture::Ref<Rapture::ATexture> texture = Rapture::AssetManager::getAsset<Rapture::ATexture>(slots[0].texture);
    ASSERT_TRUE(static_cast<bool>(texture));
    EXPECT_TRUE(texture->isReady());
}
