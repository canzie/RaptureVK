#include "PinGraphEditor.h"

#include "ui/controls/SearchField.h"

#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/rp_assert.h>

#include <components/common.h>
#include <components/context_menu_item.h>
#include <components/drag.h>
#include <components/dropdown.h>
#include <components/extensions/ui_flex_item.h>
#include <components/extensions/ui_list_layout.h>
#include <components/popup.h>
#include <components/scrolling_frame.h>
#include <components/slider.h>
#include <components/text_button.h>
#include <components/text_label.h>
#include <components/ui_scope.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <functional>
#include <unordered_set>
#include <utility>

static constexpr float NODE_HEADER_HEIGHT = 28.0f;
static constexpr float NODE_HEADER_PADDING = 10.0f;
static constexpr float NODE_HEADER_GAP = 8.0f;
static constexpr float NODE_ICON_SIZE = 13.0f;
static constexpr float NODE_BODY_PADDING_TOP = 4.0f;
static constexpr float NODE_BODY_PADDING_BOTTOM = 6.0f;
static constexpr float NODE_ROW_HEIGHT = 22.0f;
static constexpr float NODE_VARIANT_ROW_HEIGHT = 28.0f;
static constexpr float NODE_ROW_INSET = 12.0f;
static constexpr float NODE_FIELD_INSET = 10.0f;
static constexpr float NODE_FIELD_WIDTH = 90.0f;
static constexpr float NODE_FIELD_HEIGHT = 18.0f;
static constexpr float NODE_AXIS_LABEL_WIDTH = 12.0f;
static constexpr float NODE_AXIS_FIELD_GAP = 6.0f;
static constexpr float NODE_AXIS_BAR_WIDTH = 3.0f;
static constexpr float PIN_SOCKET_SIZE = 12.0f;
static constexpr float PIN_SOCKET_TARGET_SIZE = 16.0f;
static constexpr float PIN_HIT_RADIUS = 11.0f;
static constexpr float WIRE_BEND = 70.0f;
static constexpr float ADD_MENU_WIDTH = 330.0f;
static constexpr float ADD_MENU_PADDING = 6.0f;
static constexpr float ADD_MENU_GAP = 4.0f;
static constexpr float ADD_MENU_SEARCH_HEIGHT = 26.0f;
static constexpr float ADD_MENU_LIST_HEIGHT = 320.0f;
static constexpr Amethyst::vec2 ADD_MENU_CURSOR_OFFSET = {6.0f, 6.0f};
static constexpr float ADD_SECTION_HEIGHT = 24.0f;
static constexpr float ADD_SECTION_PADDING = 6.0f;
static constexpr float ADD_ENTRY_HEIGHT = 28.0f;
static constexpr float ADD_ENTRY_PADDING = 8.0f;
static constexpr float ADD_ENTRY_GAP = 8.0f;
static constexpr float ADD_SWATCH_SIZE = 8.0f;
static constexpr std::array<const char *, 4> AXIS_NAMES = {"X", "Y", "Z", "W"};
static constexpr std::array<std::string_view, 3> AXIS_BAR_CLASSES = {"axis-bar-x", "axis-bar-y", "axis-bar-z"};

static bool s_containsIgnoringCase(std::string_view text, std::string_view search)
{
    if (search.empty()) {
        return true;
    }
    auto it = std::search(text.begin(), text.end(), search.begin(), search.end(), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
    return it != text.end();
}

static std::string s_upperCase(std::string_view text)
{
    std::string upper(text);
    for (char &c : upper) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return upper;
}

/**
 * @brief Every node feeding the output, each after all the nodes it feeds
 *
 * A wire closing a cycle is left out, since no order puts both of its ends after each other.
 */
static std::vector<uint32_t> s_orderFromOutput(uint32_t outputNodeId,
                                               const std::unordered_map<uint32_t, std::vector<uint32_t>> &sources)
{
    struct Visit {
        uint32_t nodeId;
        size_t nextSource;
    };
    std::vector<uint32_t> order;
    std::unordered_set<uint32_t> visited{outputNodeId};
    std::vector<Visit> stack{{outputNodeId, 0}};
    while (!stack.empty()) {
        Visit &visit = stack.back();
        auto it = sources.find(visit.nodeId);
        if (it == sources.end() || visit.nextSource >= it->second.size()) {
            order.push_back(visit.nodeId);
            stack.pop_back();
            continue;
        }
        const uint32_t source = it->second[visit.nextSource++];
        if (visited.insert(source).second) {
            stack.push_back({source, 0});
        }
    }
    std::reverse(order.begin(), order.end());
    return order;
}

// Longest distance of each node from the output along the connection graph, output at level 0. Nodes
// further from the output lay out further left, so a node used at several depths sits left of every consumer.
static std::unordered_map<uint32_t, int> s_computeLevels(const Rapture::NodeGraph &graph)
{
    std::unordered_map<uint32_t, std::vector<uint32_t>> sources;
    for (const Rapture::GraphConnection &connection : graph.connections) {
        sources[connection.dstNode].push_back(connection.srcNode);
    }

    const std::vector<uint32_t> order = s_orderFromOutput(graph.outputNodeId, sources);
    std::unordered_map<uint32_t, size_t> placeInOrder;
    for (size_t i = 0; i < order.size(); ++i) {
        placeInOrder[order[i]] = i;
    }

    std::unordered_map<uint32_t, int> level;
    for (size_t i = 0; i < order.size(); ++i) {
        const int next = level[order[i]] + 1;
        for (uint32_t source : sources[order[i]]) {
            if (placeInOrder.at(source) > i) {
                level[source] = std::max(level[source], next);
            }
        }
    }
    return level;
}

PinGraphEditor::PinGraphEditor(Amethyst::Frame &parent, const PinGraphEditorConfig &config)
    : m_nodeSet(config.nodeSet), m_categoryVisuals(config.categoryVisuals), m_readOnly(config.readOnly), m_canvas(parent)
{
    RP_ASSERT(m_categoryVisuals.size() == m_nodeSet.getCategoryNames().size(), "every category of the node set needs a visual");

    m_canvas.onCanvasRightClicked = [this](Amethyst::vec2 screenPoint) { openAddNodeMenu(screenPoint); };
    m_canvas.onBoxRightClicked = [this](uint32_t nodeId, Amethyst::vec2 screenPoint) { showNodeMenu(nodeId, screenPoint); };
    m_canvas.onPrimaryBoxChanged = [this](uint32_t nodeId) { m_onPrimaryNodeChanged.fire(nodeId); };
    m_canvas.onCurveDragged = [this](Amethyst::vec2 screenPoint) { updateConnectionDrag(screenPoint); };
    m_canvas.onCurveDropped = [this](Amethyst::vec2 screenPoint) { finishConnection(screenPoint); };

    setupAddNodeMenu(parent);
    m_nodeMenu = parent.add<Amethyst::ContextMenu>();
}

void PinGraphEditor::collectAddNodeEntries()
{
    for (const Rapture::NodeDefinition &def : m_nodeSet.getDefinitions()) {
        if (def.parameter) {
            continue;
        }
        if (!def.variants.empty() && def.variants.front() != def.type) {
            continue;
        }
        m_addNodeEntries.push_back({def.name, def.category, def.description, def.type});
    }
}

void PinGraphEditor::setupAddNodeMenu(Amethyst::Frame &parent)
{
    collectAddNodeEntries();

    Amethyst::UIScope(parent).popup(
        {
            .classes = {"graph-add-menu"},
            .base =
                {
                    .automaticSize = Amethyst::AutomaticSize::Y,
                    .padding = Amethyst::UDim4::fromOffset(ADD_MENU_PADDING),
                    .size = Amethyst::UDim2::fromOffset(ADD_MENU_WIDTH, 0.0f),
                },
        },
        [this](Amethyst::PopupScope &p) { m_addNodeMenu = &p.component; });
    auto *stack = m_addNodeMenu->addExtension<Amethyst::UIListLayout>();
    stack->fillDirection = Amethyst::FillDirection::FILL_VERTICAL;
    stack->innerPadding = Amethyst::UDim::fromOffset(ADD_MENU_GAP);

    m_addNodeSearch = m_addNodeMenu->add<SearchField>("Search nodes");
    m_addNodeSearch->setBaseProperties({.layoutOrder = 0, .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, ADD_MENU_SEARCH_HEIGHT)});
    m_addNodeSearch->setOnTextChanged([this](const std::string &text) { fillAddNodeResults(text); });
    m_addNodeSearch->setOnEnterPressed([this]() {
        if (!m_addNodeMatches.empty()) {
            addNodeFromEntry(m_addNodeMatches.front());
        }
    });

    Amethyst::UIScope(*m_addNodeMenu)
        .scrollingFrame(
            {
                .classes = {"graph-add-results"},
                .base = {.layoutOrder = 1, .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, ADD_MENU_LIST_HEIGHT)},
                .scroll =
                    {
                        .scrollAxis = Amethyst::ScrollAxis::Y,
                        .scrollBarVisibility = Amethyst::ScrollBarVisibility::AUTO,
                        .automaticCanvasSize = Amethyst::AutomaticSize::Y,
                    },
            },
            [this](Amethyst::ScrollingFrameScope &sf) { m_addNodeResults = &sf.component; });
    auto *rows = m_addNodeResults->addExtension<Amethyst::UIListLayout>();
    rows->fillDirection = Amethyst::FillDirection::FILL_VERTICAL;
}

