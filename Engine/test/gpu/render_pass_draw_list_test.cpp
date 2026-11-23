#include "windowless_application_environment.h"

#include "assets/materials/MaterialPipelineManager.h"
#include "renderer/deferred/GBufferPass.h"
#include <rapture/assets/asset_manager/ReservedAssets.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/renderer/FrustumDrawList.h>
#include <rapture/renderer/RenderPassDrawList.h>
#include <rapture/scene/Scene.h>
#include <rapture/scene/instances/SceneObject.h>
#include <rapture/scene/instances/StaticMesh3D.h>

#include <algorithm>
#include <cstdint>
#include <set>
#include <span>
#include <vector>

class RenderPassDrawListTest : public WindowlessGpuTest {
  protected:
    static void addSphere(Rapture::Scene &scene, const char *name, Rapture::AssetHandle materialInstance)
    {
        auto *sphere = scene.root()->add<Rapture::StaticMesh3D>(name);
        sphere->setMesh(Rapture::RE_PRIMITIVE_SPHERE_MESH);
        sphere->setMaterial(0, materialInstance);
    }

    static std::vector<Rapture::GraphicsPipeline *> materialPipelineOfEveryPacket(const Rapture::FrustumDrawList &frustumDrawList)
    {
        Rapture::MaterialPipelineManager &materialPipelines = Rapture::MaterialManager::getPipelineManager();
        materialPipelines.waitForBuilds();
        std::vector<Rapture::GraphicsPipeline *> pipelines;
        for (const Rapture::FrustumDrawList::DrawPacket &packet : frustumDrawList.getPackets(0)) {
            pipelines.push_back(materialPipelines.getPipeline<Rapture::GraphicsPipeline>(
                packet.materialGraphId, Rapture::GBufferPass::getMeshMaterialPipelineKind()));
        }
        return pipelines;
    }

    static void expectCallsCoverEveryDrawOnce(const Rapture::RenderPassDrawList &drawList, size_t drawCount)
    {
        uint32_t nextDraw = 0;
        for (const Rapture::IndirectDrawCall &call : drawList.getIndirectDrawCalls()) {
            EXPECT_EQ(call.firstDrawIndex, nextDraw);
            EXPECT_GT(call.drawCount, 0u);
            nextDraw += call.drawCount;
        }
        EXPECT_EQ(nextDraw, drawCount);
    }
};

TEST_F(RenderPassDrawListTest, DrawsEveryBaseMaterialWithOneCall)
{
    Rapture::Scene scene("RenderPassDrawList");
    addSphere(scene, "Default A", Rapture::RE_DEFAULT_MATERIAL_INSTANCE);
    addSphere(scene, "Grid", Rapture::RE_GRID_MATERIAL_INSTANCE);
    addSphere(scene, "Default B", Rapture::RE_DEFAULT_MATERIAL_INSTANCE);

    const Rapture::RenderContext &rc = Rapture::Application::getInstance().getVulkanContext().getRenderContext();
    Rapture::FrustumDrawList frustumDrawList(rc, 1);
    frustumDrawList.collect(scene, nullptr, 0);
    ASSERT_EQ(frustumDrawList.getPackets(0).size(), 3u);
    ASSERT_EQ(frustumDrawList.getVertexInputs(0).size(), 1u);

    std::vector<Rapture::GraphicsPipeline *> pipelineOfPacket = materialPipelineOfEveryPacket(frustumDrawList);
    Rapture::RenderPassDrawList drawList(rc, 1);
    drawList.build(frustumDrawList, 0, pipelineOfPacket);

    ASSERT_EQ(drawList.getIndirectDrawCalls().size(), 2u);
    std::set<Rapture::GraphicsPipeline *> callPipelines;
    for (const Rapture::IndirectDrawCall &call : drawList.getIndirectDrawCalls()) {
        callPipelines.insert(call.pipeline);
        uint32_t expected = static_cast<uint32_t>(std::count(pipelineOfPacket.begin(), pipelineOfPacket.end(), call.pipeline));
        EXPECT_EQ(call.drawCount, expected);
    }
    EXPECT_EQ(callPipelines, std::set<Rapture::GraphicsPipeline *>(pipelineOfPacket.begin(), pipelineOfPacket.end()));
    expectCallsCoverEveryDrawOnce(drawList, pipelineOfPacket.size());
}

TEST_F(RenderPassDrawListTest, DrawsEveryMaterialWithOneCallWhenThePassUsesOnePipeline)
{
    Rapture::Scene scene("RenderPassDrawList");
    addSphere(scene, "Default", Rapture::RE_DEFAULT_MATERIAL_INSTANCE);
    addSphere(scene, "Grid", Rapture::RE_GRID_MATERIAL_INSTANCE);

    const Rapture::RenderContext &rc = Rapture::Application::getInstance().getVulkanContext().getRenderContext();
    Rapture::FrustumDrawList frustumDrawList(rc, 1);
    frustumDrawList.collect(scene, nullptr, 0);
    ASSERT_EQ(frustumDrawList.getPackets(0).size(), 2u);

    Rapture::GraphicsPipeline *onePipeline = materialPipelineOfEveryPacket(frustumDrawList).front();
    std::vector<Rapture::GraphicsPipeline *> pipelineOfPacket(frustumDrawList.getPackets(0).size(), onePipeline);
    Rapture::RenderPassDrawList drawList(rc, 1);
    drawList.build(frustumDrawList, 0, pipelineOfPacket);

    ASSERT_EQ(drawList.getIndirectDrawCalls().size(), frustumDrawList.getVertexInputs(0).size());
    expectCallsCoverEveryDrawOnce(drawList, pipelineOfPacket.size());
}

TEST_F(RenderPassDrawListTest, PointsEveryPacketAtItsOwnObjectInfo)
{
    Rapture::Scene scene("RenderPassDrawList");
    addSphere(scene, "Default", Rapture::RE_DEFAULT_MATERIAL_INSTANCE);
    addSphere(scene, "Grid", Rapture::RE_GRID_MATERIAL_INSTANCE);

    const Rapture::RenderContext &rc = Rapture::Application::getInstance().getVulkanContext().getRenderContext();
    Rapture::FrustumDrawList frustumDrawList(rc, 1);
    frustumDrawList.collect(scene, nullptr, 0);

    std::span<const Rapture::FrustumDrawList::DrawPacket> packets = frustumDrawList.getPackets(0);
    for (uint32_t i = 0; i < packets.size(); ++i) {
        EXPECT_EQ(packets[i].drawCommand.firstInstance, i);
    }
    EXPECT_NE(frustumDrawList.getObjectInfoBufferIndex(0), UINT32_MAX);
}
