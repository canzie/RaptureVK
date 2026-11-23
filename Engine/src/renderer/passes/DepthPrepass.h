#ifndef RAPTURE__DEPTH_PREPASS_H
#define RAPTURE__DEPTH_PREPASS_H

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/shaders/AShader.h>
#include <rapture/gpu/command_buffers/CommandPool.h>
#include <rapture/gpu/pipelines/GraphicsPipeline.h>
#include <rapture/gpu/shaders/Shader.h>
#include <rapture/gpu/vulkan_context/RenderContext.h>
#include <rapture/renderer/RenderPassDrawList.h>
#include <rapture/renderer/passes/RenderPass.h>

#include <memory>
#include <vector>

namespace Rapture {

/**
 * @brief Fills the shared depth buffer before anything shades against it
 */
class DepthPrepass : public RenderPass {
  public:
    DepthPrepass(float width, float height, VkFormat depthFormat);
    ~DepthPrepass();

    CommandBufferLease record(const RenderPassContext &context, const SecondaryBufferInheritance &inheritance) override;
    void onResize(uint32_t width, uint32_t height) override;

    FramebufferSpecification getFramebufferSpecification() const;

  protected:
    void updateAttachments(const RenderPassContext &context) override;

  private:
    /**
     * @brief Builds one of the two pipelines
     * @param skinned Whether the pipeline deforms its vertices by a skeleton pose
     */
    void createPipeline(bool skinned);

  private:
    const RenderContext *m_rc = nullptr;

    Ref<AShader> m_shader;
    Ref<AShader> m_skinnedShader;

    // shared because DescriptorManager::bindSet takes ownership by shared_ptr
    std::unique_ptr<GraphicsPipeline> m_pipeline;
    std::unique_ptr<GraphicsPipeline> m_skinnedPipeline;

    std::unique_ptr<RenderPassDrawList> m_drawList;
    std::vector<GraphicsPipeline *> m_pipelineOfPacket;

    float m_width;
    float m_height;
    VkFormat m_depthFormat;
};

} // namespace Rapture

#endif // RAPTURE__DEPTH_PREPASS_H
