#include <rapture/assets/terrains/Terrain.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

using Rapture::Terrain;
using Rapture::TerrainControlTexel;

static uint32_t s_weightSum(const TerrainControlTexel &texel)
{
    uint32_t sum = 0;
    for (uint8_t weight : texel.weights) {
        sum += weight;
    }
    return sum;
}

TEST(TerrainControlTexel, CoversWithLayerZeroWhenEveryWeightIsZero)
{
    std::vector<float> weights(5, 0.0f);
    TerrainControlTexel texel = Terrain::cookControlTexel(weights);
    EXPECT_EQ(texel.layerIds[0], 0);
    EXPECT_EQ(texel.weights[0], 255);
    EXPECT_EQ(s_weightSum(texel), 255u);
}

TEST(TerrainControlTexel, KeepsTheStrongestFourStrongestFirst)
{
    std::vector<float> weights{0.05f, 0.3f, 0.0f, 0.1f, 0.4f, 0.02f, 0.13f};
    TerrainControlTexel texel = Terrain::cookControlTexel(weights);

    EXPECT_EQ(texel.layerIds[0], 4);
    EXPECT_EQ(texel.layerIds[1], 1);
    EXPECT_EQ(texel.layerIds[2], 6);
    EXPECT_EQ(texel.layerIds[3], 3);
    EXPECT_GE(texel.weights[0], texel.weights[1]);
    EXPECT_GE(texel.weights[1], texel.weights[2]);
    EXPECT_GE(texel.weights[2], texel.weights[3]);
    EXPECT_EQ(s_weightSum(texel), 255u);
}

TEST(TerrainControlTexel, RenormalisesTheKeptLayersToSumTo255)
{
    std::vector<float> weights{1.0f, 1.0f, 1.0f};
    TerrainControlTexel texel = Terrain::cookControlTexel(weights);

    EXPECT_EQ(s_weightSum(texel), 255u);
    EXPECT_EQ(texel.weights[3], 0);
    EXPECT_EQ(texel.layerIds[0], 0);
    EXPECT_EQ(texel.layerIds[1], 1);
    EXPECT_EQ(texel.layerIds[2], 2);
}

TEST(TerrainControlTexel, IgnoresLayersPastTheLayerLimit)
{
    std::vector<float> weights(Rapture::TERRAIN_MAX_SURFACE_LAYERS + 4, 0.0f);
    weights[3] = 0.5f;
    weights[Rapture::TERRAIN_MAX_SURFACE_LAYERS + 1] = 1.0f;
    TerrainControlTexel texel = Terrain::cookControlTexel(weights);

    EXPECT_EQ(texel.layerIds[0], 3);
    EXPECT_EQ(texel.weights[0], 255);
}
