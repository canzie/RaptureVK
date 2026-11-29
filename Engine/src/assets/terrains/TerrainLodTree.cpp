#include "assets/terrains/TerrainLodTree.h"

#include <rapture/assets/terrains/Terrain.h>
#include <rapture/core/utils/rp_assert.h>

#include <algorithm>
#include <bit>
#include <limits>

namespace Rapture {

/// A level's patches reach out to this many of its node sides, which keeps neighbouring patches within one level of each other
static constexpr float LOD_RANGE_IN_NODE_SIZES = 4.0f;
static constexpr float MORPH_START_FRACTION = 0.7f;
static constexpr float TOP_LEVEL_MORPH_START = 1.0e30f;
static constexpr float TOP_LEVEL_LOD_RANGE = 2.0e30f;

static glm::vec2 s_sampleRectHeightRange(const Terrain &terrain, uint32_t firstX, uint32_t firstZ, uint32_t lastX, uint32_t lastZ)
{
    glm::vec2 range(std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest());
    for (uint32_t z = firstZ; z <= lastZ; z++) {
        for (uint32_t x = firstX; x <= lastX; x++) {
            float height = terrain.getHeightAtSample(x, z);
            range.x = std::min(range.x, height);
            range.y = std::max(range.y, height);
        }
    }
    return range;
}

TerrainLodTree::TerrainLodTree(const Terrain &terrain)
{
    const TerrainLayout &layout = terrain.getLayout();
    m_quadCountX = layout.getQuadCountX();
    m_quadCountZ = layout.getQuadCountZ();
    m_sampleSpacing = layout.sampleSpacing;

    uint32_t rootQuads = std::bit_ceil(std::max({m_quadCountX, m_quadCountZ, TERRAIN_PATCH_QUADS}));
    uint32_t levelCount = static_cast<uint32_t>(std::countr_zero(rootQuads / TERRAIN_PATCH_QUADS)) + 1;
    RP_ASSERT(levelCount <= TERRAIN_MAX_LOD_LEVELS, "a terrain of {} quads on a side needs more than {} levels", rootQuads,
              TERRAIN_MAX_LOD_LEVELS);
    levelCount = std::min(levelCount, TERRAIN_MAX_LOD_LEVELS);

    m_levels.resize(levelCount);

    Level &leaves = m_levels[0];
    leaves.nodesPerSide = rootQuads / TERRAIN_PATCH_QUADS;
    leaves.heightRanges.assign(static_cast<size_t>(leaves.nodesPerSide) * leaves.nodesPerSide, glm::vec2(0.0f));

    const uint32_t lastSampleX = layout.getSampleCountX() - 1;
    const uint32_t lastSampleZ = layout.getSampleCountZ() - 1;
    for (uint32_t z = 0; z < leaves.nodesPerSide; z++) {
        for (uint32_t x = 0; x < leaves.nodesPerSide; x++) {
            if (!isNodeOnTerrain(0, x, z)) {
                continue;
            }
            uint32_t firstX = x * TERRAIN_PATCH_QUADS;
            uint32_t firstZ = z * TERRAIN_PATCH_QUADS;
            uint32_t lastX = std::min(firstX + TERRAIN_PATCH_QUADS, lastSampleX);
            uint32_t lastZ = std::min(firstZ + TERRAIN_PATCH_QUADS, lastSampleZ);
            leaves.heightRanges[static_cast<size_t>(z) * leaves.nodesPerSide + x] =
                s_sampleRectHeightRange(terrain, firstX, firstZ, lastX, lastZ);
        }
    }

    for (uint32_t level = 1; level < levelCount; level++) {
        const Level &children = m_levels[level - 1];
        Level &parents = m_levels[level];
        parents.nodesPerSide = children.nodesPerSide / 2;
        parents.heightRanges.assign(static_cast<size_t>(parents.nodesPerSide) * parents.nodesPerSide, glm::vec2(0.0f));

        for (uint32_t z = 0; z < parents.nodesPerSide; z++) {
            for (uint32_t x = 0; x < parents.nodesPerSide; x++) {
                glm::vec2 range(std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest());
                bool anyOnTerrain = false;
                for (uint32_t child = 0; child < 4; child++) {
                    uint32_t childX = x * 2 + (child & 1u);
                    uint32_t childZ = z * 2 + (child >> 1u);
                    if (!isNodeOnTerrain(level - 1, childX, childZ)) {
                        continue;
                    }
                    glm::vec2 childRange = children.heightRanges[static_cast<size_t>(childZ) * children.nodesPerSide + childX];
                    range.x = std::min(range.x, childRange.x);
                    range.y = std::max(range.y, childRange.y);
                    anyOnTerrain = true;
                }
                if (anyOnTerrain) {
                    parents.heightRanges[static_cast<size_t>(z) * parents.nodesPerSide + x] = range;
                }
            }
        }
    }
}

bool TerrainLodTree::isNodeOnTerrain(uint32_t level, uint32_t x, uint32_t z) const
{
    uint32_t nodeQuads = TERRAIN_PATCH_QUADS << level;
    return x * nodeQuads < m_quadCountX && z * nodeQuads < m_quadCountZ;
}

glm::vec2 TerrainLodTree::getNodeHeightRange(uint32_t level, uint32_t x, uint32_t z) const
{
    const Level &nodes = m_levels[level];
    return nodes.heightRanges[static_cast<size_t>(z) * nodes.nodesPerSide + x];
}

float TerrainLodTree::getNodeSize(uint32_t level) const
{
    return static_cast<float>(TERRAIN_PATCH_QUADS << level) * m_sampleSpacing;
}

float TerrainLodTree::getLodRange(uint32_t level) const
{
    if (level + 1 >= getLevelCount()) {
        return TOP_LEVEL_LOD_RANGE;
    }
    return getNodeSize(level) * LOD_RANGE_IN_NODE_SIZES;
}

float TerrainLodTree::getMorphStart(uint32_t level) const
{
    if (level + 1 >= getLevelCount()) {
        return TOP_LEVEL_MORPH_START;
    }
    return getLodRange(level) * MORPH_START_FRACTION;
}

} // namespace Rapture
