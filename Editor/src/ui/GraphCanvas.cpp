#include "GraphCanvas.h"

#include "Icons.h"
#include "ui/ControlTooltip.h"
#include "ui/controls/IconButton.h"

#include <components/extensions/ui_drag_detector.h>
#include <components/extensions/ui_list_layout.h>
#include <components/spline.h>
#include <components/ui_scope.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

static constexpr float CANVAS_INSET = 6.0f;
static constexpr Amethyst::vec2 INITIAL_PAN = {40.0f, 40.0f};
static constexpr float MIN_ZOOM = 0.2f;
static constexpr float MAX_ZOOM = 2.5f;
static constexpr float WHEEL_ZOOM_STEP = 1.1f;
static constexpr float DOT_LAYER_RATIO = 4.0f;
static constexpr float DOT_FADED_OUT_SPACING = 8.0f;
static constexpr float DOT_FADED_IN_SPACING = 16.0f;
static constexpr float TOOLBAR_MARGIN = 12.0f;
static constexpr float TOOLBAR_HEIGHT = 30.0f;
static constexpr float TOOLBAR_PADDING = 2.0f;
static constexpr float TOOLBAR_GAP = 2.0f;
static constexpr float TOOLBAR_BUTTON_SIZE = 26.0f;
static constexpr float TOOLBAR_ICON_SIZE = 14.0f;
static constexpr int32_t TOOLBAR_Z_INDEX = 101;

static constexpr ControlTooltip FRAME_ALL_TOOLTIP = {.name = "Frame All",
                                                     .description = "Moves the view so every node is in sight"};

static void s_setGuiStateFlag(Amethyst::UIObject &object, uint16_t flag, bool on)
{
    const uint16_t state = object.getGuiState();
    object.setGuiState(on ? static_cast<uint16_t>(state | flag) : static_cast<uint16_t>(state & ~flag));
}

GraphCanvas::GraphCanvas(Amethyst::Frame &parent)
{
    setupLayers(parent);
    setupViewTools();
}

void GraphCanvas::setupLayers(Amethyst::Frame &parent)
{
    Amethyst::UIScope(parent).frame(
        {
            .classes = {"graph-canvas"},
            .base =
                {
                    .clipsDescendants = true,
                    .position = Amethyst::UDim2::fromOffset(CANVAS_INSET, CANVAS_INSET),
                    .size = Amethyst::UDim2(1.0f, -2.0f * CANVAS_INSET, 1.0f, -2.0f * CANVAS_INSET),
                },
        },
        [this](Amethyst::FrameScope &canvas) { m_canvas = &canvas.component; });
    m_canvas->consume(Amethyst::INTERACTION_CATEGORY_SCROLL);

    Amethyst::UIScope(*m_canvas)
        .frame(
            {
                .classes = {"graph-canvas-dots"},
                .base = {.size = Amethyst::UDim2::fromScale(1.0f, 1.0f)},
            },
            [this](Amethyst::FrameScope &dots) { m_coarseDots = &dots.component; })
        .frame(
            {
                .classes = {"graph-canvas-dots"},
                .base = {.size = Amethyst::UDim2::fromScale(1.0f, 1.0f)},
            },
            [this](Amethyst::FrameScope &dots) { m_fineDots = &dots.component; });
    m_coarseDots->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
    m_fineDots->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
    m_dotStep = m_fineDots->getBaseStyleProperties().backgroundStep;
    updateDotSpacing();

    Amethyst::UIScope(*m_canvas).frame(
        {
            .base = {.clipsDescendants = false, .size = Amethyst::UDim2::fromOffset(0.0f, 0.0f), .zIndex = 1},
            .style = {.backgroundTransparency = 1.0f},
        },
        [this](Amethyst::FrameScope &content) { m_content = &content.component; });
    m_content->ignore(Amethyst::INTERACTION_CATEGORY_ALL);

    // added first so the curves sit under every box
    Amethyst::UIScope(*m_content)
        .frame(
            {
                .base = {.clipsDescendants = false, .size = Amethyst::UDim2::fromOffset(0.0f, 0.0f)},
                .style = {.backgroundTransparency = 1.0f},
            },
            [this](Amethyst::FrameScope &curves) { m_curveLayer = &curves.component; });
    m_curveLayer->ignore(Amethyst::INTERACTION_CATEGORY_ALL);

    setPan(INITIAL_PAN);

    m_inputBeganConn = m_canvas->onInputBeganCb.connect([this](const Amethyst::InputObject &io) { onInputBegan(io); });
    m_inputChangedConn = m_canvas->onInputChangedCb.connect([this](const Amethyst::InputObject &io) { onInputChanged(io); });
    m_inputEndedConn = m_canvas->onInputEndedCb.connect([this](const Amethyst::InputObject &io) { onInputEnded(io); });
    m_mouseWheelConn = m_canvas->onMouseWheelCb.connect([this](const Amethyst::InputObject &io) { onMouseWheel(io); });
}

