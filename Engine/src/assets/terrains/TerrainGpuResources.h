#ifndef RAPTURE__TERRAIN_GPU_RESOURCES_H
#define RAPTURE__TERRAIN_GPU_RESOURCES_H

#include "assets/terrains/TerrainLodTree.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <vector>

namespace Rapture {

class StorageBuffer;
class Terrain;
class Texture;

/**
 * @brief The fixed part of the terrain info buffer shaders read a terrain through, its tiles follow it
 */
struct TerrainInfoGpuHeader {
    alignas(4) uint32_t tileCountX;
    alignas(4) uint32_t tileCountZ;
    alignas(4) uint32_t tileQuads;
    alignas(4) uint32_t levelCount;

    alignas(4) float sampleSpacing;
    alignas(4) float minHeight;
    alignas(4) float maxHeight;
    alignas(4) float padding;

    alignas(16) glm::vec4 lodMorph[TERRAIN_MAX_LOD_LEVELS]; ///< x = morph start, y = morph end, per level
};

/**
 * @brief One tile of the terrain info buffer
 */
struct TerrainTileGpuData {
    alignas(4) uint32_t heightTexture; ///< bindless index of the tile's height texture
    alignas(4) float minHeight;
    alignas(4) float heightRange;
    alignas(4) uint32_t padding;
};

static_assert(sizeof(TerrainInfoGpuHeader) % 16 == 0, "the tile array has to start on a 16 byte boundary");

/**
 * @brief A terrain's height textures and the info buffer shaders find them through
 */
class TerrainGpuResources {
  public:
    /**
     * @brief Uploads every tile of a terrain
     * @param terrain The terrain to upload
     */
    explicit TerrainGpuResources(const Terrain &terrain);
    ~TerrainGpuResources();

    TerrainGpuResources(const TerrainGpuResources &) = delete;
    TerrainGpuResources &operator=(const TerrainGpuResources &) = delete;

    /**
     * @brief The bindless index of the terrain info buffer
     * @return The index in the bindless storage buffer binding
     */
    uint32_t getInfoBufferIndex() const { return m_infoBufferIndex; }

  private:
    std::vector<std::unique_ptr<Texture>> m_heightTextures;
    std::unique_ptr<StorageBuffer> m_infoBuffer;
    uint32_t m_infoBufferIndex = UINT32_MAX;
};

} // namespace Rapture

#endif // RAPTURE__TERRAIN_GPU_RESOURCES_H
