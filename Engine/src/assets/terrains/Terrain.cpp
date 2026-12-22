#include <rapture/assets/terrains/Terrain.h>

#include "assets/terrains/TerrainGpuResources.h"
#include "assets/terrains/TerrainLodTree.h"
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/asset_manager/ReservedAssets.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/rp_assert.h>

#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace Rapture {

static constexpr uint32_t TERRAIN_ASSET_MAGIC = Asset_fourCC("TERR");

static constexpr uint16_t TERRAIN_ASSET_VERSION_MAJOR = 2;
static constexpr uint16_t TERRAIN_ASSET_VERSION_MINOR = 0;
static constexpr uint32_t TERRAIN_ASSET_VERSION = (static_cast<uint32_t>(TERRAIN_ASSET_VERSION_MAJOR) << 16) | TERRAIN_ASSET_VERSION_MINOR;

static constexpr float QUANTISED_HEIGHT_MAX = 65535.0f;

struct TerrainBlobHeader {
    uint32_t magic = TERRAIN_ASSET_MAGIC;
    uint32_t version = TERRAIN_ASSET_VERSION;
    uint32_t tileCountX = 0;
    uint32_t tileCountZ = 0;
    uint32_t tileQuads = 0;
    float sampleSpacing = 0.0f;
    uint32_t surfaceLayerCount = 0;
    uint32_t surfaceLayerOffset = 0; // surfaceLayerCount material instance handles
    uint32_t tileDirectoryOffset = 0;
    uint32_t reserved[5] = {}; // pad to 56 bytes, consume for backward-compatible additions
};

static_assert(sizeof(TerrainBlobHeader) == 56, "terrain asset blob header is a fixed 56-byte directory");

/**
 * @brief Where one tile sits in the blob, so a tile can be read without the others
 */
struct TerrainBlobTileEntry {
    float minHeight = 0.0f;
    float maxHeight = 0.0f;
    uint64_t heightsOffset = 0;
    uint64_t controlOffset = 0;
};

static_assert(sizeof(TerrainBlobTileEntry) == 24, "terrain tile directory entries are 24 bytes");
static_assert(sizeof(TerrainControlTexel) == 2 * TERRAIN_CONTROL_TEXEL_LAYERS, "a control texel is stored as its raw bytes");

static TerrainTile s_quantiseTile(const std::vector<float> &heights)
{
    TerrainTile tile;
    tile.minHeight = *std::min_element(heights.begin(), heights.end());
    tile.maxHeight = *std::max_element(heights.begin(), heights.end());

    float range = tile.maxHeight - tile.minHeight;
    float scale = range > 0.0f ? QUANTISED_HEIGHT_MAX / range : 0.0f;

    tile.heights.resize(heights.size());
    for (size_t i = 0; i < heights.size(); i++) {
        float quantised = std::round((heights[i] - tile.minHeight) * scale);
        tile.heights[i] = static_cast<uint16_t>(std::clamp(quantised, 0.0f, QUANTISED_HEIGHT_MAX));
    }
    return tile;
}

static float s_dequantiseHeight(const TerrainTile &tile, uint16_t quantised)
{
    return tile.minHeight + (tile.maxHeight - tile.minHeight) * (static_cast<float>(quantised) / QUANTISED_HEIGHT_MAX);
}

/**
 * @brief Cuts a function of whole-terrain sample coordinates into quantised tiles
 */
template <typename HeightOfSample>
static std::vector<TerrainTile> s_buildTiles(const TerrainLayout &layout, HeightOfSample heightOfSample)
{
    const uint32_t samplesPerSide = layout.getSamplesPerTileSide();

    std::vector<TerrainTile> tiles;
    tiles.reserve(static_cast<size_t>(layout.tileCountX) * layout.tileCountZ);

    std::vector<float> heights(static_cast<size_t>(samplesPerSide) * samplesPerSide);
    for (uint32_t tileZ = 0; tileZ < layout.tileCountZ; tileZ++) {
        for (uint32_t tileX = 0; tileX < layout.tileCountX; tileX++) {
            for (uint32_t z = 0; z < samplesPerSide; z++) {
                for (uint32_t x = 0; x < samplesPerSide; x++) {
                    heights[static_cast<size_t>(z) * samplesPerSide + x] =
                        heightOfSample(tileX * layout.tileQuads + x, tileZ * layout.tileQuads + z);
                }
            }
            tiles.push_back(s_quantiseTile(heights));
        }
    }
    return tiles;
}

