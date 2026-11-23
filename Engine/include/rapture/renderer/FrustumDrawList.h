#ifndef RAPTURE__FRUSTUM_DRAW_LIST_H
#define RAPTURE__FRUSTUM_DRAW_LIST_H

#include <rapture/assets/materials/graph/MaterialGraphTypes.h>
#include <rapture/core/ecs/journal.h>
#include <rapture/gpu/buffers/StorageBuffer.h>
#include <rapture/gpu/command_buffers/CommandBuffer.h>
#include <rapture/gpu/vulkan_context/RenderContext.h>

#include <cstdint>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include <vulkan/vulkan.h>

namespace Rapture {

class Frustum;
class Mesh;
class Scene;
struct MaterialComponent;

/**
 * @brief The draws of every mesh in the scene that a frustum sees, collected per frame in flight
 *
 * Holds the per draw data shaders read (mesh slot and material) in one object info buffer. A render pass
 * orders the draws into its own indirect draw calls through a RenderPassDrawList.
 */
class FrustumDrawList {
  public:
    /**
     * @brief Where a draw's vertices and indices come from and how its vertices are laid out
     */
    struct VertexInput {
        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VkBuffer indexBuffer = VK_NULL_HANDLE;
        VkIndexType indexType = VK_INDEX_TYPE_UINT32;
        VkVertexInputBindingDescription2EXT vertexBinding{};
        std::vector<VkVertexInputAttributeDescription2EXT> vertexAttributes;
        bool hasJoints = false;
    };

    /**
     * @brief Everything needed to issue one draw: one mesh's triangles shaded by one material
     */
    struct DrawPacket {
        VkDrawIndexedIndirectCommand drawCommand{};
        uint32_t vertexInputIndex = 0;
        GraphId materialGraphId = INVALID_GRAPH_ID;
    };

  public:
    FrustumDrawList(RenderContext renderContext, uint32_t framesInFlight);
    ~FrustumDrawList();

    FrustumDrawList(const FrustumDrawList &) = delete;
    FrustumDrawList &operator=(const FrustumDrawList &) = delete;

    /**
     * @brief Collect a frame's draw packets from the meshes a frustum sees and upload their object info
     * @param scene Scene to collect from
     * @param frustum Frustum to cull against, or nullptr to keep every mesh
     * @param frameInFlight Frame whose packets are collected
     */
    void collect(Scene &scene, const Frustum *frustum, uint32_t frameInFlight);

    /**
     * @brief The draw packets collected for a frame
     * @param frameInFlight Frame to read
     * @return The packets, in object info order
     */
    std::span<const DrawPacket> getPackets(uint32_t frameInFlight) const;

    /**
     * @brief The vertex inputs a frame's draw packets read
     * @param frameInFlight Frame to read
     * @return The vertex inputs, indexed by DrawPacket::vertexInputIndex
     */
    std::span<const VertexInput> getVertexInputs(uint32_t frameInFlight) const;

    /**
     * @brief The bindless index of a frame's object info buffer, which a packet's firstInstance indexes
     * @param frameInFlight Frame to read
     * @return The bindless index, UINT32_MAX before the first upload
     */
    uint32_t getObjectInfoBufferIndex(uint32_t frameInFlight) const;

    /**
     * @brief Bind a vertex input's buffers and vertex layout
     * @param commandBuffer Buffer the draws are recorded into
     * @param vertexInput The vertex input to bind
     */
    static void bindVertexInput(CommandBuffer *commandBuffer, const VertexInput &vertexInput);

  private:
    /**
     * @brief The per draw data shaders read through a packet's firstInstance
     */
    struct ObjectInfo {
        uint32_t meshIndex;
        uint32_t materialIndex;
    };

    /**
     * @brief The vertex arena, index arena, vertex layout and index type that make two meshes share a vertex input
     */
    struct VertexInputKey {
        uint32_t vertexArenaId = 0;
        uint32_t indexArenaId = 0;
        size_t layoutHash = 0;
        VkIndexType indexType = VK_INDEX_TYPE_UINT32;

        bool operator==(const VertexInputKey &other) const = default;
    };

    struct VertexInputKeyHash {
        size_t operator()(const VertexInputKey &key) const;
    };

    struct FramePackets {
        std::vector<DrawPacket> packets;
        std::vector<ObjectInfo> objectInfo;
        std::vector<VertexInput> vertexInputs;
        std::unordered_map<VertexInputKey, uint32_t, VertexInputKeyHash> vertexInputIndexOfKey;
        std::unique_ptr<StorageBuffer> objectInfoBuffer;
        uint32_t objectInfoCapacity = 0;
        uint32_t objectInfoBufferIndex = UINT32_MAX;
    };

    /**
     * @brief Recompute the world bounding box of every mesh that moved or changed mesh since the last frame
     * @param scene Scene to refresh the bounds of
     */
    void refreshWorldBounds(Scene &scene);

    /**
     * @brief Add one draw packet per material slot of a mesh
     */
    void addDrawPackets(FramePackets &frame, Mesh &mesh, uint32_t meshSlotIndex, const MaterialComponent &materials);
    uint32_t obtainVertexInput(FramePackets &frame, Mesh &mesh);

    void uploadObjectInfo(FramePackets &frame);
    void freeObjectInfoBufferIndex(FramePackets &frame);

  private:
    RenderContext m_rc;

    std::vector<FramePackets> m_frames;

    // this view's own position, so another view consuming the same change cannot hide it
    ecs::Bookmark m_transformBookmark;
    ecs::Bookmark m_meshBookmark;
};

} // namespace Rapture

#endif // RAPTURE__FRUSTUM_DRAW_LIST_H
