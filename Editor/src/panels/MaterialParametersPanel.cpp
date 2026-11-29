#include "MaterialParametersPanel.h"

#include "Icons.h"
#include "panels/NodeEditorPanel.h"
#include "ui/ControlTooltip.h"
#include "ui/GraphVisuals.h"
#include "ui/controls/IconLabelButton.h"

#include <components/context_menu.h>
#include <components/context_menu_item.h>
#include <components/dropdown.h>
#include <components/extensions/ui_drag_detector.h>
#include <components/extensions/ui_list_layout.h>
#include <components/image_label.h>
#include <components/scrolling_frame.h>
#include <components/text_label.h>

#include <memory>
#include <vector>

static constexpr float ADD_BAR_HEIGHT = 40.0f;
static constexpr float ADD_BUTTON_HEIGHT = 26.0f;
static constexpr std::string_view ADD_BUTTON_CLASS = "generic-text-button";
static constexpr float LIST_PADDING = 6.0f;
static constexpr float ROW_HEIGHT = 30.0f;
static constexpr float ROW_GAP = 3.0f;
static constexpr float ROW_PADDING = 8.0f;
static constexpr float TYPE_DOT_SIZE = 8.0f;
static constexpr float TYPE_DOT_GAP = 8.0f;
static constexpr float TYPE_WIDTH = 96.0f;
static constexpr float TYPE_DROPDOWN_HEIGHT = 22.0f;
static constexpr float EMPTY_STATE_WIDTH = 220.0f;
static constexpr float EMPTY_STATE_ICON_SIZE = 28.0f;
static constexpr float EMPTY_STATE_GAP = 8.0f;

static constexpr ControlTooltip ADD_PARAMETER_TOOLTIP = {.name = "Add Parameter",
                                                         .description = "Adds a value instances can override, of the type picked"};

static void s_setGuiStateFlag(Amethyst::UIObject &object, uint16_t flag, bool on)
{
    const uint16_t state = object.getGuiState();
    object.setGuiState(on ? static_cast<uint16_t>(state | flag) : static_cast<uint16_t>(state & ~flag));
}

static std::vector<uint32_t> s_parameterIds(const std::vector<Rapture::GraphParameter> &parameters)
{
    std::vector<uint32_t> ids;
    ids.reserve(parameters.size());
    for (const Rapture::GraphParameter &parameter : parameters) {
        ids.push_back(parameter.id);
    }
    return ids;
}

MaterialParametersPanel::MaterialParametersPanel(const WorkspaceContext &context, NodeEditorPanel &graph)
    : Panel("Parameters", context), m_graph(graph)
{
    m_icon = Icons::SVG_TAG;
}

void MaterialParametersPanel::build(Amethyst::UIScope &scope)
{
    (void)scope;
    setupList();
    setupAddBar();

    m_parametersChangedConn = m_graph.onParametersChanged().connect([this]() { refreshRows(); });
    m_parameterSelectedConn = m_graph.onParameterSelected().connect([this](uint32_t parameterId) { showSelectedParameter(parameterId); });

    rebuildRows();
}

void MaterialParametersPanel::onRootDestroyed()
{
    m_addButton = nullptr;
    m_addMenu = nullptr;
    m_parameterMenu = nullptr;
    m_list = nullptr;
    m_rows.clear();
    m_shownParameterIds.clear();
}