Amethyst::Frame &GraphCanvas::addToolbar(GraphToolbarCorner corner, float sidePadding)
{
    const bool right = corner == GraphToolbarCorner::TOP_RIGHT;
    Amethyst::Frame *added = nullptr;
    Amethyst::UIScope(*m_canvas).frame(
        {
            .classes = {"graph-toolbar"},
            .base =
                {
                    .anchorPoint = Amethyst::vec2(right ? 1.0f : 0.0f, 0.0f),
                    .automaticSize = Amethyst::AutomaticSize::X,
                    .padding = Amethyst::UDim4{.top = Amethyst::UDim::fromOffset(TOOLBAR_PADDING),
                                               .right = Amethyst::UDim::fromOffset(sidePadding),
                                               .bottom = Amethyst::UDim::fromOffset(TOOLBAR_PADDING),
                                               .left = Amethyst::UDim::fromOffset(sidePadding)},
                    .position =
                        Amethyst::UDim2(right ? 1.0f : 0.0f, right ? -TOOLBAR_MARGIN : TOOLBAR_MARGIN, 0.0f, TOOLBAR_MARGIN),
                    .size = Amethyst::UDim2::fromOffset(0.0f, TOOLBAR_HEIGHT),
                    .zIndex = TOOLBAR_Z_INDEX,
                },
        },
        [&added](Amethyst::FrameScope &toolbar) { added = &toolbar.component; });
    return *added;
}

void GraphCanvas::setupViewTools()
{
    Amethyst::Frame &viewTools = addToolbar(GraphToolbarCorner::TOP_RIGHT, TOOLBAR_PADDING);
    auto *tools = viewTools.addExtension<Amethyst::UIListLayout>();
    tools->fillDirection = Amethyst::FillDirection::FILL_HORIZONTAL;
    tools->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_CENTER_V;
    tools->innerPadding = Amethyst::UDim::fromOffset(TOOLBAR_GAP);

    auto *frameAll =
        viewTools.add<IconButton>(Icons::SVG_PERSPECTIVE, TOOLBAR_ICON_SIZE, std::vector<std::string>{"graph-toolbar-button"});
    frameAll->setBaseProperties({.size = Amethyst::UDim2::fromOffset(TOOLBAR_BUTTON_SIZE, TOOLBAR_BUTTON_SIZE)});
    frameAll->track(frameAll->onMouseButton1ClickCb.connect([this]() { frameAllBoxes(); }));
    ControlTooltip_attach(*frameAll, FRAME_ALL_TOOLTIP);
}

void GraphCanvas::onUpdate()
{
    if (!m_framePending || m_canvas->absoluteSize.x <= 0.0f) {
        return;
    }

    // the boxes take their size in the layout pass after they are built, so framing waits until every one has it
    for (const auto &[boxId, box] : m_boxes) {
        if (box->absoluteSize.y <= 0.0f) {
            return;
        }
    }
    m_framePending = false;
    frameAllBoxes();
}

void GraphCanvas::onInputBegan(const Amethyst::InputObject &io)
{
    const Amethyst::vec2 mouse(io.position.x, io.position.y);

    if (io.type == Amethyst::InputType::MOUSE_BUTTON_2) {
        if (onCanvasRightClicked) {
            onCanvasRightClicked(mouse);
        }
        return;
    }

    if (io.type == Amethyst::InputType::MOUSE_BUTTON_3) {
        m_panning = true;
        m_panLastMouse = mouse;
        if (auto *window = m_canvas->getWindow()) {
            window->captureMouse(m_canvas);
        }
        return;
    }

    if (io.type == Amethyst::InputType::MOUSE_BUTTON_1) {
        clearSelection();
    }
}

void GraphCanvas::onInputChanged(const Amethyst::InputObject &io)
{
    const Amethyst::vec2 mouse(io.position.x, io.position.y);

    if (m_panning) {
        setPan(m_pan + (mouse - m_panLastMouse));
        m_panLastMouse = mouse;
        return;
    }

    if (m_dragCurve != nullptr) {
        dragCurveTo(mouse);
    }
}

void GraphCanvas::onInputEnded(const Amethyst::InputObject &io)
{
    if (m_panning && io.type == Amethyst::InputType::MOUSE_BUTTON_3) {
        m_panning = false;
        if (auto *window = m_canvas->getWindow()) {
            window->releaseMouse(m_canvas);
        }
        return;
    }

    if (m_dragCurve != nullptr && io.type == Amethyst::InputType::MOUSE_BUTTON_1) {
        removeCurve(m_dragCurve);
        m_dragCurve = nullptr;
        if (auto *window = m_canvas->getWindow()) {
            window->releaseMouse(m_canvas);
        }
        if (onCurveDropped) {
            onCurveDropped(Amethyst::vec2(io.position.x, io.position.y));
        }
    }
}

