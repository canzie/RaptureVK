#ifndef RAPTURE__GBUFFERPASS_H
#define RAPTURE__GBUFFERPASS_H

#include <rapture/gpu/pipelines/GraphicsPipeline.h>
#include <rapture/gpu/shaders/Shader.h>
#include <rapture/renderer/RenderPassDrawList.h>
#include <rapture/renderer/FrustumDrawList.h>
#include <rapture/renderer/passes/RenderPass.h>

#include "assets/materials/MaterialPipelineManager.h"
#include "gpu/descriptors/DescriptorManager.h"
#include "renderer/generators/terrain/TerrainGenerator.h"
#include "scene/cameras/CameraCommon.h"
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/shaders/AShader.h>
#include <rapture/core/events/GameEvents.h>
#include <rapture/gpu/buffers/UniformBuffer.h>
#include <rapture/gpu/command_buffers/CommandBuffer.h>
#include <rapture/gpu/command_buffers/CommandPool.h>
#include <rapture/gpu/descriptors/DescriptorBinding.h>
#include <rapture/gpu/descriptors/DescriptorSet.h>
#include <rapture/gpu/textures/Texture.h>
#include <rapture/gpu/vulkan_context/VulkanContext.h>
#include <rapture/scene/Scene.h>
#include <rapture/scene/components/Components.h>

#include <cstdint>
#include <memory>

namespace Rapture {

class GBufferPass : public RenderPass {
  public:
    GBufferPass(float width, float height, uint32_t framesInFlight);
    ~GBufferPass();

    static FramebufferSpecification getFramebufferSpecification();

    /**
     * @brief Register the pipelines every base material draws into the G-buffer with
     * @param pipelines The manager owning them
     */
    static void registerMaterialPipelines(MaterialPipelineManager &pipelines);

    /**
     * @brief The kind of pipeline a mesh without joints draws into the G-buffer with
     * @return The kind
     */
    static MaterialPipelineKind getMeshMaterialPipelineKind() { return s_meshPipelineKind; }

    CommandBufferLease record(const RenderPassContext &context, const SecondaryBufferInheritance &inheritance) override;
    void onResize(uint32_t width, uint32_t height) override;

    Texture *getNormalTexture(uint32_t frameInFlight) const { return m_normalTextures[frameInFlight].get(); }
    Texture *getAlbedoTexture(uint32_t frameInFlight) const { return m_albedoSpecTextures[frameInFlight].get(); }
    Texture *getMaterialTexture(uint32_t frameInFlight) const { return m_materialTextures[frameInFlight].get(); }
    Texture *getShadingModelTexture(uint32_t frameInFlight) const { return m_shadingModelTextures[frameInFlight].get(); }

    // Getters for bindless texture indices for current frame
    uint32_t getNormalTextureIndex() const { return m_normalTextureIndices[m_currentFrame]; }
    uint32_t getAlbedoTextureIndex() const { return m_albedoTextureIndices[m_currentFrame]; }
    uint32_t getMaterialTextureIndex() const { return m_materialTextureIndices[m_currentFrame]; }
    uint32_t getShadingModelTextureIndex() const { return m_shadingModelTextureIndices[m_currentFrame]; }

    // Getters for all bindless texture indices
    const std::vector<uint32_t> &getNormalTextureIndices() const { return m_normalTextureIndices; }
    const std::vector<uint32_t> &getAlbedoTextureIndices() const { return m_albedoTextureIndices; }
    const std::vector<uint32_t> &getMaterialTextureIndices() const { return m_materialTextureIndices; }

  private:
    void createTextures();

    void bindGBufferTexturesToBindlessSet();

    // Record terrain rendering only
    void recordTerrainCommands(CommandBuffer *secondaryCb, Scene &activeScene, ecs::EntityAccessor camera,
                               TerrainGenerator &terrain, uint32_t currentFrame);

    // Record entity rendering only
    void recordEntityCommands(CommandBuffer *secondaryCb, const RenderPassContext &context);

  protected:
    void updateAttachments(const RenderPassContext &context) override;

  private:
    const RenderContext *m_rc = nullptr;
    float m_width;
    float m_height;
    uint32_t m_framesInFlight;
    uint32_t m_currentFrame;

    VmaAllocator m_vmaAllocator;
    VkDevice m_device;

    // Multiple textures for each frame in flight
    std::vector<std::unique_ptr<Texture>> m_normalTextures;
    std::vector<std::unique_ptr<Texture>> m_albedoSpecTextures;
    std::vector<std::unique_ptr<Texture>> m_materialTextures;
    std::vector<std::unique_ptr<Texture>> m_shadingModelTextures;

    // Bindless texture indices for each frame in flight
    std::vector<uint32_t> m_normalTextureIndices;
    std::vector<uint32_t> m_albedoTextureIndices;
    std::vector<uint32_t> m_materialTextureIndices;
    std::vector<uint32_t> m_shadingModelTextureIndices;

    std::unique_ptr<RenderPassDrawList> m_drawList;
    std::vector<GraphicsPipeline *> m_pipelineOfPacket;

    static MaterialPipelineKind s_meshPipelineKind;
    static MaterialPipelineKind s_skinnedMeshPipelineKind;
    static MaterialPipelineKind s_terrainPipelineKind;
};

} // namespace Rapture
#endif // RAPTURE__GBUFFERPASS_H
