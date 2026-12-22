#include <rapture/assets/materials/graph/MaterialGraph.h>
#include <rapture/assets/materials/graph/MaterialNodeRegistry.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

using Rapture::MaterialGraph;
using Rapture::PinType;
using Rapture::PinValue;

class MaterialGraphSerializationTest : public ::testing::Test {
  protected:
    void SetUp() override { Rapture::MaterialNodeRegistry::registerBuiltins(); }

    // a graph as it may be drawn: a cycle, a node wired to nothing and no output node
    static MaterialGraph makeUnfinishedGraph()
    {
        MaterialGraph graph;
        graph.name = "Unfinished";
        graph.nodes.push_back({.id = 3, .type = Rapture::MNT_ADD_FLOAT, .inputValues = {std::nullopt, PinValue(0.75f)}});
        graph.nodes.push_back({.id = 9, .type = Rapture::MNT_ADD_FLOAT});
        graph.nodes.push_back({.id = 4,
                               .type = Rapture::MNT_TEXTURE_PERLIN,
                               .settingValues = {PinValue(7), std::nullopt, std::nullopt, PinValue(12.5f)}});
        graph.nodes.push_back({.id = 20, .type = Rapture::MNT_PARAMETER_VEC3, .parameterId = 2});
        graph.connections = {{3, 0, 9, 0}, {9, 0, 3, 0}};
        graph.parameters.push_back({.id = 2,
                                    .name = "tint",
                                    .type = PinType::VEC3,
                                    .defaultValue = PinValue(glm::vec3(0.1f, 0.2f, 0.3f)),
                                    .locked = true,
                                    .max = PinValue(glm::vec3(1.0f))});
        return graph;
    }
};

TEST_F(MaterialGraphSerializationTest, KeepsAnUnfinishedGraphAsItWasDrawn)
{
    const MaterialGraph graph = makeUnfinishedGraph();
    std::optional<MaterialGraph> loaded = MaterialGraph::deserialize(graph.serialize());
    ASSERT_TRUE(loaded.has_value());

    EXPECT_EQ(loaded->name, graph.name);
    EXPECT_EQ(loaded->domain, graph.domain);
    EXPECT_EQ(loaded->outputNodeId, Rapture::INVALID_GRAPH_NODE_ID);
    ASSERT_EQ(loaded->nodes.size(), graph.nodes.size());
    for (size_t i = 0; i < graph.nodes.size(); ++i) {
        EXPECT_EQ(loaded->nodes[i].id, graph.nodes[i].id);
        EXPECT_EQ(loaded->nodes[i].type, graph.nodes[i].type);
        EXPECT_EQ(loaded->nodes[i].parameterId, graph.nodes[i].parameterId);
    }
    ASSERT_EQ(loaded->nodes[0].inputValues.size(), 2u);
    EXPECT_FALSE(loaded->nodes[0].inputValues[0].has_value());
    EXPECT_FLOAT_EQ(loaded->nodes[0].inputValues[1]->f, 0.75f);
    ASSERT_EQ(loaded->nodes[2].settingValues.size(), 4u);
    EXPECT_EQ(loaded->nodes[2].settingValues[0]->i, 7);
    EXPECT_FALSE(loaded->nodes[2].settingValues[1].has_value());
    EXPECT_FLOAT_EQ(loaded->nodes[2].settingValues[3]->f, 12.5f);

    ASSERT_EQ(loaded->connections.size(), 2u);
    EXPECT_EQ(loaded->connections[1].srcNode, 9u);
    EXPECT_EQ(loaded->connections[1].dstNode, 3u);

    ASSERT_EQ(loaded->parameters.size(), 1u);
    EXPECT_EQ(loaded->parameters[0].name, "tint");
    EXPECT_EQ(loaded->parameters[0].type, PinType::VEC3);
    EXPECT_TRUE(loaded->parameters[0].locked);
    EXPECT_FALSE(loaded->parameters[0].min.has_value());
    ASSERT_TRUE(loaded->parameters[0].max.has_value());
}

TEST_F(MaterialGraphSerializationTest, RejectsABlobCutOffAnywhere)
{
    const std::vector<uint8_t> blob = makeUnfinishedGraph().serialize();
    for (size_t size = 0; size < blob.size(); ++size) {
        EXPECT_FALSE(MaterialGraph::deserialize(std::span<const uint8_t>(blob.data(), size)).has_value()) << size;
    }
}

TEST_F(MaterialGraphSerializationTest, RejectsMoreNodesThanAGraphMayHold)
{
    MaterialGraph graph;
    for (uint32_t id = 1; id <= Rapture::MAX_GRAPH_NODES; ++id) {
        graph.nodes.push_back({.id = id, .type = Rapture::MNT_POSITION});
    }
    EXPECT_TRUE(MaterialGraph::deserialize(graph.serialize()).has_value());

    graph.nodes.push_back({.id = Rapture::MAX_GRAPH_NODES + 1, .type = Rapture::MNT_POSITION});
    EXPECT_FALSE(MaterialGraph::deserialize(graph.serialize()).has_value());
}

TEST_F(MaterialGraphSerializationTest, RejectsCountsTheBlobCannotHold)
{
    const std::vector<uint8_t> blob = makeUnfinishedGraph().serialize();
    for (size_t offset = 0; offset + sizeof(uint32_t) <= blob.size(); ++offset) {
        std::vector<uint8_t> damaged = blob;
        const uint32_t huge = UINT32_MAX;
        std::memcpy(damaged.data() + offset, &huge, sizeof(huge));
        std::optional<MaterialGraph> loaded = MaterialGraph::deserialize(damaged);
        if (loaded.has_value()) {
            EXPECT_LE(loaded->nodes.size(), size_t(Rapture::MAX_GRAPH_NODES));
        }
    }
}

TEST_F(MaterialGraphSerializationTest, RejectsNodesSharingAnId)
{
    MaterialGraph graph;
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_POSITION});
    graph.nodes.push_back({.id = 1, .type = Rapture::MNT_NORMAL});
    EXPECT_FALSE(MaterialGraph::deserialize(graph.serialize()).has_value());
}
