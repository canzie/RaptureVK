#include "OutputPanel.h"

#include "Icons.h"
#include "context/WorkspaceManager.h"

#include <components/extensions/ui_flex_item.h>
#include <components/extensions/ui_list_layout.h>
#include <components/input_interface.h>
#include <components/scrolling_frame.h>
#include <components/text_button.h>
#include <components/text_label.h>

#include <rapture/core/utils/StringUtils.h>
#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/input/Input.h>
#include <rapture/input/InputCodes.h>

#include <algorithm>
#include <array>
#include <cmath>

static constexpr float ROW_HEIGHT = 22.0f;
static constexpr float ROW_PADDING = 12.0f;
static constexpr float ROW_GAP = 12.0f;
static constexpr float LIST_PADDING = 8.0f;
static constexpr float SOURCE_HEIGHT = 18.0f;
static constexpr float SOURCE_PADDING = 4.0f;

// scrolling moves the rows before they get their new messages, so there are some past both edges
static constexpr size_t ROWS_PAST_EACH_EDGE = 8;

static constexpr std::string_view SELECTED_ROW_CLASS = "output-row-selected";
static constexpr std::string_view SOURCE_LINK_CLASS = "output-source-link";
static constexpr std::string_view TIME_CLASS = "output-time";

struct MessageRowClasses {
    std::string_view row;
    std::string_view text;
    std::string_view source;
};

static constexpr std::array<MessageRowClasses, Rapture::MESSAGE_LEVEL_COUNT> CLASSES_BY_LEVEL = {{
    {.row = "output-row", .text = "output-text", .source = "output-source"},
    {.row = "output-row", .text = "output-text-warning", .source = "output-source"},
    {.row = "output-row-error", .text = "output-text-error", .source = "output-source-error"},
}};

static std::string s_joinLines(std::string text)
{
    std::ranges::replace(text, '\n', ' ');
    return text;
}

static bool s_leadsSomewhere(const Rapture::MessageLocation &location)
{
    return !std::holds_alternative<Rapture::NoLocation>(location.location);
}

static Amethyst::TextButton *s_addSourceButton(Amethyst::UIScope &row, uint32_t order)
{
    Amethyst::TextButton *added = nullptr;
    row.textButton(
        {
            .base =
                {
                    .automaticSize = Amethyst::AutomaticSize::X,
                    .layoutOrder = order,
                    .padding = Amethyst::UDim4{.right = Amethyst::UDim::fromOffset(SOURCE_PADDING),
                                               .left = Amethyst::UDim::fromOffset(SOURCE_PADDING)},
                    .size = Amethyst::UDim2::fromOffset(0.0f, SOURCE_HEIGHT),
                },
        },
        [&added](Amethyst::TextButtonScope &button) { added = &button.component; });
    return added;
}

static Amethyst::TextLabel *s_addFittedLabel(Amethyst::UIScope &row, uint32_t order)
{
    Amethyst::TextLabel *added = nullptr;
    row.textLabel(
        {
            .base =
                {
                    .automaticSize = Amethyst::AutomaticSize::X,
                    .layoutOrder = order,
                    .size = Amethyst::UDim2::fromScale(0.0f, 1.0f),
                },
        },
        [&added](Amethyst::TextLabelScope &label) {
            added = &label.component;
            added->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
        });
    return added;
}