static TerrainControlTexel s_controlTexelCoveredByLayerZero()
{
    TerrainControlTexel texel;
    texel.weights[0] = 255;
    return texel;
}

// A sample on a tile border belongs to both tiles, so it spans two tiles along that axis
static void s_tilesContainingSample(uint32_t sample, uint32_t tileQuads, uint32_t tileCount, uint32_t &firstTile, uint32_t &lastTile)
{
    lastTile = std::min(sample / tileQuads, tileCount - 1);
    firstTile = (sample % tileQuads == 0 && sample > 0) ? std::min(sample / tileQuads - 1, tileCount - 1) : lastTile;
}

Terrain::Terrain(const TerrainLayout &layout, std::vector<TerrainTile> tiles, std::vector<AssetHandle> surfaceLayers)
    : m_layout(layout), m_tiles(std::move(tiles))
{
    RP_ASSERT(m_tiles.size() == static_cast<size_t>(m_layout.tileCountX) * m_layout.tileCountZ,
              "a terrain of {}x{} tiles was given {} tiles", m_layout.tileCountX, m_layout.tileCountZ, m_tiles.size());

    const size_t samplesPerTile = static_cast<size_t>(m_layout.getSamplesPerTileSide()) * m_layout.getSamplesPerTileSide();
    for (TerrainTile &tile : m_tiles) {
        if (tile.control.empty()) {
            tile.control.assign(samplesPerTile, s_controlTexelCoveredByLayerZero());
        }
        RP_ASSERT(tile.control.size() == samplesPerTile, "a terrain tile has {} control texels for {} samples", tile.control.size(),
                  samplesPerTile);
    }
    m_controlChangedOfTile.assign(m_tiles.size(), false);

    m_minHeight = std::numeric_limits<float>::max();
    m_maxHeight = std::numeric_limits<float>::lowest();
    for (const TerrainTile &tile : m_tiles) {
        m_minHeight = std::min(m_minHeight, tile.minHeight);
        m_maxHeight = std::max(m_maxHeight, tile.maxHeight);
    }

    m_materialGraphSetId = MaterialManager::getSurfaceGraphManager().createGraphSet();
    setSurfaceLayers(std::move(surfaceLayers));

    m_lodTree = std::make_unique<TerrainLodTree>(*this);
    m_gpuResources = std::make_unique<TerrainGpuResources>(*this);
}

Terrain::~Terrain()
{
    MaterialManager::getSurfaceGraphManager().destroyGraphSet(m_materialGraphSetId);
}

std::unique_ptr<Terrain> Terrain::createFlat(const TerrainLayout &layout, float height, AssetHandle material)
{
    std::vector<TerrainTile> tiles = s_buildTiles(layout, [height](uint32_t, uint32_t) { return height; });
    return std::make_unique<Terrain>(layout, std::move(tiles), std::vector<AssetHandle>{material});
}

std::unique_ptr<Terrain> Terrain::createFromHeightmap(const TerrainHeightmap &heightmap, uint32_t tileQuads, float sampleSpacing,
                                                      float minHeight, float maxHeight, AssetHandle material)
{
    if (heightmap.width < 2 || heightmap.height < 2 || heightmap.samples.empty()) {
        RP_CORE_ERROR("a heightmap needs at least 2x2 samples to make a terrain");
        return nullptr;
    }

    TerrainLayout layout{
        .tileCountX = (heightmap.width - 2) / tileQuads + 1,
        .tileCountZ = (heightmap.height - 2) / tileQuads + 1,
        .tileQuads = tileQuads,
        .sampleSpacing = sampleSpacing,
    };

    std::vector<TerrainTile> tiles = s_buildTiles(layout, [&](uint32_t x, uint32_t z) {
        uint32_t sourceX = std::min(x, heightmap.width - 1);
        uint32_t sourceZ = std::min(z, heightmap.height - 1);
        float normalised = heightmap.samples[static_cast<size_t>(sourceZ) * heightmap.width + sourceX];
        return minHeight + (maxHeight - minHeight) * normalised;
    });
    return std::make_unique<Terrain>(layout, std::move(tiles), std::vector<AssetHandle>{material});
}

TerrainHeightmap Terrain::loadHeightmap(const std::filesystem::path &path)
{
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_us *pixels = stbi_load_16(path.string().c_str(), &width, &height, &channels, 1);
    if (pixels == nullptr) {
        RP_CORE_ERROR("Could not read the heightmap {}: {}", path.string(), stbi_failure_reason());
        return {};
    }

    TerrainHeightmap heightmap;
    heightmap.width = static_cast<uint32_t>(width);
    heightmap.height = static_cast<uint32_t>(height);
    heightmap.samples.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
    for (size_t i = 0; i < heightmap.samples.size(); i++) {
        heightmap.samples[i] = static_cast<float>(pixels[i]) / QUANTISED_HEIGHT_MAX;
    }

    stbi_image_free(pixels);
    return heightmap;
}