void MaterialParametersPanel::setupList()
{
    const float listBottom = m_graph.isReadOnly() ? 0.0f : ADD_BAR_HEIGHT;
    Amethyst::UIScope(*m_root).scrollingFrame(
        {
            .classes = {"panel"},
            .base =
                {
                    .clipsDescendants = true,
                    .padding = Amethyst::UDim4{.top = Amethyst::UDim::fromOffset(LIST_PADDING),
                                               .right = Amethyst::UDim::fromOffset(LIST_PADDING),
                                               .bottom = Amethyst::UDim::fromOffset(LIST_PADDING),
                                               .left = Amethyst::UDim::fromOffset(LIST_PADDING)},
                    .size = Amethyst::UDim2(1.0f, 0.0f, 1.0f, -listBottom),
                },
            .scroll =
                {
                    .scrollAxis = Amethyst::ScrollAxis::Y,
                    .scrollBarVisibility = Amethyst::ScrollBarVisibility::AUTO,
                    .automaticCanvasSize = Amethyst::AutomaticSize::Y,
                },
        },
        [this](Amethyst::ScrollingFrameScope &sf) {
            sf.frame(
                {
                    .base = {.automaticSize = Amethyst::AutomaticSize::Y, .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, 0.0f)},
                    .style = {.backgroundTransparency = 1.0f},
                },
                [this](Amethyst::FrameScope &content) { m_list = &content.component; });
            auto *layout = m_list->addExtension<Amethyst::UIListLayout>();
            layout->fillDirection = Amethyst::FillDirection::FILL_VERTICAL;
            layout->innerPadding = Amethyst::UDim::fromOffset(ROW_GAP);
        });
}

void MaterialParametersPanel::setupAddBar()
{
    if (m_graph.isReadOnly()) {
        return;
    }
    m_parameterMenu = m_root->add<Amethyst::ContextMenu>();

    Amethyst::UIScope(*m_root).frame(
        {
            .classes = {"parameter-list-add-bar"},
            .base = {.anchorPoint = Amethyst::vec2(0.0f, 1.0f),
                     .position = Amethyst::UDim2::fromScale(0.0f, 1.0f),
                     .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, ADD_BAR_HEIGHT)},
        },
        [this](Amethyst::FrameScope &bar) {
            m_addButton = bar.component.add<IconLabelButton>(Icons::SVG_PLUS, "Add Parameter",
                                                             std::vector<std::string>{std::string(ADD_BUTTON_CLASS)});
            m_addButton->setBaseProperties({
                .anchorPoint = Amethyst::vec2(0.5f, 0.5f),
                .position = Amethyst::UDim2::fromScale(0.5f, 0.5f),
                .size = Amethyst::UDim2::fromOffset(0.0f, ADD_BUTTON_HEIGHT),
            });
            m_addButton->track(m_addButton->onMouseButton1ClickCb.connect([this]() { openAddParameterMenu(); }));
            ControlTooltip_attach(*m_addButton, ADD_PARAMETER_TOOLTIP);
        });

    m_addMenu = m_root->add<Amethyst::ContextMenu>();
}

void MaterialParametersPanel::refreshRows()
{
    const std::vector<Rapture::GraphParameter> &parameters = m_graph.getParameters();
    if (s_parameterIds(parameters) != m_shownParameterIds) {
        rebuildRows();
        return;
    }

    for (const Rapture::GraphParameter &parameter : parameters) {
        showParameterInRow(m_rows.at(parameter.id), parameter);
    }
}

void MaterialParametersPanel::rebuildRows()
{
    if (m_list == nullptr) {
        return;
    }

    m_list->removeAllChildren();
    m_rows.clear();

    const std::vector<Rapture::GraphParameter> &parameters = m_graph.getParameters();
    m_shownParameterIds = s_parameterIds(parameters);
    if (parameters.empty()) {
        buildEmptyState();
        return;
    }

    int32_t order = 0;
    for (const Rapture::GraphParameter &parameter : parameters) {
        addParameterRow(parameter, order++);
    }
    showSelectedParameter(m_graph.getSelectedParameter());
}