void PinGraphEditor::lockValueFields()
{
    for (const auto &[nodeId, view] : m_nodes) {
        for (Amethyst::UIObject *field : view.valueFields) {
            field->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
        }
    }
}

void PinGraphEditor::loadGraph(const Rapture::NodeGraph &graph, const GraphCanvasLayout &layout)
{
    clearGraph();
    if (graph.nodes.empty()) {
        return;
    }

    static constexpr float COLUMN_SPACING = NODE_WIDTH + 90.0f;
    static constexpr float ROW_SPACING = 260.0f;

    std::unordered_map<uint32_t, int> level = s_computeLevels(graph);
    int maxLevel = 0;
    for (const auto &[id, lvl] : level) {
        maxLevel = std::max(maxLevel, lvl);
    }

    std::unordered_map<int, int> columnRows;
    for (const auto &node : graph.nodes) {
        auto lvlIt = level.find(node.id);
        int lvl = (lvlIt != level.end()) ? lvlIt->second : maxLevel + 1;
        int column = maxLevel - lvl;
        int row = columnRows[lvl]++;
        Amethyst::vec2 pos{static_cast<float>(column) * COLUMN_SPACING, static_cast<float>(row) * ROW_SPACING};
        if (auto saved = layout.nodePositions.find(node.id); saved != layout.nodePositions.end()) {
            pos = saved->second;
        }

        spawnNode(node.id, node.type, pos);
        if (const Rapture::GraphParameter *parameter = graph.findParameter(node.parameterId)) {
            setNodeParameter(node.id, parameter->id, parameter->name);
        }
        loadNodeValues(node);
    }

    for (const auto &connection : graph.connections) {
        connectPins(connection.srcNode, connection.srcPin, connection.dstNode, connection.dstPin);
    }
    if (m_readOnly) {
        lockValueFields();
    }
}

void PinGraphEditor::loadNodeValues(const Rapture::GraphNode &node)
{
    NodeView &view = m_nodes.at(node.id);
    for (uint32_t i = 0; i < node.inputValues.size(); ++i) {
        const uint32_t pinId = findPin(node.id, false, i);
        if (node.inputValues[i].has_value() && pinId != INVALID_PIN && m_pins[pinId].value != nullptr) {
            *m_pins[pinId].value = *node.inputValues[i];
        }
    }
    for (size_t i = 0; i < node.settingValues.size() && i < view.settings.size(); ++i) {
        if (node.settingValues[i].has_value()) {
            view.settings[i] = *node.settingValues[i];
        }
    }
    notifyNodeValuesSet(node.id);
}

void PinGraphEditor::openAddNodeMenu(Amethyst::vec2 screenPos)
{
    if (m_readOnly) {
        return;
    }
    m_addNodeScreenPos = screenPos;
    m_addNodeSearch->clear();
    fillAddNodeResults({});
    m_addNodeMenu->openAt(screenPos + ADD_MENU_CURSOR_OFFSET);
    m_addNodeSearch->focus();
}