float Terrain::getHeightAtSample(uint32_t x, uint32_t z) const
{
    x = std::min(x, m_layout.getQuadCountX());
    z = std::min(z, m_layout.getQuadCountZ());

    uint32_t tileX = std::min(x / m_layout.tileQuads, m_layout.tileCountX - 1);
    uint32_t tileZ = std::min(z / m_layout.tileQuads, m_layout.tileCountZ - 1);
    const TerrainTile &tile = m_tiles[static_cast<size_t>(tileZ) * m_layout.tileCountX + tileX];

    uint32_t localX = x - tileX * m_layout.tileQuads;
    uint32_t localZ = z - tileZ * m_layout.tileQuads;
    return s_dequantiseHeight(tile, tile.heights[static_cast<size_t>(localZ) * m_layout.getSamplesPerTileSide() + localX]);
}

void Terrain::setSurfaceLayers(std::vector<AssetHandle> surfaceLayers)
{
    if (surfaceLayers.size() > TERRAIN_MAX_SURFACE_LAYERS) {
        RP_CORE_ERROR("a terrain was given {} surface layers, only the first {} are kept", surfaceLayers.size(), TERRAIN_MAX_SURFACE_LAYERS);
        surfaceLayers.resize(TERRAIN_MAX_SURFACE_LAYERS);
    }

    m_surfaceLayers.clear();
    m_surfaceLayers.reserve(surfaceLayers.size());
    std::vector<GraphId> graphIds;
    for (AssetHandle handle : surfaceLayers) {
        TerrainSurfaceLayer &layer = m_surfaceLayers.emplace_back();
        layer.materialHandle = handle;
        layer.material = AssetManager::getAsset<AMaterialInstance>(handle);
        if (!layer.material) {
            RP_CORE_WARN("{} is not a material instance, the surface layer falls back to the default material", handle);
            layer.material = AssetManager::getAsset<AMaterialInstance>(RE_DEFAULT_MATERIAL_INSTANCE);
        }
        if (layer.material && layer.material->getData().graphId != INVALID_GRAPH_ID) {
            graphIds.push_back(layer.material->getData().graphId);
        }
    }
    MaterialManager::getSurfaceGraphManager().setGraphSetMembers(m_materialGraphSetId, std::move(graphIds));

    if (m_gpuResources) {
        m_gpuResources->uploadSurfaceLayers(*this);
    }
}

TerrainControlTexel Terrain::getControlTexelAtSample(uint32_t x, uint32_t z) const
{
    x = std::min(x, m_layout.getQuadCountX());
    z = std::min(z, m_layout.getQuadCountZ());

    uint32_t tileX = std::min(x / m_layout.tileQuads, m_layout.tileCountX - 1);
    uint32_t tileZ = std::min(z / m_layout.tileQuads, m_layout.tileCountZ - 1);
    const TerrainTile &tile = m_tiles[static_cast<size_t>(tileZ) * m_layout.tileCountX + tileX];

    uint32_t localX = x - tileX * m_layout.tileQuads;
    uint32_t localZ = z - tileZ * m_layout.tileQuads;
    return tile.control[static_cast<size_t>(localZ) * m_layout.getSamplesPerTileSide() + localX];
}

void Terrain::setControlTexelAtSample(uint32_t x, uint32_t z, const TerrainControlTexel &texel)
{
    x = std::min(x, m_layout.getQuadCountX());
    z = std::min(z, m_layout.getQuadCountZ());

    uint32_t firstTileX = 0;
    uint32_t lastTileX = 0;
    uint32_t firstTileZ = 0;
    uint32_t lastTileZ = 0;
    s_tilesContainingSample(x, m_layout.tileQuads, m_layout.tileCountX, firstTileX, lastTileX);
    s_tilesContainingSample(z, m_layout.tileQuads, m_layout.tileCountZ, firstTileZ, lastTileZ);

    for (uint32_t tileZ = firstTileZ; tileZ <= lastTileZ; tileZ++) {
        for (uint32_t tileX = firstTileX; tileX <= lastTileX; tileX++) {
            size_t tileIndex = static_cast<size_t>(tileZ) * m_layout.tileCountX + tileX;
            uint32_t localX = x - tileX * m_layout.tileQuads;
            uint32_t localZ = z - tileZ * m_layout.tileQuads;
            m_tiles[tileIndex].control[static_cast<size_t>(localZ) * m_layout.getSamplesPerTileSide() + localX] = texel;
            m_controlChangedOfTile[tileIndex] = true;
        }
    }
}