void GraphCanvas::onMouseWheel(const Amethyst::InputObject &io)
{
    const float zoom = io.delta.z > 0.0f ? m_zoom * WHEEL_ZOOM_STEP : m_zoom / WHEEL_ZOOM_STEP;
    zoomAt(Amethyst::vec2(io.position.x, io.position.y) - m_canvas->absoluteContentPosition, zoom);
}

void GraphCanvas::setPan(Amethyst::vec2 pan)
{
    m_pan = pan;
    m_content->setBaseProperties({.position = Amethyst::UDim2::fromOffset(pan.x, pan.y)});
    m_fineDots->setBaseStyleProperties({.backgroundPosition = pan});
    m_coarseDots->setBaseStyleProperties({.backgroundPosition = pan});
}

void GraphCanvas::zoomAt(Amethyst::vec2 canvasPoint, float zoom)
{
    const float next = std::clamp(zoom, MIN_ZOOM, MAX_ZOOM);
    const Amethyst::vec2 pan = canvasPoint - (canvasPoint - m_pan) * (next / m_zoom);
    m_zoom = next;
    m_content->setBaseProperties({.scale = next});
    updateDotSpacing();
    setPan(pan);
}

void GraphCanvas::updateDotSpacing()
{
    // the fine layer's spacing is the zoomed step times a power of the ratio that keeps it at or above the faded out
    // spacing, so a dot of the coarse layer always sits on one of the fine layer
    const float zoomedStep = m_dotStep.x * m_zoom;
    const float level = std::ceil(std::log(DOT_FADED_OUT_SPACING / zoomedStep) / std::log(DOT_LAYER_RATIO));
    const float levelScale = std::pow(DOT_LAYER_RATIO, level);
    const float fineSpacing = zoomedStep * levelScale;
    const float fadeIn =
        std::clamp((fineSpacing - DOT_FADED_OUT_SPACING) / (DOT_FADED_IN_SPACING - DOT_FADED_OUT_SPACING), 0.0f, 1.0f);

    const Amethyst::vec2 fineStep = m_dotStep * (m_zoom * levelScale);
    m_fineDots->setBaseStyleProperties({.backgroundTransparency = 1.0f - fadeIn, .backgroundStep = fineStep});
    m_coarseDots->setBaseStyleProperties({.backgroundStep = fineStep * DOT_LAYER_RATIO});
}

void GraphCanvas::frameAllBoxes()
{
    if (m_boxes.empty()) {
        return;
    }

    Amethyst::vec2 lowest(std::numeric_limits<float>::max());
    Amethyst::vec2 highest(std::numeric_limits<float>::lowest());
    for (const auto &[boxId, box] : m_boxes) {
        const Amethyst::vec2 topLeft = box->getBaseProperties().position.offset;
        lowest = Amethyst::min(lowest, topLeft);
        highest = Amethyst::max(highest, topLeft + box->absoluteSize);
    }

    setPan(m_canvas->absoluteSize * 0.5f - (lowest + highest) * 0.5f * m_zoom);
}

void GraphCanvas::setView(const GraphCanvasLayout &layout)
{
    zoomAt(Amethyst::vec2(0.0f), layout.zoom);
    setPan(layout.pan);
}

GraphCanvasLayout GraphCanvas::getLayout() const
{
    GraphCanvasLayout layout;
    layout.pan = m_pan;
    layout.zoom = m_zoom;
    for (const auto &[boxId, box] : m_boxes) {
        layout.nodePositions[boxId] = box->getBaseProperties().position.offset;
    }
    return layout;
}

Amethyst::vec2 GraphCanvas::toCanvasPoint(Amethyst::vec2 screenPoint) const
{
    return m_content->toLayout(screenPoint) - m_content->absolutePosition;
}

bool GraphCanvas::containsScreenPoint(Amethyst::vec2 screenPoint) const
{
    const Amethyst::vec2 point = m_canvas->toLayout(screenPoint);
    const Amethyst::vec2 lowest = m_canvas->absolutePosition;
    const Amethyst::vec2 highest = lowest + m_canvas->absoluteSize;
    return point.x >= lowest.x && point.y >= lowest.y && point.x < highest.x && point.y < highest.y;
}

