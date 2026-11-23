#include <rapture/renderer/RenderPassDrawList.h>

#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/gpu/vulkan_context/VulkanContext.h>
#include <rapture/renderer/FrustumDrawList.h>

#include <algorithm>
#include <bit>

namespace Rapture {

static constexpr uint32_t INITIAL_DRAW_CAPACITY = 128;

size_t RenderPassDrawList::IndirectDrawCallKeyHash::operator()(const IndirectDrawCallKey &key) const
{
    size_t hash = std::hash<const GraphicsPipeline *>()(key.pipeline);
    return hash ^ (std::hash<uint32_t>()(key.vertexInputIndex) + 0x9e3779b9 + (hash << 6) + (hash >> 2));
}

RenderPassDrawList::RenderPassDrawList(RenderContext renderContext, uint32_t framesInFlight) : m_rc(renderContext)
{
    m_frames.resize(framesInFlight);
}

void RenderPassDrawList::build(const FrustumDrawList &frustumDrawList, uint32_t frameInFlight, std::span<GraphicsPipeline *const> pipelineOfPacket)
{
    RAPTURE_PROFILE_FUNCTION();

    m_calls.clear();
    m_callIndexOfKey.clear();
    m_builtFrame = frameInFlight;

    std::span<const FrustumDrawList::DrawPacket> packets = frustumDrawList.getPackets(frameInFlight);
    if (packets.empty() || frameInFlight >= m_frames.size()) {
        return;
    }
    if (pipelineOfPacket.size() != packets.size()) {
        RP_CORE_ERROR("{} pipelines for {} draw packets", pipelineOfPacket.size(), packets.size());
        return;
    }

    // find the call every packet belongs to, and how many draws each call has
    m_callIndexOfDraw.resize(packets.size());
    for (size_t i = 0; i < packets.size(); ++i) {
        IndirectDrawCallKey key{pipelineOfPacket[i], packets[i].vertexInputIndex};
        auto [it, inserted] = m_callIndexOfKey.try_emplace(key, static_cast<uint32_t>(m_calls.size()));
        if (inserted) {
            m_calls.push_back({key.pipeline, key.vertexInputIndex, 0, 0});
        }
        m_calls[it->second].drawCount++;
        m_callIndexOfDraw[i] = it->second;
    }

    // lay the calls out back to back, each starting where the previous one ends
    uint32_t nextDraw = 0;
    for (IndirectDrawCall &call : m_calls) {
        call.firstDrawIndex = nextDraw;
        nextDraw += call.drawCount;
        call.drawCount = 0;
    }

    // write every packet's draw command into its call's run, counting the run back up as it fills
    m_drawsInCallOrder.resize(packets.size());
    for (size_t i = 0; i < packets.size(); ++i) {
        IndirectDrawCall &call = m_calls[m_callIndexOfDraw[i]];
        m_drawsInCallOrder[call.firstDrawIndex + call.drawCount] = packets[i].drawCommand;
        call.drawCount++;
    }

    FrameIndirectBuffer &frame = m_frames[frameInFlight];
    uint32_t required = static_cast<uint32_t>(m_drawsInCallOrder.size());
    if (frame.buffer == nullptr || required > frame.drawCapacity) {
        frame.drawCapacity = std::max(INITIAL_DRAW_CAPACITY, std::bit_ceil(required));
        frame.buffer = std::make_unique<StorageBuffer>(frame.drawCapacity * sizeof(VkDrawIndexedIndirectCommand), BufferUsage::STREAM,
                                                       m_rc.vulkanContext->getVmaAllocator(), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
    }
    frame.buffer->addData(m_drawsInCallOrder.data(), m_drawsInCallOrder.size() * sizeof(VkDrawIndexedIndirectCommand), 0);
}

void RenderPassDrawList::recordIndirectDrawCall(CommandBuffer *commandBuffer, const IndirectDrawCall &call) const
{
    const FrameIndirectBuffer &frame = m_frames[m_builtFrame];
    VkDeviceSize offset = static_cast<VkDeviceSize>(call.firstDrawIndex) * sizeof(VkDrawIndexedIndirectCommand);
    vkCmdDrawIndexedIndirect(commandBuffer->getCommandBufferVk(), frame.buffer->getBufferVk(), offset, call.drawCount,
                             sizeof(VkDrawIndexedIndirectCommand));
}

} // namespace Rapture