void Terrain::uploadControlChanges()
{
    for (uint32_t tileIndex = 0; tileIndex < m_tiles.size(); tileIndex++) {
        if (m_controlChangedOfTile[tileIndex]) {
            m_gpuResources->uploadControlTile(*this, tileIndex);
            m_controlChangedOfTile[tileIndex] = false;
        }
    }
}

TerrainControlTexel Terrain::cookControlTexel(std::span<const float> layerWeights)
{
    std::array<uint32_t, TERRAIN_CONTROL_TEXEL_LAYERS> strongest{};
    uint32_t keptCount = 0;
    for (uint32_t layer = 0; layer < layerWeights.size() && layer < TERRAIN_MAX_SURFACE_LAYERS; layer++) {
        if (layerWeights[layer] <= 0.0f) {
            continue;
        }
        // insertion into the kept layers, strongest first, dropping the weakest once full
        uint32_t position = keptCount;
        while (position > 0 && layerWeights[strongest[position - 1]] < layerWeights[layer]) {
            position--;
        }
        if (position >= TERRAIN_CONTROL_TEXEL_LAYERS) {
            continue;
        }
        for (uint32_t i = std::min(keptCount, TERRAIN_CONTROL_TEXEL_LAYERS - 1); i > position; i--) {
            strongest[i] = strongest[i - 1];
        }
        strongest[position] = layer;
        keptCount = std::min(keptCount + 1, TERRAIN_CONTROL_TEXEL_LAYERS);
    }

    if (keptCount == 0) {
        return s_controlTexelCoveredByLayerZero();
    }

    float keptTotal = 0.0f;
    for (uint32_t i = 0; i < keptCount; i++) {
        keptTotal += layerWeights[strongest[i]];
    }

    TerrainControlTexel texel;
    uint32_t assigned = 0;
    for (uint32_t i = 0; i < keptCount; i++) {
        texel.layerIds[i] = static_cast<uint8_t>(strongest[i]);
        texel.weights[i] = static_cast<uint8_t>(std::round(255.0f * layerWeights[strongest[i]] / keptTotal));
        assigned += texel.weights[i];
    }
    // rounding can miss 255 by a step or two, the strongest layer absorbs it so the weights always sum to 255
    texel.weights[0] = static_cast<uint8_t>(static_cast<int32_t>(texel.weights[0]) + 255 - static_cast<int32_t>(assigned));
    return texel;
}

std::vector<uint8_t> Terrain::serialize() const
{
    const size_t samplesPerTile = static_cast<size_t>(m_layout.getSamplesPerTileSide()) * m_layout.getSamplesPerTileSide();
    const size_t heightBytesPerTile = samplesPerTile * sizeof(uint16_t);
    const size_t controlBytesPerTile = samplesPerTile * sizeof(TerrainControlTexel);

    TerrainBlobHeader header;
    header.tileCountX = m_layout.tileCountX;
    header.tileCountZ = m_layout.tileCountZ;
    header.tileQuads = m_layout.tileQuads;
    header.sampleSpacing = m_layout.sampleSpacing;
    header.surfaceLayerCount = static_cast<uint32_t>(m_surfaceLayers.size());
    header.surfaceLayerOffset = sizeof(TerrainBlobHeader);
    header.tileDirectoryOffset = header.surfaceLayerOffset + header.surfaceLayerCount * sizeof(AssetHandle);

    const size_t tileDataStart = header.tileDirectoryOffset + m_tiles.size() * sizeof(TerrainBlobTileEntry);
    std::vector<uint8_t> blob(tileDataStart + m_tiles.size() * (heightBytesPerTile + controlBytesPerTile));
    std::memcpy(blob.data(), &header, sizeof(TerrainBlobHeader));

    for (size_t i = 0; i < m_surfaceLayers.size(); i++) {
        std::memcpy(blob.data() + header.surfaceLayerOffset + i * sizeof(AssetHandle), &m_surfaceLayers[i].materialHandle,
                    sizeof(AssetHandle));
    }

    for (size_t i = 0; i < m_tiles.size(); i++) {
        TerrainBlobTileEntry entry;
        entry.minHeight = m_tiles[i].minHeight;
        entry.maxHeight = m_tiles[i].maxHeight;
        entry.heightsOffset = tileDataStart + i * (heightBytesPerTile + controlBytesPerTile);
        entry.controlOffset = entry.heightsOffset + heightBytesPerTile;

        std::memcpy(blob.data() + header.tileDirectoryOffset + i * sizeof(TerrainBlobTileEntry), &entry, sizeof(TerrainBlobTileEntry));
        std::memcpy(blob.data() + entry.heightsOffset, m_tiles[i].heights.data(), heightBytesPerTile);
        std::memcpy(blob.data() + entry.controlOffset, m_tiles[i].control.data(), controlBytesPerTile);
    }

    return blob;
}

