#include <rapture/assets/terrains/Terrain.h>

#include "assets/terrains/TerrainGpuResources.h"
#include "assets/terrains/TerrainLodTree.h"
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/asset_manager/ReservedAssets.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/rp_assert.h>

#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace Rapture {

static constexpr uint32_t TERRAIN_ASSET_MAGIC = Asset_fourCC("TERR");

static constexpr uint16_t TERRAIN_ASSET_VERSION_MAJOR = 1;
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
    AssetHandle material = INVALID_ASSET_HANDLE;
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
};

static_assert(sizeof(TerrainBlobTileEntry) == 16, "terrain tile directory entries are 16 bytes");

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

Terrain::Terrain(const TerrainLayout &layout, std::vector<TerrainTile> tiles, AssetHandle material)
    : m_layout(layout), m_tiles(std::move(tiles))
{
    RP_ASSERT(m_tiles.size() == static_cast<size_t>(m_layout.tileCountX) * m_layout.tileCountZ,
              "a terrain of {}x{} tiles was given {} tiles", m_layout.tileCountX, m_layout.tileCountZ, m_tiles.size());

    m_minHeight = std::numeric_limits<float>::max();
    m_maxHeight = std::numeric_limits<float>::lowest();
    for (const TerrainTile &tile : m_tiles) {
        m_minHeight = std::min(m_minHeight, tile.minHeight);
        m_maxHeight = std::max(m_maxHeight, tile.maxHeight);
    }

    setMaterial(material);

    m_lodTree = std::make_unique<TerrainLodTree>(*this);
    m_gpuResources = std::make_unique<TerrainGpuResources>(*this);
}

Terrain::~Terrain() = default;

std::unique_ptr<Terrain> Terrain::createFlat(const TerrainLayout &layout, float height, AssetHandle material)
{
    std::vector<TerrainTile> tiles = s_buildTiles(layout, [height](uint32_t, uint32_t) { return height; });
    return std::make_unique<Terrain>(layout, std::move(tiles), material);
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
    return std::make_unique<Terrain>(layout, std::move(tiles), material);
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

void Terrain::setMaterial(AssetHandle material)
{
    Ref<AMaterialInstance> resolved = AssetManager::getAsset<AMaterialInstance>(material);
    if (!resolved) {
        RP_CORE_WARN("{} is not a material instance, the terrain falls back to the terrain default", material);
        material = RE_TERRAIN_MATERIAL_INSTANCE;
        resolved = AssetManager::getAsset<AMaterialInstance>(material);
    }
    m_materialHandle = material;
    m_material = std::move(resolved);
}

std::vector<uint8_t> Terrain::serialize() const
{
    const size_t heightBytesPerTile =
        static_cast<size_t>(m_layout.getSamplesPerTileSide()) * m_layout.getSamplesPerTileSide() * sizeof(uint16_t);

    TerrainBlobHeader header;
    header.tileCountX = m_layout.tileCountX;
    header.tileCountZ = m_layout.tileCountZ;
    header.tileQuads = m_layout.tileQuads;
    header.sampleSpacing = m_layout.sampleSpacing;
    header.material = m_materialHandle;
    header.tileDirectoryOffset = sizeof(TerrainBlobHeader);

    const size_t heightsStart = header.tileDirectoryOffset + m_tiles.size() * sizeof(TerrainBlobTileEntry);
    std::vector<uint8_t> blob(heightsStart + m_tiles.size() * heightBytesPerTile);
    std::memcpy(blob.data(), &header, sizeof(TerrainBlobHeader));

    for (size_t i = 0; i < m_tiles.size(); i++) {
        TerrainBlobTileEntry entry;
        entry.minHeight = m_tiles[i].minHeight;
        entry.maxHeight = m_tiles[i].maxHeight;
        entry.heightsOffset = heightsStart + i * heightBytesPerTile;

        std::memcpy(blob.data() + header.tileDirectoryOffset + i * sizeof(TerrainBlobTileEntry), &entry, sizeof(TerrainBlobTileEntry));
        std::memcpy(blob.data() + entry.heightsOffset, m_tiles[i].heights.data(), heightBytesPerTile);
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

    if (header.tileDirectoryOffset + tileCount * sizeof(TerrainBlobTileEntry) > blob.size()) {
        RP_CORE_ERROR("terrain blob tile directory is out of range");
        return nullptr;
    }

    std::vector<TerrainTile> tiles(tileCount);
    for (size_t i = 0; i < tileCount; i++) {
        TerrainBlobTileEntry entry;
        std::memcpy(&entry, blob.data() + header.tileDirectoryOffset + i * sizeof(TerrainBlobTileEntry), sizeof(TerrainBlobTileEntry));

        if (entry.heightsOffset + heightBytesPerTile > blob.size()) {
            RP_CORE_ERROR("terrain blob tile {} heights are out of range", i);
            return nullptr;
        }

        tiles[i].minHeight = entry.minHeight;
        tiles[i].maxHeight = entry.maxHeight;
        tiles[i].heights.resize(samplesPerTile);
        std::memcpy(tiles[i].heights.data(), blob.data() + entry.heightsOffset, heightBytesPerTile);
    }

    return std::make_unique<Terrain>(layout, std::move(tiles), header.material);
}

} // namespace Rapture
