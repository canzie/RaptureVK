#ifndef RAPTURE__TERRAIN_H
#define RAPTURE__TERRAIN_H

#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/assets/materials/AMaterialInstance.h>
#include <rapture/assets/materials/graph/MaterialGraphTypes.h>
#include <rapture/core/utils/Ref.h>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

namespace Rapture {

class TerrainLodTree;
class TerrainGpuResources;

/**
 * @brief How a terrain's height samples are laid out over the ground
 *
 * The terrain is a grid of square tiles. A tile is tileQuads quads on a side and holds tileQuads + 1
 * samples on a side, so neighbouring tiles share their border samples.
 */
struct TerrainLayout {
    uint32_t tileCountX;
    uint32_t tileCountZ;
    uint32_t tileQuads;
    float sampleSpacing;

    uint32_t getSamplesPerTileSide() const { return tileQuads + 1; }
    uint32_t getQuadCountX() const { return tileCountX * tileQuads; }
    uint32_t getQuadCountZ() const { return tileCountZ * tileQuads; }
    uint32_t getSampleCountX() const { return getQuadCountX() + 1; }
    uint32_t getSampleCountZ() const { return getQuadCountZ() + 1; }
    glm::vec2 getExtent() const
    {
        return glm::vec2(static_cast<float>(getQuadCountX()), static_cast<float>(getQuadCountZ())) * sampleSpacing;
    }

    bool operator==(const TerrainLayout &other) const = default;
};

/**
 * @brief How many surface layers a terrain can have, every layer id is below it
 */
constexpr uint32_t TERRAIN_MAX_SURFACE_LAYERS = 256;

/**
 * @brief How many surface layers one control texel blends
 */
constexpr uint32_t TERRAIN_CONTROL_TEXEL_LAYERS = 4;

/**
 * @brief The surface layers covering one height sample and how much of it each covers
 */
struct TerrainControlTexel {
    std::array<uint8_t, TERRAIN_CONTROL_TEXEL_LAYERS> layerIds{};
    std::array<uint8_t, TERRAIN_CONTROL_TEXEL_LAYERS> weights{}; ///< sum to 255, strongest first

    bool operator==(const TerrainControlTexel &other) const = default;
};

/**
 * @brief One tile's height samples, quantised over the tile's own height range, and its control texel per sample
 */
struct TerrainTile {
    std::vector<uint16_t> heights;            ///< row major, samples per tile side squared
    std::vector<TerrainControlTexel> control; ///< row major like heights, empty is covered by layer 0
    float minHeight;
    float maxHeight;
};

/**
 * @brief One surface type a terrain is painted with
 */
struct TerrainSurfaceLayer {
    AssetHandle materialHandle = INVALID_ASSET_HANDLE;
    Ref<AMaterialInstance> material;
};

/**
 * @brief A heightmap image read into normalised heights
 */
struct TerrainHeightmap {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<float> samples; ///< row major, each in [0, 1]
};

/**
 * @brief A heightfield terrain, its height samples and the surface layers painted over it
 *
 * Heights are relative to the terrain's own origin, the ground spans from the origin along +X and +Z.
 */
class Terrain {
  public:
    /**
     * @brief Builds a terrain from tiles that are already quantised
     * @param layout How the tiles are laid out, tile count must match it
     * @param tiles The tiles, row major over the tile grid
     * @param surfaceLayers The material instance of every surface layer, the control texels' layer ids index it
     */
    Terrain(const TerrainLayout &layout, std::vector<TerrainTile> tiles, std::vector<AssetHandle> surfaceLayers);
    ~Terrain();

    Terrain(const Terrain &) = delete;
    Terrain &operator=(const Terrain &) = delete;

    /**
     * @brief Builds a terrain at one height everywhere
     * @param layout How the terrain is laid out
     * @param height The height of every sample
     * @param material The material instance of the one surface layer covering the terrain
     * @return The terrain
     */
    static std::unique_ptr<Terrain> createFlat(const TerrainLayout &layout, float height, AssetHandle material);

