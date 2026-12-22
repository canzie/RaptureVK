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

static std::unique_ptr<Texture> s_createTileControlTexture(std::span<const uint8_t> bytes, uint32_t samplesPerSide)
{
    TextureSpecification spec;
    spec.format = TextureFormat::RGBA8;
    spec.wrap = TextureWrap::ClampToEdge;
    spec.filter = TextureFilter::Nearest;
    spec.srgb = false;
    spec.width = samplesPerSide;
    spec.height = samplesPerSide;
    spec.mipLevels = 1;
    return std::make_unique<Texture>(spec, bytes);
}

// The layer ids and the weights of every texel, each as RGBA8, which is what keeps the ids exact
static void s_splitControlTexels(const TerrainTile &tile, std::vector<uint8_t> &layerBytes, std::vector<uint8_t> &weightBytes)
{
    layerBytes.resize(tile.control.size() * TERRAIN_CONTROL_TEXEL_LAYERS);
    weightBytes.resize(tile.control.size() * TERRAIN_CONTROL_TEXEL_LAYERS);
    for (size_t i = 0; i < tile.control.size(); i++) {
        std::memcpy(layerBytes.data() + i * TERRAIN_CONTROL_TEXEL_LAYERS, tile.control[i].layerIds.data(), TERRAIN_CONTROL_TEXEL_LAYERS);
        std::memcpy(weightBytes.data() + i * TERRAIN_CONTROL_TEXEL_LAYERS, tile.control[i].weights.data(), TERRAIN_CONTROL_TEXEL_LAYERS);
    }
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
    m_controlLayerTextures.reserve(tiles.size());
    m_controlWeightTextures.reserve(tiles.size());

    std::vector<uint8_t> layerBytes;
    std::vector<uint8_t> weightBytes;
    for (const TerrainTile &tile : tiles) {
        std::unique_ptr<Texture> &heightTexture =
            m_heightTextures.emplace_back(s_createTileHeightTexture(tile, layout.getSamplesPerTileSide()));

        s_splitControlTexels(tile, layerBytes, weightBytes);
        std::unique_ptr<Texture> &layerTexture =
            m_controlLayerTextures.emplace_back(s_createTileControlTexture(layerBytes, layout.getSamplesPerTileSide()));
        std::unique_ptr<Texture> &weightTexture =
            m_controlWeightTextures.emplace_back(s_createTileControlTexture(weightBytes, layout.getSamplesPerTileSide()));

        tileData.push_back(TerrainTileGpuData{
            .heightTexture = heightTexture->getBindlessIndex(),
            .minHeight = tile.minHeight,
            .heightRange = tile.maxHeight - tile.minHeight,
            .controlLayerTexture = layerTexture->getBindlessIndex(),
            .controlWeightTexture = weightTexture->getBindlessIndex(),
            .padding = {},
        });
    }

    VmaAllocator allocator = Application::getInstance().getVulkanContext().getVmaAllocator();
    m_surfaceLayerBuffer =
        std::make_unique<StorageBuffer>(TERRAIN_MAX_SURFACE_LAYERS * sizeof(TerrainSurfaceLayerGpuData), BufferUsage::DYNAMIC, allocator);
    uploadSurfaceLayers(terrain);

    TerrainInfoGpuHeader header = s_buildInfoHeader(terrain);
    header.surfaceLayerBuffer = m_surfaceLayerBuffer->getBindlessIndex();

    std::vector<uint8_t> infoBytes(sizeof(TerrainInfoGpuHeader) + tileData.size() * sizeof(TerrainTileGpuData));
    std::memcpy(infoBytes.data(), &header, sizeof(TerrainInfoGpuHeader));
    std::memcpy(infoBytes.data() + sizeof(TerrainInfoGpuHeader), tileData.data(), tileData.size() * sizeof(TerrainTileGpuData));

    m_infoBuffer = std::make_unique<StorageBuffer>(infoBytes.size(), BufferUsage::STATIC, allocator);
    m_infoBuffer->addDataGPU(infoBytes.data(), infoBytes.size(), 0);
    m_infoBufferIndex = m_infoBuffer->getBindlessIndex();
}

TerrainGpuResources::~TerrainGpuResources() = default;

void TerrainGpuResources::uploadSurfaceLayers(const Terrain &terrain)
{
    std::span<const TerrainSurfaceLayer> layers = terrain.getSurfaceLayers();
    std::vector<TerrainSurfaceLayerGpuData> layerData(layers.size());
    for (size_t i = 0; i < layers.size(); i++) {
        if (layers[i].material) {
            layerData[i].graphId = layers[i].material->getData().graphId;
            layerData[i].materialIndex = layers[i].material->getBindlessIndex();
        }
    }
    if (!layerData.empty()) {
        m_surfaceLayerBuffer->addData(layerData.data(), layerData.size() * sizeof(TerrainSurfaceLayerGpuData), 0);
    }
}

void TerrainGpuResources::uploadControlTile(const Terrain &terrain, uint32_t tileIndex)
{
    std::vector<uint8_t> layerBytes;
    std::vector<uint8_t> weightBytes;
    s_splitControlTexels(terrain.getTiles()[tileIndex], layerBytes, weightBytes);
    m_controlLayerTextures[tileIndex]->uploadData(layerBytes);
    m_controlWeightTextures[tileIndex]->uploadData(weightBytes);
}

} // namespace Rapture
