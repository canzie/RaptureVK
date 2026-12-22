#ifndef RAPTURE__PIN_GRAPH_EDITOR_H
#define RAPTURE__PIN_GRAPH_EDITOR_H

#include "ui/GraphCanvas.h"
#include "ui/GraphVisuals.h"

#include <amethyst/Amethyst.h>
#include <components/shape.h>
#include <rapture/core/events/EventSignal.h>
#include <rapture/core/utils/FreeList.h>
#include <rapture/graph/NodeGraph.h>
#include <rapture/graph/NodeSet.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class SearchField;

struct PinGraphEditorConfig {
    const Rapture::NodeSet &nodeSet;
    std::span<const NodeCategoryVisual> categoryVisuals; // one per category of the node set
    bool readOnly;
};

/**
 * @brief Edits a graph built from any node set: nodes on a canvas, wired pin to pin
 *
 * Right clicking the canvas opens a searchable list of the nodes that can be added there. Dragging from
 * a pin to another pin of the same type wires them, and an input holds at most one wire.
 */
class PinGraphEditor {
  public:
    static constexpr float NODE_WIDTH = 190.0f;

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
     * @brief Builds an editor without nodes, filling a frame
     * @param parent The frame, which has to outlive every call made on the editor
     * @param config What the graph is built from
     */
    PinGraphEditor(Amethyst::Frame &parent, const PinGraphEditorConfig &config);

    PinGraphEditor(const PinGraphEditor &) = delete;
    PinGraphEditor &operator=(const PinGraphEditor &) = delete;

    /**
     * @brief The canvas the nodes are boxes on, by node id
     * @return The canvas
     */
    GraphCanvas &getCanvas(void) { return m_canvas; }

    /**
     * @brief Replaces what is drawn with an authored graph
     * @param graph The graph
     * @param layout Where its nodes sit, any node it does not hold is laid out left to right
     */
    void loadGraph(const Rapture::NodeGraph &graph, const GraphCanvasLayout &layout);

    /**
     * @brief The nodes and wires as they are drawn, including nodes wired to nothing
     * @return The graph, without a name, parameters or an output node
     */
    Rapture::NodeGraph buildGraph(void) const;

    /**
     * @brief Adds a node with every value on its default
     * @param type The node's type
     * @param canvasPos The node's top left on the canvas
     * @return The node's id, or INVALID_GRAPH_NODE_ID if the graph is full
     */
    uint32_t addNode(Rapture::NodeTypeId type, Amethyst::vec2 canvasPos);

    void deleteNode(uint32_t nodeId);

    /**
     * @brief Deletes every selected node, unless the graph is read only
     */
    void deleteSelection(void);

    /**
     * @brief Switches a node to a different typed variant in place, keeping the wires that still fit
     * @param nodeId The node to retype
     * @param newType The variant to switch to
     */
    void changeNodeType(uint32_t nodeId, Rapture::NodeTypeId newType);

    /**
     * @brief How many nodes the graph holds
     * @return The node count
     */
    size_t getNodeCount(void) const { return m_nodes.size(); }

    /**
     * @brief The node shown as the selection
     * @return Its id, or 0 when nothing is selected
     */
    uint32_t getPrimaryNode(void) const { return m_canvas.getPrimaryBox(); }

    /**
     * @brief The type of a node
     * @param nodeId The node
     * @return Its type within the node set
     */
    Rapture::NodeTypeId getNodeType(uint32_t nodeId) const;

    /**
     * @brief The text in a node's header
     * @param nodeId The node
     * @return The node's title
     */
    std::string_view getNodeTitle(uint32_t nodeId) const;

    /**
     * @brief Replaces the text in a node's header
     * @param nodeId The node
     * @param title The new title
     */
    void setNodeTitle(uint32_t nodeId, std::string_view title);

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
     * @brief Makes a node read a parameter, taking its name as the title
     * @param nodeId The node
     * @param parameterId The parameter
     * @param parameterName The parameter's name
     */
    void setNodeParameter(uint32_t nodeId, uint32_t parameterId, std::string_view parameterName);

