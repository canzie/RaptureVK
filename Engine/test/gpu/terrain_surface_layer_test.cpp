#include "windowless_application_environment.h"

#include <rapture/assets/asset_manager/ReservedAssets.h>
#include <rapture/assets/terrains/Terrain.h>

#include <cstdint>
#include <memory>
#include <vector>

using Rapture::Terrain;
using Rapture::TerrainControlTexel;
using Rapture::TerrainLayout;

class TerrainSurfaceLayer : public WindowlessGpuTest {
  protected:
    static constexpr TerrainLayout LAYOUT{.tileCountX = 2, .tileCountZ = 2, .tileQuads = 8, .sampleSpacing = 1.0f};

    static TerrainControlTexel makeTexel(uint8_t strongest, uint8_t second)
    {
        TerrainControlTexel texel;
        texel.layerIds = {strongest, second, 0, 0};
        texel.weights = {200, 55, 0, 0};
        return texel;
    }
};

TEST_F(TerrainSurfaceLayer, StartsCoveredByItsOneLayer)
{
    std::unique_ptr<Terrain> terrain = Terrain::createFlat(LAYOUT, 0.0f, Rapture::RE_DEFAULT_MATERIAL_INSTANCE);
    ASSERT_EQ(terrain->getSurfaceLayers().size(), 1u);
    EXPECT_TRUE(static_cast<bool>(terrain->getSurfaceLayers()[0].material));

    TerrainControlTexel texel = terrain->getControlTexelAtSample(5, 11);
    EXPECT_EQ(texel.layerIds[0], 0);
    EXPECT_EQ(texel.weights[0], 255);
}

TEST_F(TerrainSurfaceLayer, ASampleOnATileCornerIsWrittenToEveryTileHoldingIt)
{
    std::unique_ptr<Terrain> terrain = Terrain::createFlat(LAYOUT, 0.0f, Rapture::RE_DEFAULT_MATERIAL_INSTANCE);
    terrain->setControlTexelAtSample(8, 8, makeTexel(1, 0));
    terrain->uploadControlChanges();

    const uint32_t samplesPerSide = LAYOUT.getSamplesPerTileSide();
    std::span<const Rapture::TerrainTile> tiles = terrain->getTiles();
    EXPECT_EQ(tiles[0].control[8 * samplesPerSide + 8], makeTexel(1, 0));
    EXPECT_EQ(tiles[1].control[8 * samplesPerSide + 0], makeTexel(1, 0));
    EXPECT_EQ(tiles[2].control[0 * samplesPerSide + 8], makeTexel(1, 0));
    EXPECT_EQ(tiles[3].control[0], makeTexel(1, 0));
}

TEST_F(TerrainSurfaceLayer, LayersAndControlTexelsSurviveSerialization)
{
    std::unique_ptr<Terrain> terrain = Terrain::createFlat(LAYOUT, 2.0f, Rapture::RE_DEFAULT_MATERIAL_INSTANCE);
    terrain->setSurfaceLayers({Rapture::RE_DEFAULT_MATERIAL_INSTANCE, Rapture::RE_GRID_MATERIAL_INSTANCE});
    terrain->setControlTexelAtSample(3, 12, makeTexel(1, 0));

    std::vector<uint8_t> blob = terrain->serialize();
    std::unique_ptr<Terrain> restored = Terrain::deserialize(blob);
    ASSERT_NE(restored, nullptr);

    ASSERT_EQ(restored->getSurfaceLayers().size(), 2u);
    EXPECT_EQ(restored->getSurfaceLayers()[0].materialHandle, Rapture::RE_DEFAULT_MATERIAL_INSTANCE);
    EXPECT_EQ(restored->getSurfaceLayers()[1].materialHandle, Rapture::RE_GRID_MATERIAL_INSTANCE);
    EXPECT_EQ(restored->getControlTexelAtSample(3, 12), makeTexel(1, 0));
    EXPECT_EQ(restored->getControlTexelAtSample(4, 12), terrain->getControlTexelAtSample(4, 12));
}
