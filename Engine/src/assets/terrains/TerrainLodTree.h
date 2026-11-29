#ifndef RAPTURE__TERRAIN_LOD_TREE_H
#define RAPTURE__TERRAIN_LOD_TREE_H

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace Rapture {

class Terrain;

/// Quads on a side of every drawn terrain patch, whatever its level
constexpr uint32_t TERRAIN_PATCH_QUADS = 32;

/// Levels a terrain quadtree can have, enough for a root of 32 * 2^15 quads on a side
constexpr uint32_t TERRAIN_MAX_LOD_LEVELS = 16;

/**
 * @brief A terrain's quadtree of patches, with the height range under every node
 *
 * Level 0 holds the finest patches, one sample apart. Each level up doubles a node's side, up to a
 * single root covering the terrain. Nodes are addressed by level and their column and row in it.
 */
class TerrainLodTree {
  public:
    /**
     * @brief Builds the tree and the height range of every node from a terrain's samples
     * @param terrain The terrain to build it over
     */
    explicit TerrainLodTree(const Terrain &terrain);

    uint32_t getLevelCount() const { return static_cast<uint32_t>(m_levels.size()); }

    /**
     * @brief Nodes on a side of one level, including those past the terrain's extent
     * @param level The level
     * @return The node count per side
     */
    uint32_t getNodesPerSide(uint32_t level) const { return m_levels[level].nodesPerSide; }

    /**
     * @brief Whether a node covers any of the terrain
     * @param level The node's level
     * @param x The node's column
     * @param z The node's row
     * @return True if part of the node lies on the terrain
     */
    bool isNodeOnTerrain(uint32_t level, uint32_t x, uint32_t z) const;

    /**
     * @brief The lowest and highest height under a node
     * @param level The node's level
     * @param x The node's column
     * @param z The node's row
     * @return Min height in x, max height in y, relative to the terrain origin
     */
    glm::vec2 getNodeHeightRange(uint32_t level, uint32_t x, uint32_t z) const;

    /**
     * @brief The side of a node of one level
     * @param level The level
     * @return The side in world units
     */
    float getNodeSize(uint32_t level) const;

    /**
     * @brief The distance a level's patches are drawn out to, past which the next level up takes over
     * @param level The level
     * @return The distance in world units
     */
    float getLodRange(uint32_t level) const;

    /**
     * @brief The distance at which a level's patches start blending into the next level up
     * @param level The level
     * @return The distance in world units
     */
    float getMorphStart(uint32_t level) const;

  private:
    struct Level {
        uint32_t nodesPerSide = 0;
        std::vector<glm::vec2> heightRanges; ///< row major, nodesPerSide squared
    };

    std::vector<Level> m_levels;
    uint32_t m_quadCountX = 0;
    uint32_t m_quadCountZ = 0;
    float m_sampleSpacing = 1.0f;
};

} // namespace Rapture

#endif // RAPTURE__TERRAIN_LOD_TREE_H
