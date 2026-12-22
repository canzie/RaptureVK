#include <rapture/assets/materials/graph/NodeRegistry.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <unordered_set>
#include <vector>

using Rapture::NodeDefinition;
using Rapture::NodeRegistry;
using GN = Rapture::GraphNodeType;

class NodeRegistryTest : public ::testing::Test {
  protected:
    void SetUp() override { NodeRegistry::registerBuiltins(); }
};

TEST_F(NodeRegistryTest, EveryNodeHasANameAndADescription)
{
    ASSERT_FALSE(NodeRegistry::all().empty());
    for (const NodeDefinition &def : NodeRegistry::all()) {
        EXPECT_FALSE(def.name.empty()) << Rapture::Graph_nodeTypeName(def.type);
        EXPECT_FALSE(def.description.empty()) << Rapture::Graph_nodeTypeName(def.type);
    }
}

TEST_F(NodeRegistryTest, EveryVariantOfAnOperationListsTheSameVariants)
{
    for (const NodeDefinition &def : NodeRegistry::all()) {
        if (def.variants.empty()) {
            continue;
        }
        EXPECT_EQ(std::count(def.variants.begin(), def.variants.end(), def.type), 1) << Rapture::Graph_nodeTypeName(def.type);

        std::unordered_set<std::string> labels;
        for (GN type : def.variants) {
            const NodeDefinition *variant = NodeRegistry::get(type);
            ASSERT_NE(variant, nullptr) << Rapture::Graph_nodeTypeName(type);
            EXPECT_EQ(variant->variants, def.variants) << Rapture::Graph_nodeTypeName(type);
            EXPECT_FALSE(variant->variantLabel.empty()) << Rapture::Graph_nodeTypeName(type);
            EXPECT_TRUE(labels.insert(variant->variantLabel).second) << Rapture::Graph_nodeTypeName(type);
        }
    }
}

TEST_F(NodeRegistryTest, ListsTheVariantsOfAnOperationInOrder)
{
    EXPECT_EQ(NodeRegistry::get(GN::ADD_VEC3)->variants, (std::vector<GN>{GN::ADD_FLOAT, GN::ADD_INT, GN::ADD_VEC3}));
}

TEST_F(NodeRegistryTest, HasNoVariantsForAnOperationOnOneType)
{
    EXPECT_TRUE(NodeRegistry::get(GN::POSITION)->variants.empty());
}
