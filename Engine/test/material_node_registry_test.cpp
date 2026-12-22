#include <rapture/assets/materials/graph/MaterialNodeRegistry.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <unordered_set>
#include <vector>

using Rapture::MaterialNodeRegistry;
using Rapture::NodeDefinition;
using Rapture::NodeTypeId;

class MaterialNodeRegistryTest : public ::testing::Test {
  protected:
    void SetUp() override { MaterialNodeRegistry::registerBuiltins(); }
};

TEST_F(MaterialNodeRegistryTest, EveryNodeHasANameAndADescription)
{
    ASSERT_FALSE(MaterialNodeRegistry::getNodeSet().getDefinitions().empty());
    for (const NodeDefinition &def : MaterialNodeRegistry::getNodeSet().getDefinitions()) {
        EXPECT_FALSE(def.name.empty()) << Rapture::MaterialNode_typeName(def.type);
        EXPECT_FALSE(def.description.empty()) << Rapture::MaterialNode_typeName(def.type);
    }
}

TEST_F(MaterialNodeRegistryTest, EveryVariantOfAnOperationListsTheSameVariants)
{
    for (const NodeDefinition &def : MaterialNodeRegistry::getNodeSet().getDefinitions()) {
        if (def.variants.empty()) {
            continue;
        }
        EXPECT_EQ(std::count(def.variants.begin(), def.variants.end(), def.type), 1) << Rapture::MaterialNode_typeName(def.type);

        std::unordered_set<std::string> labels;
        for (NodeTypeId type : def.variants) {
            const NodeDefinition *variant = MaterialNodeRegistry::getNodeSet().findDefinition(type);
            ASSERT_NE(variant, nullptr) << Rapture::MaterialNode_typeName(type);
            EXPECT_EQ(variant->variants, def.variants) << Rapture::MaterialNode_typeName(type);
            EXPECT_FALSE(variant->variantLabel.empty()) << Rapture::MaterialNode_typeName(type);
            EXPECT_TRUE(labels.insert(variant->variantLabel).second) << Rapture::MaterialNode_typeName(type);
        }
    }
}

TEST_F(MaterialNodeRegistryTest, ListsTheVariantsOfAnOperationInOrder)
{
    EXPECT_EQ(MaterialNodeRegistry::getNodeSet().findDefinition(Rapture::MNT_ADD_VEC3)->variants,
              (std::vector<NodeTypeId>{Rapture::MNT_ADD_FLOAT, Rapture::MNT_ADD_INT, Rapture::MNT_ADD_VEC3}));
}

TEST_F(MaterialNodeRegistryTest, HasNoVariantsForAnOperationOnOneType)
{
    EXPECT_TRUE(MaterialNodeRegistry::getNodeSet().findDefinition(Rapture::MNT_POSITION)->variants.empty());
}
