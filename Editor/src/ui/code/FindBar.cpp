#include "ui/code/FindBar.h"

#include "Icons.h"
#include "ui/controls/IconButton.h"
#include "ui/controls/SearchField.h"

#include <components/extensions/ui_flex_item.h>
#include <components/extensions/ui_list_layout.h>
#include <components/text_label.h>
#include <components/ui_scope.h>

#include <vector>

static constexpr float PADDING = 4.0f;
static constexpr float GAP = 4.0f;
static constexpr float COUNT_PADDING = 6.0f;
static constexpr float BUTTON_SIZE = 26.0f;
static constexpr float BUTTON_ICON_SIZE = 14.0f;

static constexpr std::string_view BAR_CLASS = "code-popup";
static constexpr std::string_view COUNT_CLASS = "find-bar-count";
static constexpr std::string_view BUTTON_CLASS = "content-browser-nav-button";

enum FindBarOrder {
    FIND_BAR_ORDER_FIELD,
    FIND_BAR_ORDER_COUNT,
    FIND_BAR_ORDER_BUTTONS
};

FindBar::FindBar()
{
    addClass(BAR_CLASS);
    setBaseProperties({
        .padding = Amethyst::UDim4{.top = Amethyst::UDim::fromOffset(PADDING),
                                   .right = Amethyst::UDim::fromOffset(PADDING),
                                   .bottom = Amethyst::UDim::fromOffset(PADDING),
                                   .left = Amethyst::UDim::fromOffset(PADDING)},
        .size = Amethyst::UDim2::fromOffset(WIDTH, HEIGHT),
    });

    auto *layout = addExtension<Amethyst::UIListLayout>();
    layout->fillDirection = Amethyst::FillDirection::FILL_HORIZONTAL;
    layout->horizontalFlex = Amethyst::UiFlexAlignment::FILL;
    layout->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_CENTER_V;
    layout->innerPadding = Amethyst::UDim::fromOffset(GAP);

    m_field = add<SearchField>("Find");
    m_field->setBaseProperties({.layoutOrder = FIND_BAR_ORDER_FIELD, .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)});
    m_field->addExtension<Amethyst::UIFlexItem>();
    m_field->setOnTextChanged([this](const std::string &text) {
        m_searchedText = text;
        onSearchedTextChanged();
    });
    m_field->setOnEnterPressed([this]() { onNextRequested(); });
    m_field->setOnEscapePressed([this]() { onCloseRequested(); });

    Amethyst::UIScope(*this).textLabel(
        {
            .classes = {std::string(COUNT_CLASS)},
            .base = {.automaticSize = Amethyst::AutomaticSize::X,
                     .layoutOrder = FIND_BAR_ORDER_COUNT,
                     .padding = Amethyst::UDim4{.right = Amethyst::UDim::fromOffset(COUNT_PADDING),
                                                .left = Amethyst::UDim::fromOffset(COUNT_PADDING)},
                     .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
        },
        [this](Amethyst::TextLabelScope &label) { m_matchCount = &label.component; });

    addButton(Icons::SVG_CHEVRON_UP, [this]() { onPreviousRequested(); });
    addButton(Icons::SVG_CHEVRON_DOWN, [this]() { onNextRequested(); });
    addButton(Icons::SVG_X, [this]() { onCloseRequested(); });
}

void FindBar::addButton(std::string_view icon, std::function<void()> onPressed)
{
    auto *button = add<IconButton>(icon, BUTTON_ICON_SIZE, std::vector<std::string>{std::string(BUTTON_CLASS)});
    button->setBaseProperties({
        .layoutOrder = FIND_BAR_ORDER_BUTTONS,
        .size = Amethyst::UDim2::fromOffset(BUTTON_SIZE, BUTTON_SIZE),
    });
    button->track(button->onMouseButton1ClickCb.connect([onPressed = std::move(onPressed)]() { onPressed(); }));
}

void FindBar::showMatchCount(size_t current, size_t count)
{
    if (m_searchedText.empty()) {
        m_matchCount->setText("");
    } else if (count == 0) {
        m_matchCount->setText("No results");
    } else {
        m_matchCount->setText(std::to_string(current + 1) + " of " + std::to_string(count));
    }
}

void FindBar::focusField()
{
    m_field->focus();
}