void MaterialParametersPanel::addParameterRow(const Rapture::GraphParameter &parameter, int32_t order)
{
    const uint32_t parameterId = parameter.id;
    const bool readOnly = m_graph.isReadOnly();
    ParameterRow &row = m_rows[parameterId];

    Amethyst::UIScope(*m_list).frame(
        {
            .classes = {"parameter-list-row"},
            .base = {.interactable = true, .layoutOrder = order, .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, ROW_HEIGHT)},
        },
        [&](Amethyst::FrameScope &frame) {
            row.frame = &frame.component;

            frame.frame(
                {
                    .classes = {"parameter-list-type-dot"},
                    .base = {.anchorPoint = Amethyst::vec2(0.0f, 0.5f),
                             .interactable = false,
                             .position = Amethyst::UDim2(0.0f, ROW_PADDING, 0.5f, 0.0f),
                             .size = Amethyst::UDim2::fromOffset(TYPE_DOT_SIZE, TYPE_DOT_SIZE)},
                },
                [&row](Amethyst::FrameScope &dot) { row.typeDot = &dot.component; });

            const float nameLeft = ROW_PADDING + TYPE_DOT_SIZE + TYPE_DOT_GAP;
            frame.textLabel(
                {
                    .classes = {"parameter-list-name"},
                    .base = {.interactable = false,
                             .position = Amethyst::UDim2::fromOffset(nameLeft, 0.0f),
                             .size = Amethyst::UDim2(1.0f, -(nameLeft + TYPE_WIDTH + ROW_PADDING), 1.0f, 0.0f)},
                    .text = {.textTruncate = Amethyst::TextTruncate::ELLIPSIS},
                },
                [&row](Amethyst::TextLabelScope &label) { row.name = &label.component; });

            if (readOnly) {
                frame.textLabel(
                    {
                        .classes = {"parameter-list-type"},
                        .base = {.anchorPoint = Amethyst::vec2(1.0f, 0.0f),
                                 .interactable = false,
                                 .position = Amethyst::UDim2(1.0f, -ROW_PADDING, 0.0f, 0.0f),
                                 .size = Amethyst::UDim2(0.0f, TYPE_WIDTH, 1.0f, 0.0f)},
                        .text = {.textXAlignment = Amethyst::TextXAlignment::RIGHT},
                    },
                    [&row](Amethyst::TextLabelScope &label) { row.typeLabel = &label.component; });
                return;
            }

            // the type is a dropdown of its own, so pressing it changes the type rather than dragging the parameter
            frame.dropdown(
                {
                    .classes = {"property-input-field", "property-dropdown"},
                    .base = {.anchorPoint = Amethyst::vec2(1.0f, 0.5f),
                             .position = Amethyst::UDim2(1.0f, -(ROW_PADDING * 0.5f), 0.5f, 0.0f),
                             .size = Amethyst::UDim2::fromOffset(TYPE_WIDTH, TYPE_DROPDOWN_HEIGHT)},
                    .text = {.textXAlignment = Amethyst::TextXAlignment::LEFT, .textYAlignment = Amethyst::TextYAlignment::CENTER},
                },
                [&](Amethyst::DropdownScope &dropdown) {
                    row.typeDropdown = &dropdown.component;
                    for (Rapture::PinType type : PIN_TYPES) {
                        dropdown.action(std::string(PinType_name(type)),
                                        [this, parameterId, type]() { m_graph.setParameterType(parameterId, type); });
                    }
                });
        });

    showParameterInRow(row, parameter);

    Amethyst::Frame *frame = row.frame;
    frame->track(frame->onHoverChanged.connect([frame](bool hovered) { s_setGuiStateFlag(*frame, Amethyst::GUI_STATE_HOVERED, hovered); }));

    auto *drag = frame->addExtension<Amethyst::UIDragDetector>();
    drag->mode = Amethyst::DragMode::NONE;
    drag->onDragStart = [this, parameterId](Amethyst::vec2 startPos) {
        (void)startPos;
        m_graph.selectParameter(parameterId);
    };
    drag->onDragEnd = [this, parameterId](Amethyst::vec2 endPos) { m_graph.dropParameterNode(parameterId, endPos); };

    if (!readOnly) {
        frame->track(frame->onInputBeganCb.connect([this, parameterId, frame](const Amethyst::InputObject &io) {
            if (io.type == Amethyst::InputType::MOUSE_BUTTON_2) {
                m_graph.selectParameter(parameterId);
                openParameterMenu(parameterId, frame->toScreen(Amethyst::vec2(io.position.x, io.position.y)));
            }
        }));
    }
}