std::unique_ptr<Terrain> Terrain::deserialize(std::span<const uint8_t> blob)
{
    if (blob.size() < sizeof(TerrainBlobHeader)) {
        RP_CORE_ERROR("terrain blob is smaller than its header");
        return nullptr;
    }

    TerrainBlobHeader header;
    std::memcpy(&header, blob.data(), sizeof(TerrainBlobHeader));

    if (header.magic != TERRAIN_ASSET_MAGIC) {
        RP_CORE_ERROR("blob is not a terrain");
        return nullptr;
    }

    uint16_t major = static_cast<uint16_t>(header.version >> 16);
    if (major != TERRAIN_ASSET_VERSION_MAJOR) {
        RP_CORE_ERROR("terrain blob major version {} is incompatible with {}", major, TERRAIN_ASSET_VERSION_MAJOR);
        return nullptr;
    }

    if (header.tileCountX == 0 || header.tileCountZ == 0 || header.tileQuads == 0) {
        RP_CORE_ERROR("terrain blob has an empty tile grid");
        return nullptr;
    }

    TerrainLayout layout{
        .tileCountX = header.tileCountX,
        .tileCountZ = header.tileCountZ,
        .tileQuads = header.tileQuads,
        .sampleSpacing = header.sampleSpacing,
    };

    const size_t tileCount = static_cast<size_t>(layout.tileCountX) * layout.tileCountZ;
    const size_t samplesPerTile = static_cast<size_t>(layout.getSamplesPerTileSide()) * layout.getSamplesPerTileSide();
    const size_t heightBytesPerTile = samplesPerTile * sizeof(uint16_t);
    const size_t controlBytesPerTile = samplesPerTile * sizeof(TerrainControlTexel);

    if (header.surfaceLayerCount > TERRAIN_MAX_SURFACE_LAYERS ||
        static_cast<size_t>(header.surfaceLayerOffset) + header.surfaceLayerCount * sizeof(AssetHandle) > blob.size()) {
        RP_CORE_ERROR("terrain blob surface layers are out of range");
        return nullptr;
    }

    std::vector<AssetHandle> surfaceLayers(header.surfaceLayerCount);
    for (size_t i = 0; i < surfaceLayers.size(); i++) {
        std::memcpy(&surfaceLayers[i], blob.data() + header.surfaceLayerOffset + i * sizeof(AssetHandle), sizeof(AssetHandle));
    }

    if (header.tileDirectoryOffset + tileCount * sizeof(TerrainBlobTileEntry) > blob.size()) {
        RP_CORE_ERROR("terrain blob tile directory is out of range");
        return nullptr;
    }

    std::vector<TerrainTile> tiles(tileCount);
    for (size_t i = 0; i < tileCount; i++) {
        TerrainBlobTileEntry entry;
        std::memcpy(&entry, blob.data() + header.tileDirectoryOffset + i * sizeof(TerrainBlobTileEntry), sizeof(TerrainBlobTileEntry));

        if (entry.heightsOffset + heightBytesPerTile > blob.size() || entry.controlOffset + controlBytesPerTile > blob.size()) {
            RP_CORE_ERROR("terrain blob tile {} is out of range", i);
            return nullptr;
        }

        tiles[i].minHeight = entry.minHeight;
        tiles[i].maxHeight = entry.maxHeight;
        tiles[i].heights.resize(samplesPerTile);
        std::memcpy(tiles[i].heights.data(), blob.data() + entry.heightsOffset, heightBytesPerTile);
        tiles[i].control.resize(samplesPerTile);
        std::memcpy(tiles[i].control.data(), blob.data() + entry.controlOffset, controlBytesPerTile);
    }

    return std::make_unique<Terrain>(layout, std::move(tiles), std::move(surfaceLayers));
}

} // namespace Rapture
