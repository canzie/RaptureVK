#include "windowless_application_environment.h"

#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/MaterialInstance.h>
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>

#include <cstdint>
#include <filesystem>
#include <string>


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
        Rapture::GraphId graphId = Rapture::MaterialManager::getSurfaceGraphManager().registerGraph(graph);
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
    ASSERT_TRUE(base->setGraph(edited));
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

    ASSERT_TRUE(base->setGraph(edited));
    EXPECT_EQ(instance.getParameter<glm::vec2>("rough"), glm::vec2(0.75f));
}

TEST_F(BaseMaterialGraphEdit, KeepsThePreviousGraphWhenTheNewOneFailsToCompile)
{
    Rapture::Ref<Rapture::AMaterial> base = createBase("SetGraphBroken", makeRoughnessGraph());
    ASSERT_TRUE(static_cast<bool>(base));
    Rapture::MaterialInstance instance(base, "Instance");
    instance.setParameter<float>("rough", 0.25f);

    Rapture::MaterialGraph broken = makeRoughnessGraph();
    broken.outputNodeId = 999;

    EXPECT_FALSE(base->setGraph(broken));
    EXPECT_EQ(base->getGraph().outputNodeId, SINK_ID);
    EXPECT_FLOAT_EQ(instance.getParameter<float>("rough"), 0.25f);
}