void PinGraphEditor::fillAddNodeResults(std::string_view search)
{
    std::vector<std::unique_ptr<Amethyst::Instance>> previous;
    while (!m_addNodeResults->getChildren().empty()) {
        previous.push_back(m_addNodeResults->removeChild(m_addNodeResults->getChildren().back().get()));
    }
    m_addNodeMatches.clear();

    uint32_t order = 0;
    const std::vector<const char *> &categoryNames = m_nodeSet.getCategoryNames();
    for (uint32_t category = 0; category < categoryNames.size(); ++category) {
        bool sectionAdded = false;

        for (size_t index = 0; index < m_addNodeEntries.size(); ++index) {
            const AddNodeEntry &entry = m_addNodeEntries[index];
            if (entry.category != category || !s_containsIgnoringCase(entry.name, search)) {
                continue;
            }

            Amethyst::UIScope results(*m_addNodeResults);
            if (!sectionAdded) {
                sectionAdded = true;
                results.frame(
                    {
                        .classes = {"graph-add-section"},
                        .base =
                            {
                                .layoutOrder = order++,
                                .padding = Amethyst::UDim4{.right = Amethyst::UDim::fromOffset(ADD_SECTION_PADDING),
                                                           .left = Amethyst::UDim::fromOffset(ADD_SECTION_PADDING)},
                                .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, ADD_SECTION_HEIGHT),
                            },
                    },
                    [&categoryNames, category](Amethyst::FrameScope &section) {
                        section.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL);
                        auto *row = section.component.addExtension<Amethyst::UIListLayout>();
                        row->fillDirection = Amethyst::FillDirection::FILL_HORIZONTAL;
                        row->horizontalFlex = Amethyst::UiFlexAlignment::FILL;
                        row->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_CENTER_V;
                        row->innerPadding = Amethyst::UDim::fromOffset(ADD_ENTRY_GAP);
                        section.textLabel(
                            {
                                .classes = {"graph-add-section-title"},
                                .base = {.automaticSize = Amethyst::AutomaticSize::X,
                                         .layoutOrder = 0,
                                         .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
                                .label = s_upperCase(categoryNames[category]),
                            },
                            [](Amethyst::TextLabelScope &title) { title.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL); });
                        section.frame({.classes = {"graph-add-section-line"},
                                       .base = {.layoutOrder = 1, .size = Amethyst::UDim2::fromOffset(0.0f, 1.0f)}},
                                      [](Amethyst::FrameScope &line) {
                                          line.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL);
                                          line.component.addExtension<Amethyst::UIFlexItem>();
                                      });
                    });
            }

            const bool highlighted = m_addNodeMatches.empty();
            m_addNodeMatches.push_back(index);
            results.textButton(
                {
                    .classes = {"graph-add-entry"},
                    .base =
                        {
                            .layoutOrder = order++,
                            .padding = Amethyst::UDim4{.right = Amethyst::UDim::fromOffset(ADD_ENTRY_PADDING),
                                                       .left = Amethyst::UDim::fromOffset(ADD_ENTRY_PADDING)},
                            .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, ADD_ENTRY_HEIGHT),
                        },
                },
                [this, &entry, index, highlighted](Amethyst::TextButtonScope &button) {
                    if (highlighted) {
                        button.component.setGuiState(
                            static_cast<uint16_t>(button.component.getGuiState() | Amethyst::GUI_STATE_ACTIVE));
                    }
                    auto *row = button.component.addExtension<Amethyst::UIListLayout>();
                    row->fillDirection = Amethyst::FillDirection::FILL_HORIZONTAL;
                    row->horizontalFlex = Amethyst::UiFlexAlignment::FILL;
                    row->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_CENTER_V;
                    row->innerPadding = Amethyst::UDim::fromOffset(ADD_ENTRY_GAP);

                    button.frame({
                        .classes = {"graph-add-swatch"},
                        .base = {.layoutOrder = 0, .size = Amethyst::UDim2::fromOffset(ADD_SWATCH_SIZE, ADD_SWATCH_SIZE)},
                        .style = {.backgroundColor = m_categoryVisuals[entry.category].color},
                    });
                    button.textLabel({
                        .classes = {"graph-add-name"},
                        .base = {.automaticSize = Amethyst::AutomaticSize::X,
                                 .layoutOrder = 1,
                                 .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
                        .label = std::string(entry.name),
                    });
                    button.textLabel(
                        {
                            .classes = {"graph-add-description"},
                            .base = {.layoutOrder = 2, .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
                            .text = {.textTruncate = Amethyst::TextTruncate::ELLIPSIS},
                            .label = std::string(entry.description),
                        },
                        [](Amethyst::TextLabelScope &description) { description.component.addExtension<Amethyst::UIFlexItem>(); });
                    for (const auto &child : button.component.getChildren()) {
                        if (auto *object = child->asUiObject()) {
                            object->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
                        }
                    }

                    button.component.track(
                        button.component.onMouseButton1ClickCb.connect([this, index]() { addNodeFromEntry(index); }));
                });
        }
    }
}

void PinGraphEditor::addNodeFromEntry(size_t entryIndex)
{
    const uint32_t nodeId = addNode(m_addNodeEntries[entryIndex].type, m_canvas.toCanvasPoint(m_addNodeScreenPos));
    m_addNodeMenu->close();
    if (nodeId == Rapture::INVALID_GRAPH_NODE_ID) {
        return;
    }
    m_canvas.selectBox(nodeId, false);
    m_onNodeEdited.fire(nodeId);
}

uint32_t PinGraphEditor::addNode(Rapture::NodeTypeId type, Amethyst::vec2 canvasPos)
{
    if (!canAddNode()) {
        return Rapture::INVALID_GRAPH_NODE_ID;
    }
    const uint32_t nodeId = takeNodeId();
    spawnNode(nodeId, type, canvasPos);
    notifyNodeValuesSet(nodeId);
    return nodeId;
}

void PinGraphEditor::notifyNodeValuesSet(uint32_t nodeId)
{
    if (onNodeValuesSet) {
        onNodeValuesSet(nodeId);
    }
}

uint32_t PinGraphEditor::takeNodeId()
{
    while (m_nextNodeId == Rapture::INVALID_GRAPH_NODE_ID || m_nodes.contains(m_nextNodeId)) {
        ++m_nextNodeId;
    }
    return m_nextNodeId++;
}

bool PinGraphEditor::canAddNode() const
{
    if (m_nodes.size() >= Rapture::MAX_GRAPH_NODES) {
        RP_WARN("A graph holds at most {} nodes", Rapture::MAX_GRAPH_NODES);
        return false;
    }
    return true;
}

void PinGraphEditor::createNodeShell(uint32_t nodeId, Amethyst::vec2 canvasPos, std::string_view title, uint32_t category)
{
    NodeView &view = m_nodes[nodeId];
    view.title = std::string(title);
    view.category = category;

    view.frame = &m_canvas.addBox(nodeId, canvasPos, NODE_WIDTH);

    Amethyst::UIScope(*view.frame)
        .frame(
            {
                .classes = {"graph-node-header"},
                .base =
                    {
                        .clipsDescendants = true,
                        .layoutOrder = 0,
                        .padding = Amethyst::UDim4{.right = Amethyst::UDim::fromOffset(NODE_HEADER_PADDING),
                                                   .left = Amethyst::UDim::fromOffset(NODE_HEADER_PADDING)},
                        .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, NODE_HEADER_HEIGHT),
                    },
                .style = {.backgroundColor = m_categoryVisuals[category].headerFill},
            },
            [&](Amethyst::FrameScope &header) {
                header.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL);
                auto *row = header.component.addExtension<Amethyst::UIListLayout>();
                row->fillDirection = Amethyst::FillDirection::FILL_HORIZONTAL;
                row->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_CENTER_V;
                row->innerPadding = Amethyst::UDim::fromOffset(NODE_HEADER_GAP);

                header.imageLabel(
                    {
                        .classes = {"graph-node-icon"},
                        .base = {.layoutOrder = 0, .size = Amethyst::UDim2::fromOffset(NODE_ICON_SIZE, NODE_ICON_SIZE)},
                        .svg = m_categoryVisuals[category].iconSvg,
                    },
                    [](Amethyst::ImageLabelScope &icon) { icon.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL); });
                header.textLabel(
                    {
                        .classes = {"graph-node-title"},
                        .base = {.automaticSize = Amethyst::AutomaticSize::X,
                                 .layoutOrder = 1,
                                 .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
                        .label = std::string(title),
                    },
                    [&view](Amethyst::TextLabelScope &label) {
                        label.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL);
                        view.titleLabel = &label.component;
                    });
            });

    Amethyst::UIScope(*view.frame)
        .frame(
            {
                .base =
                    {
                        .automaticSize = Amethyst::AutomaticSize::Y,
                        .clipsDescendants = false,
                        .layoutOrder = 1,
                        .padding = Amethyst::UDim4{.top = Amethyst::UDim::fromOffset(NODE_BODY_PADDING_TOP),
                                                   .bottom = Amethyst::UDim::fromOffset(NODE_BODY_PADDING_BOTTOM)},
                        .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, 0.0f),
                    },
                .style = {.backgroundTransparency = 1.0f},
            },
            [&view](Amethyst::FrameScope &body) { view.body = &body.component; });
    view.body->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
    auto *rows = view.body->addExtension<Amethyst::UIListLayout>();
    rows->fillDirection = Amethyst::FillDirection::FILL_VERTICAL;
    rows->horizontalAlignment = Amethyst::HorizontalAlignment::ALIGN_CENTER_H;
}

