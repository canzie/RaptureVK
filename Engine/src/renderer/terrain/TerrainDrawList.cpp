#include "renderer/terrain/TerrainDrawList.h"

#include "assets/terrains/TerrainGpuResources.h"
#include "assets/terrains/TerrainLodTree.h"
#include "scene/components/TerrainComponent.h"
#include <rapture/assets/terrains/Terrain.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/gpu/buffers/StorageBuffer.h>
#include <rapture/gpu/vulkan_context/VulkanContext.h>
#include <rapture/renderer/Frustum.h>
#include <rapture/scene/Scene.h>
#include <rapture/scene/components/Components.h>
#include <rapture/scene/systems/BoundingBox.h>
#include <rapture/scene/systems/Transforms.h>

#include <algorithm>
#include <bit>

namespace Rapture {

static constexpr uint32_t INITIAL_PATCH_CAPACITY = 256;
static constexpr uint32_t VERTICES_PER_QUAD = 6;
static constexpr uint32_t ALL_QUADRANTS = 0xFu;
static constexpr uint32_t QUADRANT_SHIFT = 8;

static bool s_sphereTouchesBox(const glm::vec3 &center, float radius, const glm::vec3 &boxMin, const glm::vec3 &boxMax)
{
    glm::vec3 closest = glm::clamp(center, boxMin, boxMax);
    glm::vec3 offset = closest - center;
    return glm::dot(offset, offset) <= radius * radius;
}

TerrainDrawList::TerrainDrawList(RenderContext renderContext, uint32_t framesInFlight)
    : m_rc(renderContext), m_frames(framesInFlight)
{
}

TerrainDrawList::~TerrainDrawList() = default;

uint32_t TerrainDrawList::getPatchVertexCount()
{
    return TERRAIN_PATCH_QUADS * TERRAIN_PATCH_QUADS * VERTICES_PER_QUAD;
}

void TerrainDrawList::collect(Scene &scene, const Frustum *frustum, const glm::vec3 &lodOrigin, uint32_t frameInFlight)
{
    RAPTURE_PROFILE_FUNCTION();

    FramePatches &frame = m_frames[frameInFlight];
    frame.draws.clear();
    frame.patches.clear();

    for (auto [entity, transform, terrainComp] : scene.getRegistry().read<TransformComponent, TerrainComponent>()) {
        if (!terrainComp.terrain) {
            continue;
        }

        Terrain &terrain = terrainComp.terrain.get()->terrain();
        const Ref<AMaterialInstance> &material = terrain.getMaterial();
        if (!material) {
            continue;
        }

        PatchSelection selection;
        selection.terrain = &terrain;
        selection.extent = terrain.getLayout().getExtent();
        selection.origin = transform::translation(transform.world);
        selection.lodOrigin = lodOrigin;
        selection.frustum = frustum;
        selection.patches = &frame.patches;

        uint32_t firstPatch = static_cast<uint32_t>(frame.patches.size());
        uint32_t topLevel = terrain.getLodTree().getLevelCount() - 1;
        {
            RAPTURE_PROFILE_SCOPE("Select Terrain Patches");
            selectPatches(selection, topLevel, 0, 0, frustum == nullptr);
        }

        uint32_t patchCount = static_cast<uint32_t>(frame.patches.size()) - firstPatch;
        if (patchCount == 0) {
            continue;
        }

        frame.draws.push_back(TerrainDraw{
            .terrainInfoBufferIndex = terrain.getGpuResources().getInfoBufferIndex(),
            .origin = selection.origin,
            .firstPatch = firstPatch,
            .patchCount = patchCount,
            .materialGraphId = material->getData().graphId,
            .materialIndex = material->getBindlessIndex(),
        });
    }

    {
        RAPTURE_PROFILE_SCOPE("Upload Terrain Patches");
        uploadPatches(frame);
    }
}

bool TerrainDrawList::selectPatches(const PatchSelection &selection, uint32_t level, uint32_t x, uint32_t z, bool insideFrustum)
{
    const TerrainLodTree &lodTree = selection.terrain->getLodTree();
    if (!lodTree.isNodeOnTerrain(level, x, z)) {
        return true;
    }

    float nodeSize = lodTree.getNodeSize(level);
    glm::vec2 heightRange = lodTree.getNodeHeightRange(level, x, z);
    glm::vec2 corner = glm::vec2(static_cast<float>(x), static_cast<float>(z)) * nodeSize;
    glm::vec2 farCorner = glm::min(corner + nodeSize, selection.extent);

    glm::vec3 boxMin = selection.origin + glm::vec3(corner.x, heightRange.x, corner.y);
    glm::vec3 boxMax = selection.origin + glm::vec3(farCorner.x, heightRange.y, farCorner.y);

    if (!s_sphereTouchesBox(selection.lodOrigin, lodTree.getLodRange(level), boxMin, boxMax)) {
        return false;
    }

    if (!insideFrustum) {
        FrustumResult visibility = selection.frustum->testBoundingBox(BoundingBox(boxMin, boxMax));
        if (visibility == FrustumResult::Outside) {
            return true;
        }
        insideFrustum = visibility == FrustumResult::Inside;
    }

    uint32_t drawnQuadrants = ALL_QUADRANTS;
    if (level > 0 && s_sphereTouchesBox(selection.lodOrigin, lodTree.getLodRange(level - 1), boxMin, boxMax)) {
        drawnQuadrants = 0;
        for (uint32_t child = 0; child < 4; child++) {
            uint32_t childX = x * 2 + (child & 1u);
            uint32_t childZ = z * 2 + (child >> 1u);
            if (!selectPatches(selection, level - 1, childX, childZ, insideFrustum)) {
                drawnQuadrants |= 1u << child;
            }
        }
    }

    if (drawnQuadrants != 0) {
        selection.patches->push_back(PatchGpuData{
            .corner = corner,
            .size = nodeSize,
            .levelAndQuadrants = level | (drawnQuadrants << QUADRANT_SHIFT),
        });
    }
    return true;
}

void TerrainDrawList::uploadPatches(FramePatches &frame)
{
    if (frame.patches.empty()) {
        return;
    }

    uint32_t required = static_cast<uint32_t>(frame.patches.size());
    if (frame.patchBuffer == nullptr || required > frame.patchCapacity) {
        uint32_t capacity = std::max(INITIAL_PATCH_CAPACITY, std::bit_ceil(required));
        frame.patchBuffer =
            std::make_unique<StorageBuffer>(capacity * sizeof(PatchGpuData), BufferUsage::STREAM, m_rc.vulkanContext->getVmaAllocator());
        frame.patchCapacity = capacity;
        frame.patchBufferIndex = frame.patchBuffer->getBindlessIndex();
        if (frame.patchBufferIndex == UINT32_MAX) {
            RP_CORE_ERROR("Failed to add the terrain patch buffer to the bindless storage buffers");
        }
    }

    frame.patchBuffer->addData(frame.patches.data(), frame.patches.size() * sizeof(PatchGpuData), 0);
}

std::span<const TerrainDrawList::TerrainDraw> TerrainDrawList::getDraws(uint32_t frameInFlight) const
{
    return m_frames[frameInFlight].draws;
}

uint32_t TerrainDrawList::getPatchBufferIndex(uint32_t frameInFlight) const
{
    return m_frames[frameInFlight].patchBufferIndex;
}

} // namespace Rapture