Amethyst::Frame &GraphCanvas::addBox(uint32_t boxId, Amethyst::vec2 position, float width)
{
    // what a box holds may straddle its edges, so it never clips
    Amethyst::Frame *box = nullptr;
    Amethyst::UIScope(*m_content)
        .frame(
            {
                .classes = {"graph-node"},
                .base =
                    {
                        .automaticSize = Amethyst::AutomaticSize::Y,
                        .clipsDescendants = false,
                        .position = Amethyst::UDim2::fromOffset(position.x, position.y),
                        .size = Amethyst::UDim2::fromOffset(width, 0.0f),
                        .zIndex = 1,
                    },
            },
            [&box](Amethyst::FrameScope &added) { box = &added.component; });
    auto *stack = box->addExtension<Amethyst::UIListLayout>();
    stack->fillDirection = Amethyst::FillDirection::FILL_VERTICAL;

    auto *drag = box->addExtension<Amethyst::UIDragDetector>();
    drag->mode = Amethyst::DragMode::FREE;

    box->track(box->onInputBeganCb.connect([this, boxId, box](const Amethyst::InputObject &io) {
        if (io.type == Amethyst::InputType::MOUSE_BUTTON_1) {
            selectBox(boxId, false);
        } else if (io.type == Amethyst::InputType::MOUSE_BUTTON_2 && onBoxRightClicked) {
            onBoxRightClicked(boxId, box->toScreen(Amethyst::vec2(io.position.x, io.position.y)));
        }
    }));

    m_boxes[boxId] = box;
    return *box;
}

void GraphCanvas::removeBox(uint32_t boxId)
{
    auto it = m_boxes.find(boxId);
    if (it == m_boxes.end()) {
        return;
    }
    m_content->removeChild(it->second);
    m_boxes.erase(it);
    m_selectedBoxes.erase(boxId);
    if (m_primaryBoxId == boxId) {
        setPrimaryBox(0);
    }
}

void GraphCanvas::selectBox(uint32_t boxId, bool additive)
{
    if (!additive) {
        clearSelection();
    }
    m_selectedBoxes.insert(boxId);
    s_setGuiStateFlag(*m_boxes.at(boxId), Amethyst::GUI_STATE_ACTIVE, true);
    setPrimaryBox(boxId);
}

void GraphCanvas::clearSelection()
{
    for (uint32_t boxId : m_selectedBoxes) {
        s_setGuiStateFlag(*m_boxes.at(boxId), Amethyst::GUI_STATE_ACTIVE, false);
    }
    m_selectedBoxes.clear();
    setPrimaryBox(0);
}

void GraphCanvas::setPrimaryBox(uint32_t boxId)
{
    if (m_primaryBoxId == boxId) {
        return;
    }
    m_primaryBoxId = boxId;
    if (onPrimaryBoxChanged) {
        onPrimaryBoxChanged(boxId);
    }
}

Amethyst::Spline *GraphCanvas::addCurveFrom(const GraphCurveEnd &from, const Amethyst::Color3 &color)
{
    auto *curve = m_curveLayer->add<Amethyst::Spline>();
    curve->addClass("graph-wire");
    curve->setSplineProperties({
        .type = Amethyst::CurveType::CUBIC,
        .color = Amethyst::Color4(color, 1.0f),
        .showKnots = false,
    });
    curve->setKnots(std::vector<Amethyst::vec2>(4, Amethyst::vec2(0.0f)));
    curve->attachKnot(0, from.anchor, Amethyst::vec2(0.5f));
    curve->attachKnot(1, from.anchor, Amethyst::vec2(0.5f), from.bend);
    return curve;
}

Amethyst::Spline *GraphCanvas::addCurve(const GraphCurveEnd &from, const GraphCurveEnd &to, const Amethyst::Color3 &color)
{
    Amethyst::Spline *curve = addCurveFrom(from, color);
    curve->attachKnot(2, to.anchor, Amethyst::vec2(0.5f), to.bend);
    curve->attachKnot(3, to.anchor, Amethyst::vec2(0.5f));
    return curve;
}

void GraphCanvas::removeCurve(Amethyst::Spline *curve)
{
    m_curveLayer->removeChild(curve);
}

void GraphCanvas::beginCurveDrag(const GraphCurveEnd &from, const Amethyst::Color3 &color, Amethyst::vec2 screenPoint)
{
    m_dragCurve = addCurveFrom(from, color);
    m_dragCurveBend = from.bend;
    dragCurveTo(screenPoint);

    if (auto *window = m_canvas->getWindow()) {
        window->captureMouse(m_canvas);
    }
}

void GraphCanvas::dragCurveTo(Amethyst::vec2 screenPoint)
{
    // the curve sits at the curve layer's origin, and has no layout of its own yet on the frame it is created
    const Amethyst::vec2 cursor = m_curveLayer->toLayout(screenPoint) - m_curveLayer->absolutePosition;
    // the first two knots follow the anchor, so only the mouse's end is placed here
    std::vector<Amethyst::vec2> knots = m_dragCurve->getKnots();
    knots[2] = cursor - m_dragCurveBend;
    knots[3] = cursor;
    m_dragCurve->setKnots(std::move(knots));

    if (onCurveDragged) {
        onCurveDragged(screenPoint);
    }
}
