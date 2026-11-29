#ifndef RAPTURE__TERRAIN_H
#define RAPTURE__TERRAIN_H

#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/assets/materials/AMaterialInstance.h>
#include <rapture/core/utils/Ref.h>

#include <glm/glm.hpp>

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
 * @brief One tile's height samples, quantised over the tile's own height range
 */
struct TerrainTile {
    std::vector<uint16_t> heights; ///< row major, samples per tile side squared
    float minHeight;
    float maxHeight;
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
 * @brief A heightfield terrain, its height samples and the material it is shaded with
 *
 * Heights are relative to the terrain's own origin, the ground spans from the origin along +X and +Z.
 */
class Terrain {
  public:
    /**
     * @brief Builds a terrain from tiles that are already quantised
     * @param layout How the tiles are laid out, tile count must match it
     * @param tiles The tiles, row major over the tile grid
     * @param material The material instance the terrain is shaded with
     */
    Terrain(const TerrainLayout &layout, std::vector<TerrainTile> tiles, AssetHandle material);
    ~Terrain();

    Terrain(const Terrain &) = delete;
    Terrain &operator=(const Terrain &) = delete;

    /**
     * @brief Builds a terrain at one height everywhere
     * @param layout How the terrain is laid out
     * @param height The height of every sample
     * @param material The material instance the terrain is shaded with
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
     * @param material The material instance the terrain is shaded with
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

    AssetHandle getMaterialHandle() const { return m_materialHandle; }
    const Ref<AMaterialInstance> &getMaterial() const { return m_material; }

    /**
     * @brief Changes the material instance the terrain is shaded with
     * @param material The material instance asset
     */
    void setMaterial(AssetHandle material);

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

    AssetHandle m_materialHandle = INVALID_ASSET_HANDLE;
    Ref<AMaterialInstance> m_material;

    std::unique_ptr<TerrainLodTree> m_lodTree;
    std::unique_ptr<TerrainGpuResources> m_gpuResources;
};

} // namespace Rapture

#endif // RAPTURE__TERRAIN_H