    /**
     * @brief The parameter a node reads
     * @param nodeId The node
     * @return The parameter's id, or 0 if there is no such node or it reads none
     */
    uint32_t getNodeParameter(uint32_t nodeId) const;

    /**
     * @brief Finds the nodes reading a parameter
     * @param parameterId The parameter
     * @return Their ids
     */
    std::vector<uint32_t> findNodesReadingParameter(uint32_t parameterId) const;

    /**
     * @brief The value authored on an input
     * @param nodeId The node
     * @param inputIndex The input's index among the node's inputs
     * @return The value, or nullptr if the node has no such input
     */
    Rapture::PinValue *findInputValue(uint32_t nodeId, uint32_t inputIndex);

    /**
     * @brief The values of a node's settings
     * @param nodeId The node
     * @return One value per setting of the node's definition
     */
    std::span<Rapture::PinValue> getSettingValues(uint32_t nodeId);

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

    /**
     * @brief Adds an empty row to a node's body
     * @param nodeId The node
     * @param height The row's height
     * @return The row's frame
     */
    Amethyst::Frame *addNodeRow(uint32_t nodeId, float height);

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

  public:
    std::function<void(uint32_t nodeId)> onBuildNodeContent; // adds rows of the owner's own between a node's pins and settings
    std::function<void(uint32_t nodeId)> onNodeValuesSet;    // once a node is added or loaded, and on every change after
    std::function<void(uint32_t nodeId)> onNodeRemoved;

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

    void setupAddNodeMenu(Amethyst::Frame &parent);

    /**
     * @brief Lists every node the add node menu offers, one entry per operation
     */
    void collectAddNodeEntries(void);

    /**
     * @brief Stops every value field on the canvas from taking input
     */
    void lockValueFields(void);

    /**
     * @brief Shows the values an authored node holds in its fields and preview
     * @param node The authored node, already on the canvas under its own id
     */
    void loadNodeValues(const Rapture::GraphNode &node);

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

    void notifyNodeValuesSet(uint32_t nodeId);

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
     * @brief Where a wire touches a pin, running right out of an output and left out of an input
     * @param pinId The pin
     * @return The wire's end
     */
    GraphCurveEnd getWireEnd(uint32_t pinId) const;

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
     * @brief Opens the menu acting on a node, selecting it first if it is not already
     * @param nodeId The node the menu acts on
     * @param screenPos Where the menu opens
     */
    void showNodeMenu(uint32_t nodeId, Amethyst::vec2 screenPos);

    void clearGraph(void);

    /**
     * @brief A node as it is drawn
     * @param nodeId The node
     * @return The node, with a value left unset where it is on its default
     */
    Rapture::GraphNode buildNode(uint32_t nodeId) const;

  private:
    const Rapture::NodeSet &m_nodeSet;
    std::span<const NodeCategoryVisual> m_categoryVisuals;
    bool m_readOnly;

    GraphCanvas m_canvas;
    Amethyst::ContextMenu *m_nodeMenu = nullptr;

    Amethyst::Popup *m_addNodeMenu = nullptr;
    SearchField *m_addNodeSearch = nullptr;
    Amethyst::ScrollingFrame *m_addNodeResults = nullptr;
    std::vector<AddNodeEntry> m_addNodeEntries;
    std::vector<size_t> m_addNodeMatches;
    Amethyst::vec2 m_addNodeScreenPos{0.0f};

    std::unordered_map<uint32_t, NodeView> m_nodes;
    Rapture::FreeList<PinView> m_pins;
    std::vector<WireView> m_connections;
    uint32_t m_nextNodeId = 1;

    uint32_t m_connectSrcPinId = 0;
    uint32_t m_hoverPinId = INVALID_PIN;

    Rapture::EventSignal<void(uint32_t)> m_onPrimaryNodeChanged;
    Rapture::EventSignal<void(uint32_t)> m_onNodeEdited;
    Rapture::EventSignal<void(uint32_t)> m_onNodeValuesChanged;
};

#endif // RAPTURE__PIN_GRAPH_EDITOR_H