static Amethyst::TextLabel *s_addFillingLabel(Amethyst::UIScope &row, uint32_t order)
{
    Amethyst::TextLabel *added = nullptr;
    row.textLabel(
        {
            .base = {.layoutOrder = order, .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
            .text = {.textTruncate = Amethyst::TextTruncate::ELLIPSIS},
        },
        [&added](Amethyst::TextLabelScope &label) {
            added = &label.component;
            added->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
            added->addExtension<Amethyst::UIFlexItem>();
        });
    return added;
}

OutputPanel::OutputPanel(const WorkspaceContext &context) : Panel("Output", context)
{
    m_icon = Icons::SVG_PROPERTIES;
}

void OutputPanel::onRootDestroyed()
{
    m_list = nullptr;
    m_rowMenu = nullptr;
    m_rows.clear();
}

void OutputPanel::build(Amethyst::UIScope &scope)
{
    scope.scrollingFrame(
        {
            .classes = {"panel"},
            .base = {.clipsDescendants = true, .size = Amethyst::UDim2::fromScale(1.0f, 1.0f)},
            .scroll =
                {
                    .scrollAxis = Amethyst::ScrollAxis::Y,
                    .scrollBarVisibility = Amethyst::ScrollBarVisibility::AUTO,
                    .automaticCanvasSize = Amethyst::AutomaticSize::OFF,
                },
        },
        [this](Amethyst::ScrollingFrameScope &list) { m_list = &list.component; });

    m_rowMenu = m_root->add<Amethyst::ContextMenu>();
}

void OutputPanel::onUpdate(float dt)
{
    RAPTURE_PROFILE_FUNCTION();

    (void)dt;
    if (m_list == nullptr) {
        return;
    }

    // resizing moves the end of the list away without the user having scrolled
    const float viewHeight = m_list->absoluteContentSize.y;
    const bool resized = viewHeight != m_viewHeight;
    m_viewHeight = viewHeight;
    if (!resized) {
        m_followsNewest = isScrolledToNewest();
    }

    const bool hasNewMessages = takeNewMessages();
    const float listHeight = static_cast<float>(m_messages.size()) * ROW_HEIGHT + 2.0f * LIST_PADDING;
    if (hasNewMessages) {
        m_list->setScrollingFrameProperties({.canvasSize = Amethyst::UDim2(1.0f, 0.0f, 0.0f, listHeight)});
    }
    if (m_followsNewest && (hasNewMessages || resized)) {
        m_list->setScrollOffset(Amethyst::vec2(0.0f, std::max(0.0f, listHeight - viewHeight)));
    }

    addRowsToCoverPanel();
    showMessagesInView();
    underlineRowControlClickOpens();
}

bool OutputPanel::isScrolledToNewest() const
{
    return m_list->getScrollOffset().y >= m_list->getMaxScroll().y - ROW_HEIGHT * 0.5f;
}

bool OutputPanel::takeNewMessages()
{
    const uint64_t logRevision = Rapture::MessageLog::revision();
    if (logRevision == m_takenRevision) {
        return false;
    }

    std::vector<Rapture::LoggedMessage> taken = Rapture::MessageLog::messagesSince(m_takenRevision);
    m_takenRevision = logRevision;
    for (Rapture::LoggedMessage &message : taken) {
        m_takenRevision = std::max(m_takenRevision, message.revision);

        auto position = std::ranges::lower_bound(m_messages, message.id, {}, &Rapture::LoggedMessage::id);
        if (position != m_messages.end() && position->id == message.id) {
            *position = std::move(message);
        } else {
            m_messages.insert(position, std::move(message));
        }
    }

    dropOldestMessages();
    return true;
}

void OutputPanel::dropOldestMessages()
{
    if (m_messages.size() <= Rapture::MessageLog::MAX_MESSAGES) {
        return;
    }

    const size_t dropped = m_messages.size() - Rapture::MessageLog::MAX_MESSAGES;
    m_messages.erase(m_messages.begin(), m_messages.begin() + static_cast<std::ptrdiff_t>(dropped));

    Amethyst::vec2 offset = m_list->getScrollOffset();
    offset.y = std::max(0.0f, offset.y - static_cast<float>(dropped) * ROW_HEIGHT);
    m_list->setScrollOffset(offset);
}

void OutputPanel::addRowsToCoverPanel()
{
    const auto rowsInView = static_cast<size_t>(std::ceil(m_list->absoluteSize.y / ROW_HEIGHT)) + 1;
    while (m_rows.size() < rowsInView + 2 * ROWS_PAST_EACH_EDGE) {
        addRow();
    }
}

void OutputPanel::addRow()
{
    const size_t rowIndex = m_rows.size();
    MessageRow &added = m_rows.emplace_back();

    Amethyst::UIScope(*m_list).textButton(
        {
            .base =
                {
                    .padding = Amethyst::UDim4{.right = Amethyst::UDim::fromOffset(ROW_PADDING),
                                               .left = Amethyst::UDim::fromOffset(ROW_PADDING)},
                    .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, ROW_HEIGHT),
                    .visible = false,
                },
        },
        [&](Amethyst::TextButtonScope &row) {
            auto *layout = row.component.addExtension<Amethyst::UIListLayout>();
            layout->fillDirection = Amethyst::FillDirection::FILL_HORIZONTAL;
            layout->horizontalFlex = Amethyst::UiFlexAlignment::FILL;
            layout->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_CENTER_V;
            layout->innerPadding = Amethyst::UDim::fromOffset(ROW_GAP);

            added.button = &row.component;
            added.time = s_addFittedLabel(row, 0);
            added.text = s_addFillingLabel(row, 1);
            added.repeatCount = s_addFittedLabel(row, 2);
            added.source = s_addSourceButton(row, 3);
            added.time->addClass(TIME_CLASS);

            row.component.track(row.component.onMouseButton1DownCb.connect([this, rowIndex](int32_t, int32_t) { onRowPressed(rowIndex); }));
            row.component.track(row.component.onMouseButton2DownCb.connect([this, rowIndex](int32_t x, int32_t y) {
                showRowMenu(rowIndex, Amethyst::vec2(static_cast<float>(x), static_cast<float>(y)));
            }));
            added.source->track(added.source->onMouseButton1ClickCb.connect([this, rowIndex]() { onSourceClicked(rowIndex); }));
        });
}

