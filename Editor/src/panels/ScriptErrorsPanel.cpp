#include "ScriptErrorsPanel.h"

#include "Icons.h"

#include <rapture/assets/asset_manager/AssetManager.h>

#include <components/extensions/ui_flex_item.h>
#include <components/extensions/ui_list_layout.h>
#include <components/scrolling_frame.h>
#include <components/text_button.h>
#include <components/text_label.h>

#include <string>

static constexpr float LIST_PADDING = 8.0f;
static constexpr float ROW_HEIGHT = 26.0f;
static constexpr float ROW_PADDING = 12.0f;
static constexpr float ROW_GAP = 10.0f;
static constexpr float DOT_SIZE = 8.0f;

static constexpr std::string_view ROW_CLASS = "script-error-row";
static constexpr std::string_view DOT_CLASS = "code-view-error-dot";
static constexpr std::string_view MESSAGE_CLASS = "script-error-message";
static constexpr std::string_view LOCATION_CLASS = "output-source";

ScriptErrorsPanel::ScriptErrorsPanel(const WorkspaceContext &context) : Panel("Problems", context)
{
    m_icon = Icons::SVG_EXCLAMATION_CIRCLE;
}

void ScriptErrorsPanel::onRootDestroyed()
{
    m_rows = nullptr;
}

void ScriptErrorsPanel::build(Amethyst::UIScope &scope)
{
    scope.scrollingFrame(
        {
            .classes = {"panel"},
            .base = {.clipsDescendants = true,
                     .padding = Amethyst::UDim4{.top = Amethyst::UDim::fromOffset(LIST_PADDING),
                                                .bottom = Amethyst::UDim::fromOffset(LIST_PADDING)},
                     .size = Amethyst::UDim2::fromScale(1.0f, 1.0f)},
            .scroll = {.scrollAxis = Amethyst::ScrollAxis::Y,
                       .scrollBarVisibility = Amethyst::ScrollBarVisibility::AUTO,
                       .automaticCanvasSize = Amethyst::AutomaticSize::Y},
        },
        [this](Amethyst::ScrollingFrameScope &list) {
            list.frame(
                {
                    .base = {.automaticSize = Amethyst::AutomaticSize::Y, .size = Amethyst::UDim2::fromScale(1.0f, 0.0f)},
                    .style = {.backgroundTransparency = 1.0f},
                },
                [this](Amethyst::FrameScope &rows) { m_rows = &rows.component; });
        });
    m_rows->addExtension<Amethyst::UIListLayout>();
}

void ScriptErrorsPanel::showErrors(const std::vector<ScriptError> &errors)
{
    if (m_rows == nullptr) {
        return;
    }

    m_rows->removeAllChildren();
    uint32_t layoutOrder = 0;
    for (const ScriptError &error : errors) {
        addRow(error, layoutOrder++);
    }

    rename(errors.empty() ? "Problems" : "Problems (" + std::to_string(errors.size()) + ")");
}

void ScriptErrorsPanel::addRow(const ScriptError &error, uint32_t layoutOrder)
{
    std::string location = Rapture::AssetManager::getAssetMetadata(error.script).getSourcePath().filename().string();
    if (error.line > 0) {
        location += ":" + std::to_string(error.line);
    }

    Amethyst::UIScope(*m_rows).textButton(
        {
            .classes = {std::string(ROW_CLASS)},
            .base = {.layoutOrder = layoutOrder,
                     .padding = Amethyst::UDim4{.right = Amethyst::UDim::fromOffset(ROW_PADDING),
                                                .left = Amethyst::UDim::fromOffset(ROW_PADDING)},
                     .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, ROW_HEIGHT)},
        },
        [&](Amethyst::TextButtonScope &row) {
            auto *layout = row.component.addExtension<Amethyst::UIListLayout>();
            layout->fillDirection = Amethyst::FillDirection::FILL_HORIZONTAL;
            layout->horizontalFlex = Amethyst::UiFlexAlignment::FILL;
            layout->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_CENTER_V;
            layout->innerPadding = Amethyst::UDim::fromOffset(ROW_GAP);

            row.frame({.classes = {std::string(DOT_CLASS)},
                       .base = {.interactable = false, .layoutOrder = 0, .size = Amethyst::UDim2::fromOffset(DOT_SIZE, DOT_SIZE)}});
            row.textLabel(
                {
                    .classes = {std::string(MESSAGE_CLASS)},
                    .base = {.layoutOrder = 1, .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
                    .text = {.textTruncate = Amethyst::TextTruncate::ELLIPSIS},
                    .label = error.message,
                },
                [](Amethyst::TextLabelScope &label) {
                    label.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL);
                    label.component.addExtension<Amethyst::UIFlexItem>();
                });
            row.textLabel(
                {
                    .classes = {std::string(LOCATION_CLASS)},
                    .base = {.automaticSize = Amethyst::AutomaticSize::X, .layoutOrder = 2, .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
                    .label = location,
                },
                [](Amethyst::TextLabelScope &label) { label.component.ignore(Amethyst::INTERACTION_CATEGORY_ALL); });

            row.component.track(row.component.onMouseButton1ClickCb.connect([this, error]() { onErrorClicked(error); }));
        });
}
