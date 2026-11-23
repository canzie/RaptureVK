#ifndef RAPTURE__RENDER_PASS_DRAW_LIST_H
#define RAPTURE__RENDER_PASS_DRAW_LIST_H

#include <rapture/gpu/buffers/StorageBuffer.h>
#include <rapture/gpu/command_buffers/CommandBuffer.h>
#include <rapture/gpu/pipelines/GraphicsPipeline.h>
#include <rapture/gpu/vulkan_context/RenderContext.h>

#include <cstdint>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace Rapture {

class FrustumDrawList;

/**
 * @brief One vkCmdDrawIndexedIndirect of a pass, drawing a run of consecutive draws from the pass's indirect buffer
 *
 * Every draw in the run uses the same pipeline and the same vertex and index buffers.
 */
struct IndirectDrawCall {
    GraphicsPipeline *pipeline = nullptr;
    uint32_t vertexInputIndex = 0; // index into the frustum draw list's vertex inputs
    uint32_t firstDrawIndex = 0;   // index of the run's first draw in the pass's indirect buffer
    uint32_t drawCount = 0;
};

/**
 * @brief A render pass's draws of a frustum draw list, ordered into one indirect buffer and split into indirect draw calls
 */
class RenderPassDrawList {
  public:
    RenderPassDrawList(RenderContext renderContext, uint32_t framesInFlight);

    RenderPassDrawList(const RenderPassDrawList &) = delete;
    RenderPassDrawList &operator=(const RenderPassDrawList &) = delete;

    /**
     * @brief Order a frame's draw packets so packets sharing a pipeline and vertex input sit next to each other, and upload them
     * @param frustumDrawList The draw packets to order
     * @param frameInFlight Frame whose packets and indirect buffer are used
     * @param pipelineOfPacket The pipeline the pass draws every packet with, in the frustum draw list's order
     */
    void build(const FrustumDrawList &frustumDrawList, uint32_t frameInFlight, std::span<GraphicsPipeline *const> pipelineOfPacket);

    /**
     * @brief The indirect draw calls of the last build
     * @return The calls, in the order their draws sit in the indirect buffer
     */
    std::span<const IndirectDrawCall> getIndirectDrawCalls() const { return m_calls; }

    /**
     * @brief Record one indirect draw call of the last build
     * @param commandBuffer Buffer to record into, with the call's pipeline and vertex input bound
     * @param call The call to record
     */
    void recordIndirectDrawCall(CommandBuffer *commandBuffer, const IndirectDrawCall &call) const;

  private:
    /**
     * @brief The pipeline and vertex input a packet uses; packets with equal keys go into the same call
     */
    struct IndirectDrawCallKey {
        GraphicsPipeline *pipeline = nullptr;
        uint32_t vertexInputIndex = 0;

        bool operator==(const IndirectDrawCallKey &other) const = default;
    };

    struct IndirectDrawCallKeyHash {
        size_t operator()(const IndirectDrawCallKey &key) const;
    };

    struct FrameIndirectBuffer {
        std::unique_ptr<StorageBuffer> buffer;
        uint32_t drawCapacity = 0;
    };

  private:
    RenderContext m_rc;
    std::vector<FrameIndirectBuffer> m_frames;
    uint32_t m_builtFrame = 0;

    std::vector<IndirectDrawCall> m_calls;
    std::vector<VkDrawIndexedIndirectCommand> m_drawsInCallOrder;
    std::vector<uint32_t> m_callIndexOfDraw;
    std::unordered_map<IndirectDrawCallKey, uint32_t, IndirectDrawCallKeyHash> m_callIndexOfKey;
};

} // namespace Rapture

#endif // RAPTURE__RENDER_PASS_DRAW_LIST_H
