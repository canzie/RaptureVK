#ifndef RAPTURE__NODE_EDITOR_PANEL_H
#define RAPTURE__NODE_EDITOR_PANEL_H

#include "panels/Panel.h"
#include "ui/PinGraphEditor.h"

#include <amethyst/Amethyst.h>
#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/assets/materials/graph/MaterialGraph.h>
#include <rapture/assets/textures/ATexture.h>
#include <rapture/core/events/EventSignal.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Rapture {
class AMaterial;
class NoiseNodeTexture;
} // namespace Rapture

/**
 * @brief The material workspace's surface graph: the open base material's nodes, parameters and textures
 */
class NodeEditorPanel : public Panel {
  public:
    std::string_view typeName() const override { return "NodeEditorPanel"; }
    NodeEditorPanel(const WorkspaceContext &context, Rapture::AssetHandle baseMaterial);
    ~NodeEditorPanel() override;

    void onUpdate(float dt) override;

    /**
     * @brief Hands the graph as drawn to the open base material and compiles it
     */
    void compileGraph(void);

    /**
     * @brief Hands the graph as drawn to the open base material without compiling it
     */
    void storeGraph(void);

    /**
     * @brief The editor the graph's nodes and wires are drawn and changed in, while the panel is attached
     * @return The graph editor
     */
    PinGraphEditor &getGraphEditor(void) const;

    /**
     * @brief Where every node sits and which part of the canvas is in view
     * @return The layout
     */
    GraphCanvasLayout getCanvasLayout(void) const;

    /**
     * @brief Whether the open base material may be changed
     * @return True if the graph is shown without letting it be edited
     */
    bool isReadOnly(void) const { return m_readOnly; }

    /**
     * @brief The parameters the graph exposes to its instances
     * @return Every parameter, in the order they were added
     */
    const std::vector<Rapture::GraphParameter> &getParameters(void) const { return m_parameters; }

    /**
     * @brief Look up a parameter of the graph
     * @param parameterId The parameter
     * @return The parameter, or nullptr if the graph has none with that id
     */
    const Rapture::GraphParameter *findParameter(uint32_t parameterId) const;

    /**
     * @brief Adds a parameter under a name no other parameter uses
     * @param type The type of value it holds
     * @return The new parameter's id
     */
    uint32_t addParameter(Rapture::PinType type);

    /**
     * @brief Renames a parameter, refusing a name that is empty or another parameter's
     * @param parameterId The parameter
     * @param name The new name
     */
    void renameParameter(uint32_t parameterId, std::string_view name);

    /**
     * @brief Changes the type a parameter holds, resetting its default and dropping the wires its nodes no longer fit
     * @param parameterId The parameter
     * @param type The new type
     */
    void setParameterType(uint32_t parameterId, Rapture::PinType type);

    /**
     * @brief Sets the value a parameter holds until an instance overrides it
     * @param parameterId The parameter
     * @param value The default
     */
    void setParameterDefault(uint32_t parameterId, const Rapture::PinValue &value);

    /**
     * @brief Sets the range a parameter's value is held in, clamping its default into it
     * @param parameterId The parameter
     * @param min The lowest value, empty for no lower bound
     * @param max The highest value, empty for no upper bound
     */
    void setParameterRange(uint32_t parameterId, std::optional<Rapture::PinValue> min, std::optional<Rapture::PinValue> max);

    /**
     * @brief Sets whether instances may override a parameter
     * @param parameterId The parameter
     * @param locked True to keep instances from overriding it
     */
    void setParameterLocked(uint32_t parameterId, bool locked);

    /**
     * @brief Removes a parameter and every node reading it
     * @param parameterId The parameter
     */
    void removeParameter(uint32_t parameterId);

    /**
     * @brief Places a node reading a parameter under a point, when the point is over the canvas
     * @param parameterId The parameter the node reads
     * @param screenPoint The point in window coordinates
     */
    void dropParameterNode(uint32_t parameterId, Amethyst::vec2 screenPoint);

    /**
     * @brief Makes a parameter the selection in place of the selected nodes
     * @param parameterId The parameter, 0 for none
     */
    void selectParameter(uint32_t parameterId);

    /**
     * @brief The parameter shown as the selection
     * @return Its id, or 0 when no parameter is selected
     */
    uint32_t getSelectedParameter(void) const { return m_selectedParameterId; }

    /**
     * @brief Fired when a parameter is added, removed or changed
     * @return The signal
     */
    Rapture::EventSignal<void(void)> &onParametersChanged() { return m_onParametersChanged; }

