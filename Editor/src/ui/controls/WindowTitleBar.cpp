#include "WindowTitleBar.h"

#include "Icons.h"
#include "ui/controls/IconButton.h"

#include <components/extensions/ui_flex_item.h>
#include <components/extensions/ui_list_layout.h>
#include <components/text_label.h>
#include <components/ui_scope.h>

#include <utility>
#include <vector>

static constexpr float PADDING_LEFT = 12.0f;
static constexpr float PADDING_RIGHT = 10.0f;
static constexpr float SUBTITLE_GAP = 8.0f;
static constexpr float CLOSE_BUTTON_SIZE = 22.0f;
static constexpr float CLOSE_ICON_SIZE = 12.0f;

WindowTitleBar::WindowTitleBar(std::string_view title, std::function<void()> onClose)
{
    addClass("window-title-bar");
    setBaseProperties({
        .padding = Amethyst::UDim4{.right = Amethyst::UDim::fromOffset(PADDING_RIGHT), .left = Amethyst::UDim::fromOffset(PADDING_LEFT)},
        .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, HEIGHT),
    });
    // a press on the bar itself reaches the window, which is dragged by it
    ignore(Amethyst::INTERACTION_CATEGORY_ALL);

    auto *row = addExtension<Amethyst::UIListLayout>();
    row->fillDirection = Amethyst::FillDirection::FILL_HORIZONTAL;
    row->horizontalFlex = Amethyst::UiFlexAlignment::FILL;
    row->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_CENTER_V;
    row->innerPadding = Amethyst::UDim::fromOffset(SUBTITLE_GAP);

    Amethyst::UIScope bar(*this);
    bar.textLabel({
        .classes = {"window-title"},
        .base = {.automaticSize = Amethyst::AutomaticSize::X,
                 .interactable = false,
                 .layoutOrder = 0,
                 .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
        .label = std::string(title),
    });
    bar.textLabel(
        {
            .classes = {"window-subtitle"},
            .base = {.interactable = false, .layoutOrder = 1, .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
            .text = {.textTruncate = Amethyst::TextTruncate::ELLIPSIS},
        },
        [this](Amethyst::TextLabelScope &label) {
            m_subtitle = &label.component;
            m_subtitle->addExtension<Amethyst::UIFlexItem>();
        });

    auto *closeButton = add<IconButton>(Icons::SVG_X, CLOSE_ICON_SIZE, std::vector<std::string>{"window-close"});
    closeButton->setBaseProperties({.layoutOrder = 2, .size = Amethyst::UDim2::fromOffset(CLOSE_BUTTON_SIZE, CLOSE_BUTTON_SIZE)});
    closeButton->track(closeButton->onMouseButton1ClickCb.connect(std::move(onClose)));
}

void WindowTitleBar::setSubtitle(std::string subtitle)
{
    m_subtitle->setText(std::move(subtitle));
}