void OutputPanel::showMessagesInView()
{
    const auto firstInView = static_cast<size_t>(std::max(0.0f, m_list->getScrollOffset().y - LIST_PADDING) / ROW_HEIGHT);
    const size_t first = firstInView > ROWS_PAST_EACH_EDGE ? firstInView - ROWS_PAST_EACH_EDGE : 0;

    for (size_t i = first; i < first + m_rows.size(); i++) {
        // a message keeps its row while scrolling, so only the rows that came into view change
        MessageRow &row = m_rows[i % m_rows.size()];
        if (i >= m_messages.size()) {
            row.button->setBaseProperties({.visible = false});
            row.messageId = 0;
            row.revision = 0;
            continue;
        }

        row.button->setBaseProperties({
            .position = Amethyst::UDim2::fromOffset(0.0f, LIST_PADDING + static_cast<float>(i) * ROW_HEIGHT),
            .visible = true,
        });
        if (row.revision != m_messages[i].revision) {
            showMessage(row, m_messages[i]);
        }
    }
}

void OutputPanel::showMessage(MessageRow &row, const Rapture::LoggedMessage &message)
{
    row.revision = message.revision;
    row.time->setText(Rapture::StringUtils::timeOfDayToString(message.lastTime));
    row.repeatCount->setText("(x" + std::to_string(message.count) + ")");
    row.repeatCount->setBaseProperties({.visible = message.count > 1});

    // a repeat changes nothing but the time and the count
    if (row.messageId == message.id) {
        return;
    }
    row.messageId = message.id;
    row.level = message.level;
    row.location = message.location;

    const MessageRowClasses &classes = CLASSES_BY_LEVEL[message.level];
    showRowBackground(row);
    row.text->setClasses({classes.text});
    row.repeatCount->setClasses({classes.source});
    if (s_leadsSomewhere(message.location)) {
        row.source->setClasses({classes.source, SOURCE_LINK_CLASS});
    } else {
        row.source->setClasses({classes.source});
    }

    const std::string source = message.location.describe();
    row.source->setText(source);
    row.source->setBaseProperties({.visible = !source.empty()});
    row.text->setText(s_joinLines(message.text));
}

void OutputPanel::showRowBackground(MessageRow &row)
{
    if (row.messageId == m_selectedMessageId) {
        row.button->setClasses({CLASSES_BY_LEVEL[row.level].row, SELECTED_ROW_CLASS});
    } else {
        row.button->setClasses({CLASSES_BY_LEVEL[row.level].row});
    }
}

void OutputPanel::underlineRowControlClickOpens()
{
    const bool controlHeld = isControlHeld();
    for (MessageRow &row : m_rows) {
        const bool isHovered = (row.button->getGuiState() & Amethyst::GUI_STATE_HOVERED) != 0;
        row.text->setTextStyleProperties({.textUnderline = controlHeld && isHovered && s_leadsSomewhere(row.location)});
    }
}

bool OutputPanel::isControlHeld() const
{
    const Rapture::Input &input = *m_context.editor->input;
    return input.isKeyPressed(Rapture::KEY_LEFT_CONTROL) || input.isKeyPressed(Rapture::KEY_RIGHT_CONTROL);
}

void OutputPanel::onRowPressed(size_t rowIndex)
{
    if (isControlHeld()) {
        m_context.editor->workspaces->openMessageLocation(m_rows[rowIndex].location);
        return;
    }
    selectMessage(m_rows[rowIndex].messageId);
}

void OutputPanel::onSourceClicked(size_t rowIndex)
{
    const MessageRow &row = m_rows[rowIndex];
    if (s_leadsSomewhere(row.location)) {
        m_context.editor->workspaces->openMessageLocation(row.location);
    } else {
        selectMessage(row.messageId);
    }
}

void OutputPanel::showRowMenu(size_t rowIndex, Amethyst::vec2 position)
{
    selectMessage(m_rows[rowIndex].messageId);

    std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> items;
    items.push_back(Amethyst::makeActionItem("Copy", [this]() { copySelectedMessage(); }));
    m_rowMenu->setItems(std::move(items));
    m_rowMenu->showAt(position);
}

void OutputPanel::selectMessage(uint64_t messageId)
{
    m_selectedMessageId = messageId;
    for (MessageRow &row : m_rows) {
        if (row.messageId != 0) {
            showRowBackground(row);
        }
    }
}

void OutputPanel::copySelectedMessage() const
{
    auto selected = std::ranges::find(m_messages, m_selectedMessageId, &Rapture::LoggedMessage::id);
    if (selected == m_messages.end()) {
        return;
    }

    std::string line = Rapture::StringUtils::timeOfDayToString(selected->lastTime);
    if (const std::string source = selected->location.describe(); !source.empty()) {
        line += " " + source;
    }
    Amethyst::InputInterface::setClipboardText(line + " " + selected->text);
}