void PinGraphEditor::spawnNode(uint32_t nodeId, Rapture::NodeTypeId type, Amethyst::vec2 canvasPos)
{
    const Rapture::NodeDefinition *def = m_nodeSet.findDefinition(type);
    if (def != nullptr) {
        createNodeShell(nodeId, canvasPos, def->name, def->category);
    } else {
        createNodeShell(nodeId, canvasPos, "Unknown Node", 0);
    }

    m_nodes[nodeId].type = type;
    if (def != nullptr && !def->variants.empty()) {
        addVariantRow(nodeId);
    }
    buildNodeRows(nodeId);
}

Amethyst::Frame *PinGraphEditor::addNodeRow(uint32_t nodeId, float height)
{
    NodeView &view = m_nodes[nodeId];
    Amethyst::Frame *row = nullptr;
    Amethyst::UIScope(*view.body)
        .frame(
            {
                .base =
                    {
                        .clipsDescendants = false,
                        .layoutOrder = view.nextRowOrder++,
                        .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, height),
                    },
                .style = {.backgroundTransparency = 1.0f},
            },
            [&row](Amethyst::FrameScope &f) { row = &f.component; });
    row->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
    view.rows.push_back(row);
    return row;
}

void PinGraphEditor::buildNodeRows(uint32_t nodeId)
{
    NodeView &view = m_nodes[nodeId];
    const Rapture::NodeDefinition *def = m_nodeSet.findDefinition(view.type);
    if (def == nullptr) {
        return;
    }

    uint32_t slot = 0;
    for (const auto &pin : def->outputs) {
        const std::string_view label = def->parameter ? PinType_name(pin.type) : std::string_view(pin.name);
        addPinRow(nodeId, label, pin.type, slot++, true, nullptr);
    }

    slot = 0;
    if (def->constant) {
        // a constant edits its value through its own fields, so its input has no socket
        for (const auto &pin : def->inputs) {
            PinView value;
            value.nodeId = nodeId;
            value.slotIndex = slot++;
            value.type = pin.type;
            value.name = pin.name;
            value.value = std::make_unique<Rapture::PinValue>(pin.defaultValue);
            view.pinIds.push_back(m_pins.insert(std::move(value)));
        }
        addConstantRows(nodeId);
    } else {
        for (const auto &pin : def->inputs) {
            addPinRow(nodeId, pin.name, pin.type, slot++, false, &pin);
        }
    }

    view.settings.clear();
    for (const Rapture::PinDef &setting : def->settings) {
        view.settings.push_back(setting.defaultValue);
    }
    if (onBuildNodeContent) {
        onBuildNodeContent(nodeId);
    }
    addSettingRows(nodeId);

    for (uint32_t pinId : view.pinIds) {
        applyPinState(pinId);
    }
}

void PinGraphEditor::addVariantRow(uint32_t nodeId)
{
    NodeView &view = m_nodes[nodeId];
    const std::vector<std::string> variantLabels = getNodeVariantLabels(nodeId);

    Amethyst::UIScope(*view.body)
        .frame(
            {
                .base = {.layoutOrder = view.nextRowOrder++, .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, NODE_VARIANT_ROW_HEIGHT)},
                .style = {.backgroundTransparency = 1.0f},
            },
            [&view](Amethyst::FrameScope &row) { view.variantRow = &row.component; });
    view.variantRow->ignore(Amethyst::INTERACTION_CATEGORY_ALL);

    Amethyst::UIScope(*view.variantRow)
        .dropdown(
            {
                .classes = {"property-input-field", "property-dropdown"},
                .base =
                    {
                        .anchorPoint = Amethyst::vec2(0.0f, 0.5f),
                        .position = Amethyst::UDim2(0.0f, NODE_FIELD_INSET, 0.5f, 0.0f),
                        .size = Amethyst::UDim2(1.0f, -2.0f * NODE_FIELD_INSET, 0.0f, NODE_VARIANT_ROW_HEIGHT - 6.0f),
                        .zIndex = 2,
                    },
            },
            [&view](Amethyst::DropdownScope &d) { view.variantDropdown = &d.component; });

    std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> items;
    for (size_t index = 0; index < variantLabels.size(); ++index) {
        items.push_back(Amethyst::makeActionItem(variantLabels[index], [this, nodeId, index]() { setNodeVariant(nodeId, index); }));
    }
    view.variantDropdown->setItems(std::move(items));
    view.variantDropdown->setText(std::string(getNodeVariantLabel(nodeId)));
}

