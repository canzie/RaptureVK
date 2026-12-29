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
        EXPECT_FALSE(def.name.empty()) << def.typeName;
        EXPECT_FALSE(def.description.empty()) << def.typeName;
    }
}

TEST_F(MaterialNodeRegistryTest, EveryVariantOfAnOperationListsTheSameVariants)
{
    for (const NodeDefinition &def : MaterialNodeRegistry::getNodeSet().getDefinitions()) {
        if (def.variants.empty()) {
            continue;
        }
        EXPECT_EQ(std::count(def.variants.begin(), def.variants.end(), def.type), 1) << def.typeName;

        std::unordered_set<std::string> labels;
        for (NodeTypeId type : def.variants) {
            const NodeDefinition *variant = MaterialNodeRegistry::getNodeSet().findDefinition(type);
            ASSERT_NE(variant, nullptr) << def.typeName;
            EXPECT_EQ(variant->variants, def.variants) << variant->typeName;
            EXPECT_FALSE(variant->variantLabel.empty()) << variant->typeName;
            EXPECT_TRUE(labels.insert(variant->variantLabel).second) << variant->typeName;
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
