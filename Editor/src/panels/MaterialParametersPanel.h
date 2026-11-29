#ifndef RAPTURE__MATERIAL_PARAMETERS_PANEL_H
#define RAPTURE__MATERIAL_PARAMETERS_PANEL_H

#include "panels/Panel.h"

#include <rapture/assets/materials/graph/MaterialGraph.h>
#include <rapture/core/events/EventSignal.h>

#include <cstdint>
#include <unordered_map>
#include <vector>

class NodeEditorPanel;
class IconLabelButton;

/**
 * @brief The parameters a material graph exposes, each dragged onto the graph to place a node reading it
 */
class MaterialParametersPanel : public Panel {
  public:
    std::string_view typeName() const override { return "MaterialParametersPanel"; }
    MaterialParametersPanel(const WorkspaceContext &context, NodeEditorPanel &graph);

  protected:
    void build(Amethyst::UIScope &scope) override;
    void onRootDestroyed() override;

  private:
    /**
     * @brief The widgets of one parameter's row, kept so a changed parameter updates its row in place
     */
    struct ParameterRow {
        Amethyst::Frame *frame = nullptr;
        Amethyst::Frame *typeDot = nullptr;
        Amethyst::TextLabel *name = nullptr;
        Amethyst::Dropdown *typeDropdown = nullptr;
        Amethyst::TextLabel *typeLabel = nullptr;
    };

    void setupList(void);
    void setupAddBar(void);

    /**
     * @brief Brings the rows up to date with the graph's parameters, rebuilding them only when parameters came or went
     */
    void refreshRows(void);
    void rebuildRows(void);

    /**
     * @brief Adds the row showing one parameter to the end of the list
     * @param parameter The parameter the row shows
     * @param order Where the row sits in the list
     */
    void addParameterRow(const Rapture::GraphParameter &parameter, int32_t order);

    /**
     * @brief Shows a parameter's current name and type in its row
     * @param row The row
     * @param parameter The parameter the row shows
     */
    void showParameterInRow(ParameterRow &row, const Rapture::GraphParameter &parameter);

    /**
     * @brief Marks the row of the selected parameter, unmarking the others
     * @param parameterId The selected parameter, 0 for none
     */
    void showSelectedParameter(uint32_t parameterId);

    void buildEmptyState(void);
    void openAddParameterMenu(void);

    /**
     * @brief Opens the menu of what can be done to one parameter, at a point
     * @param parameterId The parameter the menu acts on
     * @param screenPoint Where the menu opens, in window coordinates
     */
    void openParameterMenu(uint32_t parameterId, Amethyst::vec2 screenPoint);

  private:
    NodeEditorPanel &m_graph;
    IconLabelButton *m_addButton = nullptr;
    Amethyst::ContextMenu *m_addMenu = nullptr;
    Amethyst::ContextMenu *m_parameterMenu = nullptr;
    Amethyst::Frame *m_list = nullptr;
    std::unordered_map<uint32_t, ParameterRow> m_rows;
    std::vector<uint32_t> m_shownParameterIds;

    Rapture::EventConnection m_parametersChangedConn;
    Rapture::EventConnection m_parameterSelectedConn;
};

#endif // RAPTURE__MATERIAL_PARAMETERS_PANEL_H