void PinGraphEditor::addConstantRows(uint32_t nodeId)
{
    NodeView &view = m_nodes[nodeId];
    const Rapture::NodeDefinition *def = m_nodeSet.findDefinition(view.type);
    const uint32_t valuePinId = findPin(nodeId, false, 0);
    if (def == nullptr || def->outputs.empty() || valuePinId == INVALID_PIN) {
        return;
    }

    Rapture::PinValue *value = m_pins[valuePinId].value.get();
    const Rapture::PinType type = def->outputs[0].type;
    const bool wholeNumbers = type == Rapture::PinType::INT;
    const uint32_t components = Rapture::Graph_pinTypeComponents(type);
    const float fieldLeft = NODE_ROW_INSET + NODE_AXIS_LABEL_WIDTH + NODE_AXIS_FIELD_GAP;

    for (uint32_t c = 0; c < components; ++c) {
        Amethyst::Frame *row = addNodeRow(nodeId, NODE_ROW_HEIGHT);
        Amethyst::UIScope rowScope(*row);
        rowScope.textLabel(
            {
                .classes = {"graph-node-axis-label"},
                .base =
                    {
                        .position = Amethyst::UDim2::fromOffset(NODE_ROW_INSET, 0.0f),
                        .size = Amethyst::UDim2(0.0f, NODE_AXIS_LABEL_WIDTH, 1.0f, 0.0f),
                    },
                .label = AXIS_NAMES[c],
            },
            [](Amethyst::TextLabelScope &label) { label.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL); });

        const Amethyst::BasePropertiesArgs fieldPlacement = {
            .anchorPoint = Amethyst::vec2(0.0f, 0.5f),
            .position = Amethyst::UDim2(0.0f, fieldLeft, 0.5f, 0.0f),
            .size = Amethyst::UDim2(1.0f, -(fieldLeft + NODE_FIELD_INSET), 0.0f, NODE_FIELD_HEIGHT),
            .zIndex = 2,
        };
        if (wholeNumbers) {
            rowScope.dragInt({.classes = {"property-input-field", "graph-node-field"}, .base = fieldPlacement},
                             [this, &view, nodeId, value](Amethyst::DragIntScope &d) {
                                 d.component.valueI = &value->i;
                                 d.component.onValueChanged = [this, nodeId](int64_t) { m_onNodeValuesChanged.fire(nodeId); };
                                 view.valueFields.push_back(&d.component);
                             });
            continue;
        }

        rowScope.dragFloat(
            {
                .classes = {"property-input-field", "graph-node-field"},
                .base = fieldPlacement,
                .format = "%.3f",
                .speed = 0.01,
            },
            [this, &view, nodeId, value, c](Amethyst::DragFloatScope &d) {
                d.component.valueF = &value->v4[c];
                d.component.onValueChanged = [this, nodeId](double) { m_onNodeValuesChanged.fire(nodeId); };
                if (c < AXIS_BAR_CLASSES.size()) {
                    d.frame(
                        {
                            .classes = {std::string(AXIS_BAR_CLASSES[c])},
                            .base = {.size = Amethyst::UDim2(0.0f, NODE_AXIS_BAR_WIDTH, 1.0f, 0.0f)},
                        },
                        [](Amethyst::FrameScope &bar) { bar.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL); });
                }
                view.valueFields.push_back(&d.component);
            });
    }
}

Amethyst::UIObject *PinGraphEditor::addNumberField(Amethyst::Frame &row, uint32_t nodeId, Rapture::PinType type,
                                                   Rapture::PinValue &value, const std::optional<Rapture::PinValue> &min,
                                                   const std::optional<Rapture::PinValue> &max)
{
    const auto fireChanged = [this, nodeId]() {
        notifyNodeValuesSet(nodeId);
        m_onNodeValuesChanged.fire(nodeId);
    };

    Amethyst::UIObject *field = nullptr;
    if (type == Rapture::PinType::INT) {
        auto *drag = row.add<Amethyst::DragInt>();
        drag->setClasses({"property-input-field", "graph-node-field"});
        drag->valueI = &value.i;
        if (min.has_value()) {
            drag->min = min->i;
        }
        if (max.has_value()) {
            drag->max = max->i;
        }
        drag->onValueChanged = [fireChanged](int64_t) { fireChanged(); };
        field = drag;
    } else if (min.has_value() && max.has_value()) {
        auto *slider = row.add<Amethyst::SliderFloat>();
        slider->setClasses({"property-input-field", "property-slider", "graph-node-field"});
        slider->value = &value.v4[0];
        slider->min = min->f;
        slider->max = max->f;
        slider->setFormat("%.3f");
        slider->onValueChanged = [fireChanged](float) { fireChanged(); };
        field = slider;
    } else {
        auto *drag = row.add<Amethyst::DragFloat>();
        drag->setClasses({"property-input-field", "graph-node-field"});
        drag->valueF = &value.v4[0];
        drag->speed = 0.01;
        drag->setFormat("%.3f");
        if (min.has_value()) {
            drag->min = min->f;
        }
        if (max.has_value()) {
            drag->max = max->f;
        }
        drag->onValueChanged = [fireChanged](double) { fireChanged(); };
        field = drag;
    }
    field->setBaseProperties({
        .anchorPoint = Amethyst::vec2(1.0f, 0.5f),
        .position = Amethyst::UDim2(1.0f, -NODE_FIELD_INSET, 0.5f, 0.0f),
        .size = Amethyst::UDim2::fromOffset(NODE_FIELD_WIDTH, NODE_FIELD_HEIGHT),
        .zIndex = 2,
    });
    m_nodes[nodeId].valueFields.push_back(field);
    return field;
}

uint32_t PinGraphEditor::addPinRow(uint32_t nodeId, std::string_view name, Rapture::PinType type, uint32_t slotIndex, bool isOutput,
                                   const Rapture::PinDef *inputDef)
{
    Amethyst::Frame *row = addNodeRow(nodeId, NODE_ROW_HEIGHT);
    const float edge = isOutput ? 1.0f : 0.0f;

    auto *socket = row->add<Amethyst::Shape>(Amethyst::ShapeKind::CIRCLE);
    socket->addClass("graph-pin");
    socket->setBaseProperties({
        .anchorPoint = Amethyst::vec2(0.5f, 0.5f),
        .position = Amethyst::UDim2(edge, 0.0f, 0.5f, 0.0f),
        .size = Amethyst::UDim2::fromOffset(PIN_SOCKET_SIZE, PIN_SOCKET_SIZE),
        .zIndex = 2,
    });

    Amethyst::UIScope(*row).textLabel(
        {
            .classes = {"graph-node-pin-label"},
            .base =
                {
                    .anchorPoint = Amethyst::vec2(edge, 0.0f),
                    .automaticSize = Amethyst::AutomaticSize::X,
                    .position = Amethyst::UDim2(edge, isOutput ? -NODE_ROW_INSET : NODE_ROW_INSET, 0.0f, 0.0f),
                    .size = Amethyst::UDim2::fromScale(0.0f, 1.0f),
                },
            .label = std::string(name),
        },
        [](Amethyst::TextLabelScope &label) { label.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL); });

    PinView pin;
    pin.socket = socket;
    pin.nodeId = nodeId;
    pin.slotIndex = slotIndex;
    pin.isOutput = isOutput;
    pin.type = type;
    pin.name = std::string(name);
    if (!isOutput) {
        pin.value = std::make_unique<Rapture::PinValue>(inputDef != nullptr ? inputDef->defaultValue : Rapture::PinValue{});
    }

    // an input the node supplies itself shows no value, since the one it takes is not authored
    if (inputDef != nullptr && !inputDef->suppliedByNode && type != Rapture::PinType::TEXTURE &&
        Rapture::Graph_pinTypeComponents(type) == 1) {
        pin.inlineField = addNumberField(*row, nodeId, type, *pin.value, inputDef->min, inputDef->max);
    }

    const uint32_t pinId = m_pins.insert(std::move(pin));
    m_nodes[nodeId].pinIds.push_back(pinId);
    socket->track(socket->onInputBeganCb.connect([this, pinId, socket](const Amethyst::InputObject &io) {
        if (io.type == Amethyst::InputType::MOUSE_BUTTON_1) {
            beginConnection(pinId, socket->toScreen(Amethyst::vec2(io.position.x, io.position.y)));
        }
    }));
    return pinId;
}