    /**
     * @brief Builds a terrain from a heightmap, mapping its first texel to the terrain origin
     *
     * The tile grid is sized to cover the whole heightmap, and samples past its last row or column
     * repeat the edge.
     *
     * @param heightmap The heightmap to sample
     * @param tileQuads Quads per tile side
     * @param sampleSpacing Distance between neighbouring samples
     * @param minHeight Height a heightmap value of zero maps to
     * @param maxHeight Height a heightmap value of one maps to
     * @param material The material instance of the one surface layer covering the terrain
     * @return The terrain, or nullptr if the heightmap is empty
     */
    static std::unique_ptr<Terrain> createFromHeightmap(const TerrainHeightmap &heightmap, uint32_t tileQuads, float sampleSpacing,
                                                        float minHeight, float maxHeight, AssetHandle material);

    /**
     * @brief Reads a heightmap image, keeping 16 bit precision where the file has it
     * @param path The image file
     * @return The heightmap, empty if the file could not be read
     */
    static TerrainHeightmap loadHeightmap(const std::filesystem::path &path);

    const TerrainLayout &getLayout() const { return m_layout; }
    std::span<const TerrainTile> getTiles() const { return m_tiles; }

    /**
     * @brief The height of one sample of the whole terrain
     * @param x Sample column, clamped to the terrain
     * @param z Sample row, clamped to the terrain
     * @return The height, relative to the terrain origin
     */
    float getHeightAtSample(uint32_t x, uint32_t z) const;

    float getMinHeight() const { return m_minHeight; }
    float getMaxHeight() const { return m_maxHeight; }

    std::span<const TerrainSurfaceLayer> getSurfaceLayers() const { return m_surfaceLayers; }
    GraphSetId getMaterialGraphSetId() const { return m_materialGraphSetId; }

    /**
     * @brief Replaces the surface layers, the control texels keep their layer ids
     * @param surfaceLayers The material instance of every layer, at most TERRAIN_MAX_SURFACE_LAYERS, a handle that is not a
     * material instance becomes the default material
     */
    void setSurfaceLayers(std::vector<AssetHandle> surfaceLayers);

    /**
     * @brief The control texel of one sample of the whole terrain
     * @param x Sample column, clamped to the terrain
     * @param z Sample row, clamped to the terrain
     * @return The control texel
     */
    TerrainControlTexel getControlTexelAtSample(uint32_t x, uint32_t z) const;

    /**
     * @brief Changes the control texel of one sample, shown once uploadControlChanges runs
     * @param x Sample column, clamped to the terrain
     * @param z Sample row, clamped to the terrain
     * @param texel The new control texel
     */
    void setControlTexelAtSample(uint32_t x, uint32_t z, const TerrainControlTexel &texel);

    /**
     * @brief Uploads every tile whose control texels changed since the last upload
     */
    void uploadControlChanges();

    /**
     * @brief Reduces per layer weights to a control texel, keeping the strongest layers
     * @param layerWeights The weight of every surface layer at one sample, indexed by layer id
     * @return The control texel, covered by layer 0 when every weight is zero
     */
    static TerrainControlTexel cookControlTexel(std::span<const float> layerWeights);

    const TerrainLodTree &getLodTree() const { return *m_lodTree; }
    TerrainGpuResources &getGpuResources() { return *m_gpuResources; }

    /**
     * @brief Serializes the terrain into a self contained blob
     * @return The serialized bytes
     */
    std::vector<uint8_t> serialize() const;

    /**
     * @brief Builds a terrain from a blob produced by serialize
     * @param blob The serialized bytes
     * @return The terrain, or nullptr if the blob is not a readable terrain
     */
    static std::unique_ptr<Terrain> deserialize(std::span<const uint8_t> blob);

  private:
    TerrainLayout m_layout;
    std::vector<TerrainTile> m_tiles;
    float m_minHeight = 0.0f;
    float m_maxHeight = 0.0f;

    std::vector<TerrainSurfaceLayer> m_surfaceLayers;
    GraphSetId m_materialGraphSetId = INVALID_GRAPH_SET_ID;
    std::vector<bool> m_controlChangedOfTile;

    std::unique_ptr<TerrainLodTree> m_lodTree;
    std::unique_ptr<TerrainGpuResources> m_gpuResources;
};

} // namespace Rapture

#endif // RAPTURE__TERRAIN_H
