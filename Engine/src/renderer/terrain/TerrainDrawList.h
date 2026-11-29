#ifndef RAPTURE__TERRAIN_DRAW_LIST_H
#define RAPTURE__TERRAIN_DRAW_LIST_H

#include <rapture/assets/materials/graph/MaterialGraphTypes.h>
#include <rapture/gpu/vulkan_context/RenderContext.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace Rapture {

class Frustum;
class Scene;
class StorageBuffer;
class Terrain;

/**
 * @brief The terrain patches a frustum sees, picked per terrain from its quadtree, collected per frame in flight
 *
 * Every patch is the same grid of quads, drawn as one instance, so a terrain is one instanced draw.
 */
class TerrainDrawList {
  public:
    /**
     * @brief One terrain's patches, the instances of one draw
     */
    struct TerrainDraw {
        uint32_t terrainInfoBufferIndex = UINT32_MAX;
        glm::vec3 origin{0.0f};
        uint32_t firstPatch = 0;
        uint32_t patchCount = 0;
        GraphId materialGraphId = INVALID_GRAPH_ID;
        uint32_t materialIndex = UINT32_MAX;
    };

  public:
    TerrainDrawList(RenderContext renderContext, uint32_t framesInFlight);
    ~TerrainDrawList();

    TerrainDrawList(const TerrainDrawList &) = delete;
    TerrainDrawList &operator=(const TerrainDrawList &) = delete;

    /**
     * @brief Pick a frame's patches for every terrain in a scene and upload them
     * @param scene Scene to collect from
     * @param frustum Frustum to cull against, or nullptr to keep every patch
     * @param lodOrigin Where detail is centred, patches get coarser away from it
     * @param frameInFlight Frame whose patches are collected
     */
    void collect(Scene &scene, const Frustum *frustum, const glm::vec3 &lodOrigin, uint32_t frameInFlight);

    /**
     * @brief The terrains collected for a frame
     * @param frameInFlight Frame to read
     * @return One draw per terrain that has patches in view
     */
    std::span<const TerrainDraw> getDraws(uint32_t frameInFlight) const;

    /**
     * @brief The bindless index of a frame's patch buffer, which a draw's instances index
     * @param frameInFlight Frame to read
     * @return The bindless index, UINT32_MAX before the first upload
     */
    uint32_t getPatchBufferIndex(uint32_t frameInFlight) const;

    /**
     * @brief The vertices one patch is drawn with
     * @return The vertex count of a patch draw
     */
    static uint32_t getPatchVertexCount();

  private:
    /**
     * @brief One drawn patch as shaders read it
     */
    struct PatchGpuData {
        alignas(8) glm::vec2 corner; ///< terrain-local position of the patch's first corner
        alignas(4) float size; ///< side of the patch in world units
        alignas(4) uint32_t levelAndQuadrants; ///< level in the low byte, drawn quadrants in bits 8 to 11
    };

    struct FramePatches {
        std::vector<TerrainDraw> draws;
        std::vector<PatchGpuData> patches;
        std::unique_ptr<StorageBuffer> patchBuffer;
        uint32_t patchCapacity = 0;
        uint32_t patchBufferIndex = UINT32_MAX;
    };

    /**
     * @brief The state one terrain's quadtree walk reads
     */
    struct PatchSelection {
        const Terrain *terrain = nullptr;
        glm::vec2 extent{0.0f};
        glm::vec3 origin{0.0f};
        glm::vec3 lodOrigin{0.0f};
        const Frustum *frustum = nullptr;
        std::vector<PatchGpuData> *patches = nullptr;
    };

    /**
     * @brief Pick the patches under one node, drawing the quadrants its children leave to it
     * @param selection The terrain and view being picked for
     * @param level The node's level
     * @param x The node's column
     * @param z The node's row
     * @param insideFrustum Whether a parent already lies wholly inside the frustum, so this node needs no test
     * @return False when the node is too far for its level, so its parent draws its area instead
     */
    static bool selectPatches(const PatchSelection &selection, uint32_t level, uint32_t x, uint32_t z, bool insideFrustum);

    void uploadPatches(FramePatches &frame);

    RenderContext m_rc;
    std::vector<FramePatches> m_frames;
};

} // namespace Rapture

#endif // RAPTURE__TERRAIN_DRAW_LIST_H