void PinGraphEditor::addSettingRows(uint32_t nodeId)
{
    NodeView &view = m_nodes[nodeId];
    const std::vector<Rapture::PinDef> &settings = m_nodeSet.findDefinition(view.type)->settings;
    for (size_t i = 0; i < settings.size(); ++i) {
        const Rapture::PinDef &setting = settings[i];
        // TODO: rows for settings of more than one component, no node has one yet
        if (setting.type == Rapture::PinType::TEXTURE || Rapture::Graph_pinTypeComponents(setting.type) != 1) {
            continue;
        }
        Amethyst::Frame *row = addNodeRow(nodeId, NODE_ROW_HEIGHT);
        Amethyst::UIScope(*row).textLabel(
            {
                .classes = {"graph-node-pin-label"},
                .base =
                    {
                        .automaticSize = Amethyst::AutomaticSize::X,
                        .position = Amethyst::UDim2::fromOffset(NODE_ROW_INSET, 0.0f),
                        .size = Amethyst::UDim2::fromScale(0.0f, 1.0f),
                    },
                .label = setting.name,
            },
            [](Amethyst::TextLabelScope &label) { label.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL); });
        addNumberField(*row, nodeId, setting.type, view.settings[i], setting.min, setting.max);
    }
}

void PinGraphEditor::destroyNodeRows(uint32_t nodeId)
{
    NodeView &view = m_nodes[nodeId];
    for (uint32_t pinId : view.pinIds) {
        m_pins.remove(pinId);
    }
    view.pinIds.clear();
    view.valueFields.clear();
    for (Amethyst::UIObject *row : view.rows) {
        view.body->removeChild(row);
    }
    view.rows.clear();
}

void PinGraphEditor::changeNodeType(uint32_t nodeId, Rapture::NodeTypeId newType)
{
    NodeView &view = m_nodes[nodeId];
    if (view.type == newType) {
        return;
    }

    // where each wire touches this node, so it can be moved onto the rebuilt pins
    struct Touch {
        size_t wireIndex;
        bool isOutput;
        uint32_t slot;
        Rapture::PinType type;
        uint32_t farPin;
    };
    std::vector<Touch> touches;
    for (size_t i = 0; i < m_connections.size(); ++i) {
        const WireView &wire = m_connections[i];
        const PinView &src = m_pins[wire.srcPinId];
        const PinView &dst = m_pins[wire.dstPinId];
        if (src.nodeId == nodeId) {
            touches.push_back({i, true, src.slotIndex, src.type, wire.dstPinId});
        } else if (dst.nodeId == nodeId) {
            touches.push_back({i, false, dst.slotIndex, dst.type, wire.srcPinId});
        }
    }

    view.type = newType;
    destroyNodeRows(nodeId);
    buildNodeRows(nodeId);

    // a wire moves onto the same slot when it still carries the same type, and goes otherwise
    std::vector<size_t> dropped;
    std::vector<uint32_t> farPins;
    for (const Touch &touch : touches) {
        WireView &wire = m_connections[touch.wireIndex];
        m_canvas.removeCurve(wire.spline);
        wire.spline = nullptr;

        const uint32_t newPin = findPin(nodeId, touch.isOutput, touch.slot);
        if (newPin == INVALID_PIN || m_pins[newPin].type != touch.type) {
            dropped.push_back(touch.wireIndex);
            farPins.push_back(touch.farPin);
            continue;
        }
        if (touch.isOutput) {
            wire.srcPinId = newPin;
        } else {
            wire.dstPinId = newPin;
        }
        wire.spline = createWireCurve(wire.srcPinId, wire.dstPinId);
    }

    std::sort(dropped.begin(), dropped.end(), std::greater<size_t>());
    for (size_t index : dropped) {
        m_connections.erase(m_connections.begin() + static_cast<std::ptrdiff_t>(index));
    }
    for (uint32_t pinId : farPins) {
        applyPinState(pinId);
    }
    for (uint32_t pinId : view.pinIds) {
        applyPinState(pinId);
    }

    m_onNodeEdited.fire(nodeId);
}

void PinGraphEditor::connectPins(uint32_t srcNode, uint32_t srcSlot, uint32_t dstNode, uint32_t dstSlot)
{
    const uint32_t outPin = findPin(srcNode, true, srcSlot);
    const uint32_t inPin = findPin(dstNode, false, dstSlot);
    if (outPin == INVALID_PIN || inPin == INVALID_PIN) {
        return;
    }
    createWire(outPin, inPin);
}

bool PinGraphEditor::isPinConnected(uint32_t pinId) const
{
    return std::any_of(m_connections.begin(), m_connections.end(),
                       [pinId](const WireView &wire) { return wire.srcPinId == pinId || wire.dstPinId == pinId; });
}

uint32_t PinGraphEditor::findPinAt(Amethyst::vec2 screenPos) const
{
    uint32_t best = INVALID_PIN;
    float bestDistance = PIN_HIT_RADIUS * PIN_HIT_RADIUS;
    m_pins.forEach([&](uint32_t id, const PinView &pin) {
        if (pin.socket == nullptr) {
            return;
        }
        const Amethyst::vec2 offset =
            pin.socket->toScreen(pin.socket->absolutePosition + pin.socket->absoluteSize * 0.5f) - screenPos;
        const float distance = offset.x * offset.x + offset.y * offset.y;
        if (distance < bestDistance) {
            bestDistance = distance;
            best = id;
        }
    });
    return best;
}

uint32_t PinGraphEditor::findPin(uint32_t nodeId, bool isOutput, uint32_t slotIndex) const
{
    auto it = m_nodes.find(nodeId);
    if (it == m_nodes.end()) {
        return INVALID_PIN;
    }
    for (uint32_t pinId : it->second.pinIds) {
        const PinView &pin = m_pins[pinId];
        if (pin.isOutput == isOutput && pin.slotIndex == slotIndex) {
            return pinId;
        }
    }
    return INVALID_PIN;
}

bool PinGraphEditor::canConnect(uint32_t a, uint32_t b) const
{
    if (a == b || !m_pins.isLive(a) || !m_pins.isLive(b)) {
        return false;
    }
    const PinView &first = m_pins[a];
    const PinView &second = m_pins[b];
    return first.nodeId != second.nodeId && first.type == second.type && first.isOutput != second.isOutput;
}

void PinGraphEditor::beginConnection(uint32_t pinId, Amethyst::vec2 screenPos)
{
    if (m_readOnly) {
        return;
    }

    // dragging off a connected input picks its wire up, to drop it or move it onto another input
    if (!m_pins[pinId].isOutput) {
        auto wire =
            std::find_if(m_connections.begin(), m_connections.end(), [pinId](const WireView &w) { return w.dstPinId == pinId; });
        if (wire != m_connections.end()) {
            const uint32_t sourcePin = wire->srcPinId;
            m_canvas.removeCurve(wire->spline);
            m_connections.erase(wire);
            applyPinState(pinId);
            applyPinState(sourcePin);
            m_onNodeEdited.fire(m_pins[pinId].nodeId);
            pinId = sourcePin;
        }
    }

    m_connectSrcPinId = pinId;
    setHoverPin(INVALID_PIN);
    m_canvas.beginCurveDrag(getWireEnd(pinId), PinType_color(m_pins[pinId].type), screenPos);
}

