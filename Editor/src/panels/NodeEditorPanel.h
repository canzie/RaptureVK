#ifndef RAPTURE__NODE_EDITOR_PANEL_H
#define RAPTURE__NODE_EDITOR_PANEL_H

#include "panels/Panel.h"
#include "ui/GraphCanvasLayout.h"
#include "ui/GraphVisuals.h"

#include <amethyst/Amethyst.h>
#include <components/shape.h>
#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/assets/materials/graph/MaterialGraph.h>
#include <rapture/assets/materials/graph/MaterialGraphTypes.h>
#include <rapture/assets/textures/ATexture.h>
#include <rapture/core/events/EventSignal.h>
#include <rapture/core/utils/FreeList.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Rapture {
class AMaterial;
class NoiseNodeTexture;
} // namespace Rapture

class SearchField;

/**
 * @brief The material workspace's surface graph: nodes on a dotted canvas, wired pin to pin
 *
 * Right clicking the canvas opens a searchable list of the nodes that can be added there. Dragging from
 * a pin to another pin of the same type wires them, and an input holds at most one wire.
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
     * @brief One editable value row of a node: an unconnected input, a setting or a constant's value
     */
    struct NodeValueRow {
        std::string label;
        std::span<float> values;
        int32_t *integerValue = nullptr; // set in place of values for an integer pin
        bool connected = false;
        FieldBounds bounds = {};
    };

    /**
     * @brief Fired when the node shown as the selection changes, carrying its id or 0 for none
     * @return The signal
     */
    Rapture::EventSignal<void(uint32_t)> &onPrimaryNodeChanged() { return m_onPrimaryNodeChanged; }

    /**
     * @brief Fired when a node is added or removed, or its pins, wires or texture change, carrying the node's id
     * @return The signal
     */
    Rapture::EventSignal<void(uint32_t)> &onNodeEdited() { return m_onNodeEdited; }

    /**
     * @brief Fired when a value is edited in a node's own fields, carrying the node's id
     * @return The signal
     */
    Rapture::EventSignal<void(uint32_t)> &onNodeValuesChanged() { return m_onNodeValuesChanged; }

    /**
     * @brief Fired after a compile, carrying whether it succeeded and how many nodes the graph holds
     * @return The signal
     */
    Rapture::EventSignal<void(bool, size_t)> &onCompiled() { return m_onCompiled; }

    /**
     * @brief The node shown as the selection
     * @return Its id, or 0 when nothing is selected
     */
    uint32_t getPrimaryNode(void) const { return m_primaryNodeId; }

    /**
     * @brief How many nodes the graph holds
     * @return The node count
     */
    size_t getNodeCount(void) const { return m_nodes.size(); }

    /**
     * @brief The text in a node's header
     * @param nodeId The node
     * @return The node's title
     */
    std::string_view getNodeTitle(uint32_t nodeId) const;

    /**
     * @brief The category a node belongs to
     * @param nodeId The node
     * @return The node's category
     */
    uint32_t getNodeCategory(uint32_t nodeId) const;

    /**
     * @brief The name of the category a node belongs to
     * @param nodeId The node
     * @return The category's name
     */
    std::string_view getNodeCategoryName(uint32_t nodeId) const;

    /**
     * @brief The typed variants a node can switch between
     * @param nodeId The node
     * @return The variant labels, empty when the node has no variants
     */
    std::vector<std::string> getNodeVariantLabels(uint32_t nodeId) const;

    /**
     * @brief The label of the variant a node currently is
     * @param nodeId The node
     * @return The variant label, empty when the node has no variants
     */
    std::string_view getNodeVariantLabel(uint32_t nodeId) const;

    /**
     * @brief Switches a node to one of its typed variants
     * @param nodeId The node
     * @param variantIndex Index into the node's variant labels
     */
    void setNodeVariant(uint32_t nodeId, size_t variantIndex);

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

    /**
     * @brief The editable values a node holds, in the order its rows show them
     * @param nodeId The node
     * @return One row per input with a value and per setting, or the value of a constant
     */
    std::vector<NodeValueRow> getNodeValueRows(uint32_t nodeId);

    /**
     * @brief Shows values written from outside the graph in the node's own fields
     * @param nodeId The node whose values changed
     */
    void refreshNodeFields(uint32_t nodeId);

  protected:
    void build(Amethyst::UIScope &scope) override;
    void onRootDestroyed() override;

  private:
    static constexpr uint32_t INVALID_PIN = UINT32_MAX;

    /**
     * @brief A pin's socket and what it carries
     */
    struct PinView {
        Amethyst::Shape *socket = nullptr;
        uint32_t nodeId = 0;
        uint32_t slotIndex = 0;
        bool isOutput = false;
        Rapture::PinType type = Rapture::PinType::FLOAT;
        std::string name;
        std::unique_ptr<Rapture::PinValue> value;
        Amethyst::UIObject *inlineField = nullptr;
    };

    /**
     * @brief The texture a node samples and the preview showing it
     */
    struct TextureNodeData {
        Rapture::Ref<Rapture::ATexture> texture;
        Amethyst::ImageLabel *preview = nullptr;
        std::unique_ptr<Rapture::NoiseNodeTexture> noise; // set on a noise node
    };

    /**
     * @brief A node on the canvas: its frame, the body its rows stack in, and the pins it owns
     */
    struct NodeView {
        Amethyst::Frame *frame = nullptr;
        Amethyst::Frame *body = nullptr;
        std::string title;
        uint32_t category = 0;
        Rapture::NodeTypeId type = Rapture::INVALID_NODE_TYPE;
        std::vector<uint32_t> pinIds;
        std::vector<Rapture::PinValue> settings; // one per setting of the node's definition
        std::vector<Amethyst::UIObject *> rows;
        std::vector<Amethyst::UIObject *> valueFields;
        Amethyst::Frame *variantRow = nullptr;
        Amethyst::Dropdown *variantDropdown = nullptr;
        uint32_t nextRowOrder = 0;
        std::unique_ptr<TextureNodeData> textureData;
        Amethyst::TextLabel *titleLabel = nullptr;
        uint32_t parameterId = 0;
    };

    /**
     * @brief A connection from an output pin to an input pin, and the wire drawn between them
     */
    struct WireView {
        uint32_t srcPinId = 0;
        uint32_t dstPinId = 0;
        Amethyst::Spline *spline = nullptr;
    };

    /**
     * @brief A node the add node menu offers
     */
    struct AddNodeEntry {
        std::string_view name;
        uint32_t category;
        std::string_view description;
        Rapture::NodeTypeId type;
    };

    void setupCanvas(void);
    void setupCanvasOverlays(void);
    void setupAddNodeMenu(void);

    /**
     * @brief Lists every node the add node menu offers, one entry per operation
     */
    void collectAddNodeEntries(void);
    void setupNodeMenu(void);

    /**
     * @brief Loads this panel's base material into the canvas as a graph
     */
    void loadBaseMaterial(void);

    /**
     * @brief Stops every value field on the canvas from taking input
     */
    void lockValueFields(void);

    /**
     * @brief Replaces the text in a node's header
     * @param nodeId The node
     * @param title The new title
     */
    void setNodeTitle(uint32_t nodeId, std::string_view title);

    /**
     * @brief Places a node reading a parameter on the canvas
     * @param parameterId The parameter the node reads
     * @param canvasPos Where the node sits, in canvas space
     * @return The new node's id
     */
    uint32_t spawnParameterNode(uint32_t parameterId, Amethyst::vec2 canvasPos);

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
     * @brief Rebuilds the canvas from an authored graph
     * @param graph The source graph to reconstruct as editor nodes and wires
     * @param layout Where its nodes sit, any node it does not hold is laid out left to right
     */
    void loadGraph(const Rapture::MaterialGraph &graph, const GraphCanvasLayout &layout);

    /**
     * @brief Shows the values an authored node holds in its fields and preview
     * @param node The authored node, already on the canvas under its own id
     */
    void loadNodeValues(const Rapture::GraphNode &node);

    void onCanvasInputBegan(const Amethyst::InputObject &io);
    void onCanvasInputChanged(const Amethyst::InputObject &io);
    void onCanvasInputEnded(const Amethyst::InputObject &io);
    void onCanvasMouseWheel(const Amethyst::InputObject &io);

    /**
     * @brief Moves the view over the canvas, carrying the nodes and the dots under them
     * @param pan The content's offset from the canvas's top left
     */
    void setPan(Amethyst::vec2 pan);

    /**
     * @brief Sets how large the graph is drawn, keeping the content under a point of the canvas in place
     * @param canvasPoint The point to zoom around, relative to the canvas's top left
     * @param zoom The new zoom, clamped to the zoom range
     */
    void zoomAt(Amethyst::vec2 canvasPoint, float zoom);

    /**
     * @brief Spaces the two canvas dot layers for the current zoom, fading the fine layer out as it grows dense
     */
    void updateCanvasDotSpacing(void);

    /**
     * @brief Moves the view so every node sits in the middle of the canvas
     */
    void frameAllNodes(void);

    /**
     * @brief Opens the add node menu at a point on screen, adding the picked node there
     * @param screenPos Where the menu opens and the node is placed
     */
    void openAddNodeMenu(Amethyst::vec2 screenPos);

    /**
     * @brief Lists the nodes whose names match a search, grouped by category
     * @param search Text the node names are matched against, empty for every node
     */
    void fillAddNodeResults(std::string_view search);

    /**
     * @brief Adds the node an add node menu entry describes at the menu's point and closes the menu
     * @param entryIndex Index of the entry among those the menu offers
     */
    void addNodeFromEntry(size_t entryIndex);

    /**
     * @brief Takes an id no node of the graph uses
     * @return The id
     */
    uint32_t takeNodeId(void);

    /**
     * @brief Whether the graph has room for another node, warning when it does not
     * @return True if a node can be added
     */
    bool canAddNode(void) const;

    /**
     * @brief Builds a node's frame, header and the body its rows stack in
     * @param nodeId The new node's id
     * @param canvasPos The node's top left in content space
     * @param title The header text
     * @param category The category tinting the header
     */
    void createNodeShell(uint32_t nodeId, Amethyst::vec2 canvasPos, std::string_view title, uint32_t category);

    /**
     * @brief Spawns a graph node at a content space position
     * @param nodeId The new node's id
     * @param type The graph node type the node represents
     * @param canvasPos The node's top left in content space
     */
    void spawnNode(uint32_t nodeId, Rapture::NodeTypeId type, Amethyst::vec2 canvasPos);

    /**
     * @brief Fills a graph node's body with its pins, preview, settings and value fields for its current type
     * @param nodeId The node to fill
     */
    void buildNodeRows(uint32_t nodeId);

    /**
     * @brief Adds a row with the dropdown switching a node between its typed variants
     * @param nodeId The node
     */
    void addVariantRow(uint32_t nodeId);

    /**
     * @brief Adds one row per component of a constant's value, each a labelled field
     * @param nodeId The constant node
     */
    void addConstantRows(uint32_t nodeId);

    /**
     * @brief Adds a row holding a pin: its socket on the node's edge, its name, and an inline field for an unconnected value
     * @param nodeId The owning node
     * @param name The pin's name
     * @param type The type of value the pin carries
     * @param slotIndex The pin's index among the node's inputs or outputs
     * @param isOutput True for an output on the right edge, false for an input on the left
     * @param inputDef The definition of an input pin, giving the value it starts on and its range, nullptr for an output
     * @return The new pin's id
     */
    uint32_t addPinRow(uint32_t nodeId, std::string_view name, Rapture::PinType type, uint32_t slotIndex, bool isOutput,
                       const Rapture::PinDef *inputDef);

    /**
     * @brief Adds a square preview of the texture a node samples
     * @param nodeId The texture node
     * @return The preview image
     */
    Amethyst::ImageLabel *addTexturePreview(uint32_t nodeId);

    /**
     * @brief Adds a row with a labelled field for each setting of a node that is not a texture
     * @param nodeId The node
     */
    void addSettingRows(uint32_t nodeId);

    /**
     * @brief Adds the field editing a single number to the right side of a row
     * @param row The row
     * @param nodeId The node the value belongs to
     * @param type The type of the value, a number or a whole number
     * @param value The value the field edits, which must outlive it
     * @param min The lowest value it takes, empty for no lower bound
     * @param max The highest value it takes, empty for no upper bound
     * @return The field
     */
    Amethyst::UIObject *addNumberField(Amethyst::Frame &row, uint32_t nodeId, Rapture::PinType type, Rapture::PinValue &value,
                                       const std::optional<Rapture::PinValue> &min, const std::optional<Rapture::PinValue> &max);

    /**
     * @brief Adds an empty row to a node's body
     * @param nodeId The node
     * @param height The row's height
     * @return The row's frame
     */
    Amethyst::Frame *addNodeRow(uint32_t nodeId, float height);

    /**
     * @brief Regenerates the texture a noise node samples from its settings, doing nothing for any other node
     * @param nodeId The node
     */
    void regenerateNoise(uint32_t nodeId);

    /**
     * @brief Binds a texture node to a texture and shows it in its preview
     * @param nodeId The texture node
     * @param texture The texture the node samples
     */
    void setImageTexture(uint32_t nodeId, Rapture::Ref<Rapture::ATexture> texture);

    /**
     * @brief Switches a node to a different typed variant in place, keeping the wires that still fit
     * @param nodeId The node to retype
     * @param newType The variant to switch to
     */
    void changeNodeType(uint32_t nodeId, Rapture::NodeTypeId newType);

    void connectPins(uint32_t srcNode, uint32_t srcSlot, uint32_t dstNode, uint32_t dstSlot);
    bool isPinConnected(uint32_t pinId) const;

    /**
     * @brief The pin whose socket is under a point on screen
     * @param screenPos The point
     * @return The pin's id, or INVALID_PIN if no socket is close enough
     */
    uint32_t findPinAt(Amethyst::vec2 screenPos) const;

    /**
     * @brief Finds a node's pin by direction and slot index
     * @param nodeId The owning node
     * @param isOutput True to match an output pin, false for an input
     * @param slotIndex The pin's index within that direction
     * @return The pin's id, or INVALID_PIN if the node has no such pin
     */
    uint32_t findPin(uint32_t nodeId, bool isOutput, uint32_t slotIndex) const;

    bool canConnect(uint32_t a, uint32_t b) const;
    /**
     * @brief Starts dragging a wire from a pin, or picks up the wire already in a connected input
     * @param pinId The pressed pin
     * @param screenPos Where the press happened
     */
    void beginConnection(uint32_t pinId, Amethyst::vec2 screenPos);
    void updateConnectionDrag(Amethyst::vec2 screenPos);
    void finishConnection(Amethyst::vec2 screenPos);

    /**
     * @brief Creates a wire between an output and an input, replacing the input's existing wire
     * @param outPinId The output pin
     * @param inPinId The input pin
     */
    void createWire(uint32_t outPinId, uint32_t inPinId);

    /**
     * @brief Builds a wire curve whose ends follow two pin sockets
     * @param from The pin the wire leaves
     * @param to The pin the wire enters
     * @return The wire's curve
     */
    Amethyst::Spline *createWireCurve(uint32_t from, uint32_t to);

    /**
     * @brief Removes a wire's curve and refreshes the pins it joined
     * @param wire The wire to remove
     */
    void destroyWire(const WireView &wire);

    /**
     * @brief Shows a pin as connected or not, and its inline field only while it is not
     * @param pinId The pin
     */
    void applyPinState(uint32_t pinId);

    void destroyNodeRows(uint32_t nodeId);

    /**
     * @brief Sets which pin is highlighted as the target of the wire being dragged
     * @param pinId The pin, or INVALID_PIN to clear the highlight
     */
    void setHoverPin(uint32_t pinId);

    /**
     * @brief Makes a node the primary selection, optionally keeping the current selection
     * @param nodeId The node to select
     * @param additive True to add to the selection, false to replace it
     */
    void selectNode(uint32_t nodeId, bool additive);
    void clearSelection(void);

    /**
     * @brief Sets the node shown as the selection and tells whoever shows it
     * @param nodeId The node, or 0 for none
     */
    void setPrimaryNode(uint32_t nodeId);

    /**
     * @brief Opens the menu acting on a node, selecting it first if it is not already
     * @param nodeId The node the menu acts on
     * @param screenPos Where the menu opens
     */
    void showNodeMenu(uint32_t nodeId, Amethyst::vec2 screenPos);

    void deleteNode(uint32_t nodeId);
    void deleteSelection(void);
    void clearGraph(void);

    /**
     * @brief The graph as it is drawn, including nodes wired to nothing
     * @return The graph, without an output node when none is drawn
     */
    Rapture::MaterialGraph buildGraph(void) const;

    /**
     * @brief A node as it is drawn
     * @param nodeId The node
     * @return The node, with a value left unset where it is on its default
     */
    Rapture::GraphNode buildNode(uint32_t nodeId) const;

  private:
    const Rapture::NodeSet &m_nodeSet;

    Amethyst::Frame *m_canvas = nullptr;
    Amethyst::Frame *m_canvasFineDots = nullptr;
    Amethyst::Frame *m_canvasCoarseDots = nullptr;
    Amethyst::Frame *m_content = nullptr;
    Amethyst::Frame *m_wireLayer = nullptr;
    Amethyst::ContextMenu *m_nodeMenu = nullptr;

    Amethyst::Popup *m_addNodeMenu = nullptr;
    SearchField *m_addNodeSearch = nullptr;
    Amethyst::ScrollingFrame *m_addNodeResults = nullptr;
    std::vector<AddNodeEntry> m_addNodeEntries;
    std::vector<size_t> m_addNodeMatches;
    Amethyst::vec2 m_addNodeScreenPos{0.0f};

    Amethyst::EventConnection m_canvasBeganConn;
    Amethyst::EventConnection m_canvasMovedConn;
    Amethyst::EventConnection m_canvasEndedConn;
    Amethyst::EventConnection m_canvasWheelConn;

    bool m_panning = false;
    Amethyst::vec2 m_pan{0.0f};
    Amethyst::vec2 m_panLastMouse{0.0f};
    float m_zoom = 1.0f;
    Amethyst::vec2 m_canvasDotStep{0.0f};

    std::unordered_map<uint32_t, NodeView> m_nodes;
    Rapture::FreeList<PinView> m_pins;
    std::vector<WireView> m_connections;
    uint32_t m_nextNodeId = 1;

    bool m_connecting = false;
    uint32_t m_connectSrcPinId = 0;
    uint32_t m_hoverPinId = INVALID_PIN;
    Amethyst::Spline *m_dragWire = nullptr;

    std::unordered_set<uint32_t> m_selectedNodes;
    uint32_t m_primaryNodeId = 0;

    Rapture::Ref<Rapture::AMaterial> m_baseMaterial;
    bool m_readOnly = false;
    bool m_framePending = false;

    std::vector<Rapture::GraphParameter> m_parameters;
    uint32_t m_nextParameterId = 1;
    uint32_t m_selectedParameterId = 0;
    Rapture::EventSignal<void(void)> m_onParametersChanged;
    Rapture::EventSignal<void(uint32_t)> m_onParameterSelected;

    Rapture::EventSignal<void(uint32_t)> m_onPrimaryNodeChanged;
    Rapture::EventSignal<void(uint32_t)> m_onNodeEdited;
    Rapture::EventSignal<void(uint32_t)> m_onNodeValuesChanged;
    Rapture::EventSignal<void(bool, size_t)> m_onCompiled;

    Rapture::AssetHandle m_baseMaterialHandle = Rapture::INVALID_ASSET_HANDLE;
};

#endif // RAPTURE__NODE_EDITOR_PANEL_H