void MaterialParametersPanel::showParameterInRow(ParameterRow &row, const Rapture::GraphParameter &parameter)
{
    row.typeDot->setBaseStyleProperties({.backgroundColor = PinType_color(parameter.type)});
    row.name->setText(parameter.name);
    const std::string typeName(PinType_name(parameter.type));
    if (row.typeDropdown != nullptr) {
        row.typeDropdown->setText(typeName);
    }
    if (row.typeLabel != nullptr) {
        row.typeLabel->setText(typeName);
    }
}

void MaterialParametersPanel::showSelectedParameter(uint32_t parameterId)
{
    for (const auto &[rowParameterId, row] : m_rows) {
        s_setGuiStateFlag(*row.frame, Amethyst::GUI_STATE_ACTIVE, rowParameterId == parameterId);
    }
}

void MaterialParametersPanel::buildEmptyState()
{
    const std::string_view hint = m_graph.isReadOnly() ? "This base material exposes no values to its instances."
                                                       : "A parameter is a value instances can override. Add one, then drag it onto the graph to use it.";

    Amethyst::UIScope(*m_list).frame(
        {
            .base = {.automaticSize = Amethyst::AutomaticSize::Y,
                     .interactable = false,
                     .padding = Amethyst::UDim4{.top = Amethyst::UDim::fromOffset(ROW_HEIGHT)},
                     .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, 0.0f)},
            .style = {.backgroundTransparency = 1.0f},
        },
        [&](Amethyst::FrameScope &state) {
            auto *layout = state.component.addExtension<Amethyst::UIListLayout>();
            layout->fillDirection = Amethyst::FillDirection::FILL_VERTICAL;
            layout->horizontalAlignment = Amethyst::HorizontalAlignment::ALIGN_CENTER_H;
            layout->innerPadding = Amethyst::UDim::fromOffset(EMPTY_STATE_GAP);

            state.imageLabel({
                .classes = {"parameter-list-empty-icon"},
                .base = {.interactable = false, .layoutOrder = 0, .size = Amethyst::UDim2::fromOffset(EMPTY_STATE_ICON_SIZE, EMPTY_STATE_ICON_SIZE)},
                .svg = Icons::SVG_TAG,
            });
            state.textLabel({
                .classes = {"parameter-list-empty-title"},
                .base = {.interactable = false, .layoutOrder = 1, .size = Amethyst::UDim2::fromOffset(EMPTY_STATE_WIDTH, ROW_HEIGHT * 0.75f)},
                .label = "No parameters",
            });
            state.textLabel({
                .classes = {"parameter-list-empty-hint"},
                .base = {.automaticSize = Amethyst::AutomaticSize::Y,
                         .interactable = false,
                         .layoutOrder = 2,
                         .size = Amethyst::UDim2::fromOffset(EMPTY_STATE_WIDTH, 0.0f)},
                .text = {.textWrapped = true},
                .label = std::string(hint),
            });
        });
}

void MaterialParametersPanel::openParameterMenu(uint32_t parameterId, Amethyst::vec2 screenPoint)
{
    std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> items;
    items.push_back(Amethyst::makeActionItem("Delete", [this, parameterId]() { m_graph.removeParameter(parameterId); }));
    m_parameterMenu->setItems(std::move(items));
    m_parameterMenu->showAt(screenPoint);
}

void MaterialParametersPanel::openAddParameterMenu()
{
    std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> items;
    for (Rapture::PinType type : PIN_TYPES) {
        items.push_back(Amethyst::makeActionItem(std::string(PinType_name(type)), [this, type]() { m_graph.addParameter(type); }));
    }
    m_addMenu->setItems(std::move(items));
    m_addMenu->showAt(m_addButton->toScreen(m_addButton->absolutePosition));
}