void PinGraphEditor::updateConnectionDrag(Amethyst::vec2 screenPos)
{
    uint32_t target = findPinAt(screenPos);
    if (target != INVALID_PIN && !canConnect(m_connectSrcPinId, target)) {
        target = INVALID_PIN;
    }
    setHoverPin(target);
}

void PinGraphEditor::finishConnection(Amethyst::vec2 screenPos)
{
    const uint32_t target = findPinAt(screenPos);
    setHoverPin(INVALID_PIN);

    if (target != INVALID_PIN && canConnect(m_connectSrcPinId, target)) {
        const bool sourceIsOutput = m_pins[m_connectSrcPinId].isOutput;
        createWire(sourceIsOutput ? m_connectSrcPinId : target, sourceIsOutput ? target : m_connectSrcPinId);
        m_onNodeEdited.fire(m_pins[sourceIsOutput ? target : m_connectSrcPinId].nodeId);
    }
}

void PinGraphEditor::createWire(uint32_t outPinId, uint32_t inPinId)
{
    // an input holds at most one wire, so whatever fed it before is dropped
    std::vector<uint32_t> replacedSources;
    std::erase_if(m_connections, [&](const WireView &wire) {
        if (wire.dstPinId != inPinId) {
            return false;
        }
        m_canvas.removeCurve(wire.spline);
        replacedSources.push_back(wire.srcPinId);
        return true;
    });

    m_connections.push_back({.srcPinId = outPinId, .dstPinId = inPinId, .spline = createWireCurve(outPinId, inPinId)});

    for (uint32_t pinId : replacedSources) {
        applyPinState(pinId);
    }
    applyPinState(outPinId);
    applyPinState(inPinId);
}

Amethyst::Spline *PinGraphEditor::createWireCurve(uint32_t from, uint32_t to)
{
    return m_canvas.addCurve(getWireEnd(from), getWireEnd(to), PinType_color(m_pins[from].type));
}

GraphCurveEnd PinGraphEditor::getWireEnd(uint32_t pinId) const
{
    const PinView &pin = m_pins[pinId];
    return {.anchor = pin.socket, .bend = Amethyst::vec2(pin.isOutput ? WIRE_BEND : -WIRE_BEND, 0.0f)};
}

void PinGraphEditor::applyPinState(uint32_t pinId)
{
    PinView &pin = m_pins[pinId];
    const bool connected = isPinConnected(pinId);
    if (pin.socket != nullptr) {
        const Amethyst::Color3 color = PinType_color(pin.type);
        pin.socket->setBaseStyleProperties({
            .backgroundColor = color,
            .backgroundTransparency = connected ? 0.0f : 1.0f,
            .borderColor = color,
        });
    }
    if (pin.inlineField != nullptr) {
        pin.inlineField->setBaseProperties({.visible = !connected});
    }
}

void PinGraphEditor::setHoverPin(uint32_t pinId)
{
    if (pinId == m_hoverPinId) {
        return;
    }
    if (m_hoverPinId != INVALID_PIN && m_pins.isLive(m_hoverPinId)) {
        m_pins[m_hoverPinId].socket->setBaseProperties({.size = Amethyst::UDim2::fromOffset(PIN_SOCKET_SIZE, PIN_SOCKET_SIZE)});
    }
    if (pinId != INVALID_PIN) {
        m_pins[pinId].socket->setBaseProperties(
            {.size = Amethyst::UDim2::fromOffset(PIN_SOCKET_TARGET_SIZE, PIN_SOCKET_TARGET_SIZE)});
    }
    m_hoverPinId = pinId;
}

void PinGraphEditor::showNodeMenu(uint32_t nodeId, Amethyst::vec2 screenPos)
{
    if (m_readOnly) {
        return;
    }

    // right clicking a node outside the selection makes it what the menu acts on
    if (!m_canvas.getSelectedBoxes().contains(nodeId)) {
        m_canvas.selectBox(nodeId, false);
    }

    std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> items;
    items.push_back(Amethyst::makeActionItem("Delete", [this]() { deleteSelection(); }));
    m_nodeMenu->setItems(std::move(items));
    m_nodeMenu->showAt(screenPos);
}

void PinGraphEditor::deleteNode(uint32_t nodeId)
{
    auto it = m_nodes.find(nodeId);
    if (it == m_nodes.end()) {
        return;
    }

    std::vector<uint32_t> farPins;
    std::erase_if(m_connections, [&](const WireView &wire) {
        const bool srcTouches = m_pins[wire.srcPinId].nodeId == nodeId;
        const bool dstTouches = m_pins[wire.dstPinId].nodeId == nodeId;
        if (!srcTouches && !dstTouches) {
            return false;
        }
        farPins.push_back(srcTouches ? wire.dstPinId : wire.srcPinId);
        m_canvas.removeCurve(wire.spline);
        return true;
    });

    destroyNodeRows(nodeId);
    m_nodes.erase(it);
    if (onNodeRemoved) {
        onNodeRemoved(nodeId);
    }
    m_canvas.removeBox(nodeId);

    for (uint32_t pinId : farPins) {
        if (m_pins.isLive(pinId)) {
            applyPinState(pinId);
            m_onNodeEdited.fire(m_pins[pinId].nodeId);
        }
    }
}

void PinGraphEditor::deleteSelection()
{
    if (m_readOnly || m_canvas.getSelectedBoxes().empty()) {
        return;
    }
    const std::vector<uint32_t> targets(m_canvas.getSelectedBoxes().begin(), m_canvas.getSelectedBoxes().end());
    for (uint32_t nodeId : targets) {
        deleteNode(nodeId);
    }
    m_onNodeEdited.fire(0);
}

void PinGraphEditor::clearGraph()
{
    std::vector<uint32_t> ids;
    ids.reserve(m_nodes.size());
    for (const auto &[nodeId, view] : m_nodes) {
        ids.push_back(nodeId);
    }
    for (uint32_t nodeId : ids) {
        deleteNode(nodeId);
    }
    m_nextNodeId = 1;
}

std::string_view PinGraphEditor::getNodeTitle(uint32_t nodeId) const
{
    return m_nodes.at(nodeId).title;
}

uint32_t PinGraphEditor::getNodeCategory(uint32_t nodeId) const
{
    return m_nodes.at(nodeId).category;
}

std::string_view PinGraphEditor::getNodeCategoryName(uint32_t nodeId) const
{
    return m_nodeSet.getCategoryNames()[getNodeCategory(nodeId)];
}

std::vector<std::string> PinGraphEditor::getNodeVariantLabels(uint32_t nodeId) const
{
    std::vector<std::string> labels;
    const Rapture::NodeDefinition *def = m_nodeSet.findDefinition(m_nodes.at(nodeId).type);
    if (def == nullptr) {
        return labels;
    }
    for (Rapture::NodeTypeId variant : def->variants) {
        labels.push_back(m_nodeSet.findDefinition(variant)->variantLabel);
    }
    return labels;
}