    /**
     * @brief Fired when the parameter shown as the selection changes, carrying its id or 0 for none
     * @return The signal
     */
    Rapture::EventSignal<void(uint32_t)> &onParameterSelected() { return m_onParameterSelected; }

    /**
     * @brief Fired after a compile, carrying whether it succeeded
     * @return The signal
     */
    Rapture::EventSignal<void(bool)> &onCompiled() { return m_onCompiled; }

    /**
     * @brief Whether a node samples a texture asset that can be picked
     * @param nodeId The node
     * @return True for a node sampling a texture asset
     */
    bool samplesTextureAsset(uint32_t nodeId) const;

    /**
     * @brief The texture asset a node samples
     * @param nodeId The node
     * @return The texture's handle, or an invalid handle when it samples none
     */
    Rapture::AssetHandle getNodeTexture(uint32_t nodeId) const;

    /**
     * @brief Points a texture sampling node at a texture asset
     * @param nodeId The node
     * @param handle The texture asset to sample
     */
    void setNodeTexture(uint32_t nodeId, Rapture::AssetHandle handle);

  protected:
    void build(Amethyst::UIScope &scope) override;
    void onRootDestroyed() override;

  private:
    /**
     * @brief The texture a node samples and the preview showing it
     */
    struct NodeTexture {
        Rapture::Ref<Rapture::ATexture> texture;
        Amethyst::ImageLabel *preview = nullptr;
        Amethyst::AmTextureId previewImage = Amethyst::AM_INVALID_TEXTURE; // what the UI draws the texture by
        std::unique_ptr<Rapture::NoiseNodeTexture> noise; // set on a noise node
    };

    void setupBreadcrumb(void);

    /**
     * @brief Shows this panel's base material in the graph editor
     */
    void loadBaseMaterial(void);

    /**
     * @brief Adds a square preview to a node that samples a texture, doing nothing for any other node
     * @param nodeId The node
     */
    void addTexturePreview(uint32_t nodeId);

    /**
     * @brief Brings the texture a node samples in line with the node's values, generating it for a noise node
     * @param nodeId The node
     */
    void refreshNodeTexture(uint32_t nodeId);

    /**
     * @brief The value holding the texture asset picked on a node
     * @param nodeId A node sampling a texture asset
     * @return The value
     */
    Rapture::PinValue &findPickedTexture(uint32_t nodeId) const;

    /**
     * @brief Shows a texture in a node's preview
     * @param nodeId A node sampling a texture
     * @param texture The texture
     */
    void showNodeTexture(uint32_t nodeId, Rapture::Ref<Rapture::ATexture> texture);

    /**
     * @brief Drops the texture of a node, handing its preview image back to the UI
     * @param nodeId The node, doing nothing if it samples none
     */
    void releaseNodeTexture(uint32_t nodeId);
    void releaseAllNodeTextures(void);

    /**
     * @brief Records which parameter is shown as the selection, leaving the node selection as it is
     * @param parameterId The parameter, 0 for none
     */
    void setSelectedParameter(uint32_t parameterId);

    /**
     * @brief Look up a parameter to change
     * @param parameterId The parameter
     * @return The parameter, or nullptr if the graph has none with that id or is read-only
     */
    Rapture::GraphParameter *findEditableParameter(uint32_t parameterId);

    /**
     * @brief The graph as it is drawn, including nodes wired to nothing
     * @return The graph, without an output node when none is drawn
     */
    Rapture::MaterialGraph buildGraph(void) const;

  private:
    std::unique_ptr<PinGraphEditor> m_graphEditor;
    Rapture::EventConnection m_primaryNodeConn;
    std::unordered_map<uint32_t, NodeTexture> m_nodeTextures; // by node id

    Rapture::AssetHandle m_baseMaterialHandle = Rapture::INVALID_ASSET_HANDLE;
    Rapture::Ref<Rapture::AMaterial> m_baseMaterial;
    bool m_readOnly = false;

    std::vector<Rapture::GraphParameter> m_parameters;
    uint32_t m_nextParameterId = 1;
    uint32_t m_selectedParameterId = 0;
    Rapture::EventSignal<void(void)> m_onParametersChanged;
    Rapture::EventSignal<void(uint32_t)> m_onParameterSelected;
    Rapture::EventSignal<void(bool)> m_onCompiled;
};

#endif // RAPTURE__NODE_EDITOR_PANEL_H
