#include "assets/terrains/TerrainGpuResources.h"

#include <rapture/app/Application.h>
#include <rapture/assets/terrains/Terrain.h>
#include <rapture/gpu/buffers/StorageBuffer.h>
#include <rapture/gpu/textures/Texture.h>

#include <cstring>

namespace Rapture {

static std::unique_ptr<Texture> s_createTileHeightTexture(const TerrainTile &tile, uint32_t samplesPerSide)
{
    TextureSpecification spec;
    spec.format = TextureFormat::R16;
    spec.wrap = TextureWrap::ClampToEdge;
    spec.filter = TextureFilter::Linear;
    spec.srgb = false;
    spec.width = samplesPerSide;
    spec.height = samplesPerSide;
    spec.mipLevels = 1;

    std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t *>(tile.heights.data()), tile.heights.size() * sizeof(uint16_t));
    return std::make_unique<Texture>(spec, bytes);
}

static TerrainInfoGpuHeader s_buildInfoHeader(const Terrain &terrain)
{
    const TerrainLayout &layout = terrain.getLayout();
    const TerrainLodTree &lodTree = terrain.getLodTree();

    TerrainInfoGpuHeader header{};
    header.tileCountX = layout.tileCountX;
    header.tileCountZ = layout.tileCountZ;
    header.tileQuads = layout.tileQuads;
    header.levelCount = lodTree.getLevelCount();
    header.sampleSpacing = layout.sampleSpacing;
    header.minHeight = terrain.getMinHeight();
    header.maxHeight = terrain.getMaxHeight();

    for (uint32_t level = 0; level < lodTree.getLevelCount(); level++) {
        header.lodMorph[level] = glm::vec4(lodTree.getMorphStart(level), lodTree.getLodRange(level), 0.0f, 0.0f);
    }
    return header;
}

TerrainGpuResources::TerrainGpuResources(const Terrain &terrain)
{
    const TerrainLayout &layout = terrain.getLayout();
    std::span<const TerrainTile> tiles = terrain.getTiles();

    std::vector<TerrainTileGpuData> tileData;
    tileData.reserve(tiles.size());
    m_heightTextures.reserve(tiles.size());

    for (const TerrainTile &tile : tiles) {
        std::unique_ptr<Texture> &texture = m_heightTextures.emplace_back(s_createTileHeightTexture(tile, layout.getSamplesPerTileSide()));
        tileData.push_back(TerrainTileGpuData{
            .heightTexture = texture->getBindlessIndex(),
            .minHeight = tile.minHeight,
            .heightRange = tile.maxHeight - tile.minHeight,
            .padding = 0,
        });
    }

    TerrainInfoGpuHeader header = s_buildInfoHeader(terrain);

    std::vector<uint8_t> infoBytes(sizeof(TerrainInfoGpuHeader) + tileData.size() * sizeof(TerrainTileGpuData));
    std::memcpy(infoBytes.data(), &header, sizeof(TerrainInfoGpuHeader));
    std::memcpy(infoBytes.data() + sizeof(TerrainInfoGpuHeader), tileData.data(), tileData.size() * sizeof(TerrainTileGpuData));

    VmaAllocator allocator = Application::getInstance().getVulkanContext().getVmaAllocator();
    m_infoBuffer = std::make_unique<StorageBuffer>(infoBytes.size(), BufferUsage::STATIC, allocator);
    m_infoBuffer->addDataGPU(infoBytes.data(), infoBytes.size(), 0);
    m_infoBufferIndex = m_infoBuffer->getBindlessIndex();
}

TerrainGpuResources::~TerrainGpuResources() = default;

} // namespace Rapture