std::string_view PinGraphEditor::getNodeVariantLabel(uint32_t nodeId) const
{
    const Rapture::NodeDefinition *def = m_nodeSet.findDefinition(m_nodes.at(nodeId).type);
    return def != nullptr ? std::string_view(def->variantLabel) : std::string_view();
}

void PinGraphEditor::setNodeVariant(uint32_t nodeId, size_t variantIndex)
{
    if (m_readOnly) {
        return;
    }
    const Rapture::NodeDefinition *def = m_nodeSet.findDefinition(m_nodes.at(nodeId).type);
    if (def == nullptr || variantIndex >= def->variants.size()) {
        return;
    }
    const Rapture::NodeTypeId variant = def->variants[variantIndex];
    changeNodeType(nodeId, variant);
    m_nodes[nodeId].variantDropdown->setText(m_nodeSet.findDefinition(variant)->variantLabel);
}

static PinGraphEditor::NodeValueRow s_makeValueRow(std::string label, Rapture::PinType type, Rapture::PinValue &value)
{
    PinGraphEditor::NodeValueRow row;
    row.label = std::move(label);
    if (type == Rapture::PinType::INT) {
        row.integerValue = &value.i;
    } else {
        row.values = std::span<float>(&value.v4[0], Rapture::Graph_pinTypeComponents(type));
    }
    return row;
}

std::vector<PinGraphEditor::NodeValueRow> PinGraphEditor::getNodeValueRows(uint32_t nodeId)
{
    std::vector<NodeValueRow> rows;
    NodeView &view = m_nodes.at(nodeId);
    const Rapture::NodeDefinition *def = m_nodeSet.findDefinition(view.type);
    const bool constant = def != nullptr && def->constant;
    for (uint32_t pinId : view.pinIds) {
        PinView &pin = m_pins[pinId];
        if (pin.isOutput || pin.value == nullptr || pin.type == Rapture::PinType::TEXTURE) {
            continue;
        }
        const Rapture::PinDef *inputDef =
            def != nullptr && pin.slotIndex < def->inputs.size() ? &def->inputs[pin.slotIndex] : nullptr;
        const bool connected = isPinConnected(pinId);
        if (inputDef != nullptr && inputDef->suppliedByNode && !connected) {
            continue;
        }
        NodeValueRow row = s_makeValueRow(constant ? std::string("Value") : pin.name, pin.type, *pin.value);
        row.connected = connected;
        row.bounds = inputDef != nullptr ? PinType_fieldBounds(pin.type, inputDef->min, inputDef->max) : FieldBounds{};
        rows.push_back(std::move(row));
    }
    for (size_t i = 0; i < view.settings.size(); ++i) {
        const Rapture::PinDef &setting = def->settings[i];
        if (setting.type == Rapture::PinType::TEXTURE) {
            continue;
        }
        NodeValueRow row = s_makeValueRow(setting.name, setting.type, view.settings[i]);
        row.bounds = PinType_fieldBounds(setting.type, setting.min, setting.max);
        rows.push_back(std::move(row));
    }
    return rows;
}

void PinGraphEditor::refreshNodeFields(uint32_t nodeId)
{
    for (Amethyst::UIObject *field : m_nodes.at(nodeId).valueFields) {
        field->markDirty();
    }
    notifyNodeValuesSet(nodeId);
}

Rapture::GraphNode PinGraphEditor::buildNode(uint32_t nodeId) const
{
    const NodeView &view = m_nodes.at(nodeId);
    Rapture::GraphNode node;
    node.id = nodeId;
    node.type = view.type;
    node.parameterId = view.parameterId;

    const Rapture::NodeDefinition *def = m_nodeSet.findDefinition(node.type);
    if (def == nullptr) {
        return node;
    }

    // a value still on its default is left unset, so it follows the default if the node's definition changes
    node.inputValues.resize(def->inputs.size());
    for (uint32_t i = 0; i < def->inputs.size(); ++i) {
        const uint32_t pinId = findPin(nodeId, false, i);
        if (pinId != INVALID_PIN && m_pins[pinId].value != nullptr &&
            !Rapture::Graph_pinValuesEqual(*m_pins[pinId].value, def->inputs[i].defaultValue, def->inputs[i].type)) {
            node.inputValues[i] = *m_pins[pinId].value;
        }
    }
    node.settingValues.resize(def->settings.size());
    for (size_t i = 0; i < def->settings.size(); ++i) {
        if (!Rapture::Graph_pinValuesEqual(view.settings[i], def->settings[i].defaultValue, def->settings[i].type)) {
            node.settingValues[i] = view.settings[i];
        }
    }
    return node;
}

void PinGraphEditor::setNodeTitle(uint32_t nodeId, std::string_view title)
{
    NodeView &view = m_nodes.at(nodeId);
    view.title = std::string(title);
    if (view.titleLabel != nullptr) {
        view.titleLabel->setText(view.title);
    }
}

Rapture::NodeGraph PinGraphEditor::buildGraph() const
{
    Rapture::NodeGraph graph;
    std::vector<uint32_t> nodeIds;
    nodeIds.reserve(m_nodes.size());
    for (const auto &[nodeId, view] : m_nodes) {
        nodeIds.push_back(nodeId);
    }
    std::sort(nodeIds.begin(), nodeIds.end());
    for (uint32_t nodeId : nodeIds) {
        graph.nodes.push_back(buildNode(nodeId));
    }

    for (const WireView &wire : m_connections) {
        const PinView &src = m_pins[wire.srcPinId];
        const PinView &dst = m_pins[wire.dstPinId];
        graph.connections.push_back(
            {.srcNode = src.nodeId, .srcPin = src.slotIndex, .dstNode = dst.nodeId, .dstPin = dst.slotIndex});
    }
    return graph;
}

Rapture::NodeTypeId PinGraphEditor::getNodeType(uint32_t nodeId) const
{
    return m_nodes.at(nodeId).type;
}

Rapture::PinValue *PinGraphEditor::findInputValue(uint32_t nodeId, uint32_t inputIndex)
{
    const uint32_t pinId = findPin(nodeId, false, inputIndex);
    return pinId != INVALID_PIN ? m_pins[pinId].value.get() : nullptr;
}

std::span<Rapture::PinValue> PinGraphEditor::getSettingValues(uint32_t nodeId)
{
    return m_nodes.at(nodeId).settings;
}

void PinGraphEditor::setNodeParameter(uint32_t nodeId, uint32_t parameterId, std::string_view parameterName)
{
    m_nodes.at(nodeId).parameterId = parameterId;
    setNodeTitle(nodeId, parameterName);
}

uint32_t PinGraphEditor::getNodeParameter(uint32_t nodeId) const
{
    auto it = m_nodes.find(nodeId);
    return it != m_nodes.end() ? it->second.parameterId : 0;
}

std::vector<uint32_t> PinGraphEditor::findNodesReadingParameter(uint32_t parameterId) const
{
    std::vector<uint32_t> readers;
    for (const auto &[nodeId, view] : m_nodes) {
        if (view.parameterId == parameterId) {
            readers.push_back(nodeId);
        }
    }
    return readers;
}
