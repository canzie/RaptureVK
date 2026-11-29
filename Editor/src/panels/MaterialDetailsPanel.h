#ifndef RAPTURE__MATERIAL_DETAILS_PANEL_H
#define RAPTURE__MATERIAL_DETAILS_PANEL_H

#include "inspector/PropertySections.h"
#include "panels/Panel.h"

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/core/events/EventSignal.h>

#include <cstdint>
#include <optional>

class NodeEditorPanel;

/**
 * @brief The settings of the parameter or node selected in a material graph, or the parameters of the material previewing it
 */
class MaterialDetailsPanel : public Panel {
  public:
    std::string_view typeName() const override { return "MaterialDetailsPanel"; }
    MaterialDetailsPanel(const WorkspaceContext &context, Rapture::AssetHandle previewMaterial, NodeEditorPanel &graph);

    void onUpdate(float dt) override;

  protected:
    void build(Amethyst::UIScope &scope) override;

  private:
    /**
     * @brief Shows the selected parameter, else a node, else the preview material's parameters
     * @param nodeId The node to show when no parameter is selected, 0 for the preview material
     */
    void showNode(uint32_t nodeId);

  private:
    Rapture::AssetHandle m_previewMaterial = Rapture::INVALID_ASSET_HANDLE;
    NodeEditorPanel &m_graph;
    std::optional<PropertySectionList> m_sections;
    uint32_t m_shownNode = 0;
    bool m_rebuildPending = false;

    Rapture::EventConnection m_parameterSelectedConn;
    Rapture::EventConnection m_primaryNodeConn;
    Rapture::EventConnection m_nodeEditedConn;
    Rapture::EventConnection m_nodeValuesConn;
};

#endif // RAPTURE__MATERIAL_DETAILS_PANEL_H
