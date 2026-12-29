#include "EditorSettingsWindow.h"

#include "Icons.h"
#include "ui/ControlTooltip.h"
#include "ui/controls/IconButton.h"
#include "ui/controls/IconLabelButton.h"
#include "ui/controls/SearchField.h"
#include "ui/controls/WindowTitleBar.h"

#include <rapture/core/utils/StringUtils.h>

#include <components/checkbox.h>
#include <components/drag.h>
#include <components/dropdown.h>
#include <components/extensions/ui_drag_detector.h>
#include <components/extensions/ui_list_layout.h>
#include <components/scrolling_frame.h>
#include <components/window.h>

#include <algorithm>
#include <span>
#include <utility>
#include <variant>

static constexpr float WINDOW_WIDTH = 1100.0f;
static constexpr float WINDOW_HEIGHT = 720.0f;

static constexpr float SIDEBAR_WIDTH = 210.0f;
static constexpr float SIDEBAR_PADDING_X = 8.0f;
static constexpr float SIDEBAR_PADDING_Y = 12.0f;
static constexpr float SEARCH_HEIGHT = 26.0f;
static constexpr float SEARCH_GAP = 10.0f;
static constexpr float CATEGORY_BUTTON_HEIGHT = 28.0f;
static constexpr float CATEGORY_DIVIDER_HEIGHT = 13.0f;

static constexpr float PAGE_PADDING_X = 28.0f;
static constexpr float PAGE_PADDING_Y = 18.0f;
static constexpr float CATEGORY_TITLE_HEIGHT = 38.0f;
static constexpr float GROUP_TITLE_HEIGHT = 44.0f;
static constexpr float GROUP_TITLE_TEXT_HEIGHT = 26.0f;
static constexpr float EMPTY_LABEL_HEIGHT = 24.0f;

static constexpr float ROW_HEIGHT = 38.0f;
static constexpr float DESCRIBED_ROW_HEIGHT = 54.0f;
static constexpr float ROW_TEXT_TOP = 8.0f;
static constexpr float ROW_TEXT_HEIGHT = 20.0f;
static constexpr float CONTROL_WIDTH = 210.0f;
static constexpr float CONTROL_HEIGHT = 24.0f;
static constexpr float NUMBER_PADDING = 8.0f;
static constexpr float CHECKBOX_SIZE = 18.0f;
static constexpr float RESET_BUTTON_SIZE = 20.0f;
static constexpr float RESET_ICON_SIZE = 13.0f;
static constexpr float ROW_GAP = 14.0f;
static constexpr float CONTROL_LEFT = -(CONTROL_WIDTH + ROW_GAP + RESET_BUTTON_SIZE);

static constexpr float FOOTER_HEIGHT = 48.0f;
static constexpr float FOOTER_BUTTON_WIDTH = 84.0f;
static constexpr float FOOTER_BUTTON_HEIGHT = 28.0f;
static constexpr float FOOTER_BUTTON_GAP = 8.0f;
static constexpr float LINE_HEIGHT = 1.0f;

struct NumberControl {
    std::string_view unit;
    int64_t min;
    int64_t max;
};

struct ToggleControl {};

/**
 * @brief Offers a label for each value, the first one being 0 or false
 */
struct ChoiceControl {
    std::span<const std::string_view> labels;
};

/**
 * @brief The value another setting has to have for a setting to do anything
 */
struct SettingRequirement {
    EditorConfigKey key;
    ConfigValue value;
};

struct EditorSetting {
    EditorConfigKey key;
    std::string_view name;
    std::string_view description = {};
    std::variant<NumberControl, ToggleControl, ChoiceControl> control;
    std::optional<SettingRequirement> requirement = std::nullopt;
};

struct SettingGroup {
    std::string_view name;
    std::span<const EditorSetting> settings;
};

struct SettingCategory {
    std::string_view name;
    std::string_view icon;
    std::span<const SettingGroup> groups = {};
};

static constexpr std::string_view INDENT_LABELS[] = {"Spaces", "Tabs"};
static constexpr std::string_view FRAMERATE_LIMIT_LABELS[FRAMERATE_LIMIT_COUNT] = {"Match the monitor", "Custom", "Unlimited"};

static constexpr EditorSetting UNDO_SETTINGS[] = {
    {
        .key = EDITOR_CONFIG_UNDO_STEP_LIMIT,
        .name = "Steps to keep",
        .description = "How far back you can undo in each workspace",
        .control = NumberControl{"steps", 1, 10000},
    },
    {
        .key = EDITOR_CONFIG_UNDO_MEMORY_LIMIT_MB,
        .name = "Memory limit",
        .description = "The oldest steps are forgotten once a workspace uses more than this",
        .control = NumberControl{"MB", 16, 8192},
    },
};

static constexpr EditorSetting PLAYING_SETTINGS[] = {
    {
        .key = EDITOR_CONFIG_STOP_ENDLESS_SCRIPTS,
        .name = "Stop scripts that do not finish",
        .description = "Stops them after 10 seconds, which makes every script slower. Applies from the next play",
        .control = ToggleControl{},
    },
};

static constexpr EditorSetting INDENTATION_SETTINGS[] = {
    {.key = EDITOR_CONFIG_INDENT_WITH_TABS, .name = "Indent with", .control = ChoiceControl{INDENT_LABELS}},
    {.key = EDITOR_CONFIG_INDENT_WIDTH, .name = "Indent width", .control = NumberControl{"columns", 1, 16}},
};

static constexpr EditorSetting FRAMERATE_SETTINGS[] = {
    {
        .key = EDITOR_CONFIG_FRAMERATE_LIMIT_MODE,
        .name = "Framerate limit",
        .description = "Unlimited runs as fast as it can, which is useful for profiling",
        .control = ChoiceControl{FRAMERATE_LIMIT_LABELS},
    },
    {
        .key = EDITOR_CONFIG_FRAMERATE_LIMIT,
        .name = "Custom limit",
        .control = NumberControl{"fps", 20, 1000},
        .requirement = SettingRequirement{EDITOR_CONFIG_FRAMERATE_LIMIT_MODE, static_cast<int64_t>(FRAMERATE_LIMIT_CUSTOM)},
    },
};

static constexpr EditorSetting OTHER_PROGRAMS_SETTINGS[] = {
    {
        .key = EDITOR_CONFIG_COMMAND_SOCKET,
        .name = "Accept commands from other programs",
        .description = "Lets tools on this computer control the editor. Applies after a restart",
        .control = ToggleControl{},
    },
};

static constexpr SettingGroup GENERAL_GROUPS[] = {{"Undo", UNDO_SETTINGS}, {"Playing", PLAYING_SETTINGS}};
static constexpr SettingGroup TEXT_EDITOR_GROUPS[] = {{"Indentation", INDENTATION_SETTINGS}};
static constexpr SettingGroup SYSTEM_GROUPS[] = {{"Framerate", FRAMERATE_SETTINGS}, {"Other programs", OTHER_PROGRAMS_SETTINGS}};

static constexpr SettingCategory CATEGORIES[] = {
    {.name = "General", .icon = Icons::SVG_SETTINGS, .groups = GENERAL_GROUPS},
    {.name = "Interface", .icon = Icons::SVG_LAYERS},
    {.name = "Viewport", .icon = Icons::SVG_VIEWPORT},
    {.name = "Text Editor", .icon = Icons::SVG_SCRIPT, .groups = TEXT_EDITOR_GROUPS},
    {.name = "Keybinds", .icon = Icons::SVG_GRID},
    {.name = "System", .icon = Icons::SVG_CUBE, .groups = SYSTEM_GROUPS},
};

static size_t s_getChoiceIndex(const ConfigValue &value, size_t choiceCount)
{
    if (const bool *on = std::get_if<bool>(&value)) {
        return *on ? 1 : 0;
    }
    return static_cast<size_t>(std::clamp<int64_t>(std::get<int64_t>(value), 0, static_cast<int64_t>(choiceCount) - 1));
}

static ConfigValue s_makeChoiceValue(EditorConfigKey key, size_t choice)
{
    if (EDITOR_CONFIG_TABLE[key].type == CONFIG_VALUE_BOOL) {
        return choice != 0;
    }
    return static_cast<int64_t>(choice);
}

static void s_setButtonGuiState(IconLabelButton &button, uint16_t state, bool on)
{
    button.setGuiState(static_cast<uint16_t>(on ? button.getGuiState() | state : button.getGuiState() & ~state));
    button.propagateGuiStateToChildren();
}

static void s_layOutInColumn(Amethyst::UIObject &object)
{
    auto *layout = object.addExtension<Amethyst::UIListLayout>();
    layout->fillDirection = Amethyst::FillDirection::FILL_VERTICAL;
    layout->horizontalAlignment = Amethyst::HorizontalAlignment::ALIGN_LEFT;
    layout->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_TOP;
}

static void s_addBottomLine(Amethyst::UIScope &scope, std::string styleClass)
{
    scope.frame({
        .classes = {std::move(styleClass)},
        .base = {.anchorPoint = Amethyst::vec2(0.0f, 1.0f),
                 .position = Amethyst::UDim2::fromScale(0.0f, 1.0f),
                 .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, LINE_HEIGHT)},
    });
}

EditorSettingsWindow::EditorSettingsWindow(Amethyst::Frame &parent, EditorConfig &config) : m_config(&config), m_edited(config)
{
    m_window = parent.add<Amethyst::Popup>();
    m_window->addClass("settings-window");
    m_window->closeOnClickOutside = false;
    m_windowDestroyConn = m_window->onDestroy.connect([this](Amethyst::Instance *) { m_window = nullptr; });

    auto *titleBar = m_window->add<WindowTitleBar>("Editor Settings", [this]() { close(); });
    m_window->addExtension<Amethyst::UIDragDetector>(titleBar);

    Amethyst::UIScope(*m_window).frame(
        {
            .base = {.position = Amethyst::UDim2::fromOffset(0.0f, WindowTitleBar::HEIGHT),
                     .size = Amethyst::UDim2(1.0f, 0.0f, 1.0f, -WindowTitleBar::HEIGHT)},
            .style = {.backgroundTransparency = 1.0f},
        },
        [this](Amethyst::FrameScope &body) {
            buildSidebar(body);
            buildPage(body);
            buildFooter(body);
        });

    refreshValues();
    refreshShownRows();
}

EditorSettingsWindow::~EditorSettingsWindow()
{
    if (m_window != nullptr && m_window->parent != nullptr) {
        m_window->parent->removeChild(m_window);
    }
}

void EditorSettingsWindow::open()
{
    const Amethyst::Window *editorWindow = m_window != nullptr ? m_window->getWindow() : nullptr;
    if (editorWindow == nullptr || m_window->isOpen()) {
        return;
    }

    const Amethyst::vec2 available = editorWindow->absoluteSize;
    const Amethyst::vec2 size(std::min(WINDOW_WIDTH, available.x), std::min(WINDOW_HEIGHT, available.y));
    m_window->setBaseProperties({.size = Amethyst::UDim2::fromOffset(size.x, size.y)});
    cancelEdits();
    m_window->openAt((available - size) * 0.5f);
}

void EditorSettingsWindow::close()
{
    if (m_window == nullptr) {
        return;
    }
    m_window->close();
    cancelEdits();
}

void EditorSettingsWindow::buildSidebar(Amethyst::UIScope &body)
{
    body.frame(
        {
            .classes = {"settings-sidebar"},
            .base = {.padding = {Amethyst::UDim::fromOffset(SIDEBAR_PADDING_Y), Amethyst::UDim::fromOffset(SIDEBAR_PADDING_X),
                                 Amethyst::UDim::fromOffset(SIDEBAR_PADDING_Y), Amethyst::UDim::fromOffset(SIDEBAR_PADDING_X)},
                     .size = Amethyst::UDim2(0.0f, SIDEBAR_WIDTH, 1.0f, 0.0f)},
        },
        [this](Amethyst::FrameScope &sidebar) {
            m_searchField = sidebar.component.add<SearchField>("Search settings");
            m_searchField->setBaseProperties({.size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, SEARCH_HEIGHT)});
            m_searchField->setOnTextChanged([this](const std::string &text) {
                m_searchText = Rapture::StringUtils::toLowercase(text);
                refreshShownRows();
            });
            m_searchField->setOnEscapePressed([this]() { close(); });

            sidebar.frame(
                {
                    .base = {.position = Amethyst::UDim2::fromOffset(0.0f, SEARCH_HEIGHT + SEARCH_GAP),
                             .size = Amethyst::UDim2(1.0f, 0.0f, 1.0f, -(SEARCH_HEIGHT + SEARCH_GAP))},
                    .style = {.backgroundTransparency = 1.0f},
                },
                [this](Amethyst::FrameScope &list) {
                    s_layOutInColumn(list.component);
                    addCategoryButton(list, std::nullopt);
                    list.frame(
                        {
                            .base = {.size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, CATEGORY_DIVIDER_HEIGHT)},
                            .style = {.backgroundTransparency = 1.0f},
                        },
                        [](Amethyst::FrameScope &divider) {
                            divider.frame({
                                .classes = {"settings-row-line"},
                                .base = {.anchorPoint = Amethyst::vec2(0.0f, 0.5f),
                                         .position = Amethyst::UDim2::fromScale(0.0f, 0.5f),
                                         .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, LINE_HEIGHT)},
                            });
                        });
                    for (size_t i = 0; i < std::size(CATEGORIES); i++) {
                        addCategoryButton(list, i);
                    }
                });
        });
}

void EditorSettingsWindow::addCategoryButton(Amethyst::UIScope &sidebar, std::optional<size_t> category)
{
    const std::string_view icon = category.has_value() ? CATEGORIES[*category].icon : Icons::SVG_PROPERTIES;
    const std::string_view name = category.has_value() ? CATEGORIES[*category].name : "All";

    auto *button = sidebar.get().add<IconLabelButton>(icon, name, std::vector<std::string>{"settings-category"});
    button->setBaseProperties({
        .automaticSize = Amethyst::AutomaticSize::OFF,
        .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, CATEGORY_BUTTON_HEIGHT),
    });
    button->track(button->onMouseButton1ClickCb.connect([this, category]() { selectCategory(category); }));

    if (category.has_value()) {
        m_categoryButtons.push_back(button);
    } else {
        m_allCategoriesButton = button;
    }
}

void EditorSettingsWindow::buildPage(Amethyst::UIScope &body)
{
    body.scrollingFrame(
        {
            .classes = {"settings-page"},
            .base = {.clipsDescendants = true,
                     .padding = {Amethyst::UDim::fromOffset(PAGE_PADDING_Y), Amethyst::UDim::fromOffset(PAGE_PADDING_X),
                                 Amethyst::UDim::fromOffset(PAGE_PADDING_Y), Amethyst::UDim::fromOffset(PAGE_PADDING_X)},
                     .position = Amethyst::UDim2::fromOffset(SIDEBAR_WIDTH, 0.0f)},
            .scroll = {.scrollAxis = Amethyst::ScrollAxis::Y,
                       .scrollBarVisibility = Amethyst::ScrollBarVisibility::AUTO_RESERVED,
                       .automaticCanvasSize = Amethyst::AutomaticSize::Y},
        },
        [this](Amethyst::ScrollingFrameScope &page) {
            m_page = &page.component;
            s_layOutInColumn(page.component);

            for (size_t i = 0; i < std::size(CATEGORIES); i++) {
                const SettingCategory &category = CATEGORIES[i];
                page.textLabel(
                    {
                        .classes = {"settings-category-title"},
                        .base = {.size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, CATEGORY_TITLE_HEIGHT)},
                        .label = std::string(category.name),
                    },
                    [this](Amethyst::TextLabelScope &title) { m_categoryTitles.push_back(&title.component); });

                for (const SettingGroup &group : category.groups) {
                    page.frame(
                        {
                            .base = {.size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, GROUP_TITLE_HEIGHT)},
                            .style = {.backgroundTransparency = 1.0f},
                        },
                        [this, i, &group](Amethyst::FrameScope &title) {
                            m_groupTitles.push_back({.category = i, .frame = &title.component});
                            title.textLabel({
                                .classes = {"settings-group-title"},
                                .base = {.anchorPoint = Amethyst::vec2(0.0f, 1.0f),
                                         .position = Amethyst::UDim2::fromScale(0.0f, 1.0f),
                                         .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, GROUP_TITLE_TEXT_HEIGHT)},
                                .label = std::string(group.name),
                            });
                            s_addBottomLine(title, "settings-group-line");
                        });

                    const std::string searchPrefix = std::string(category.name) + " " + std::string(group.name);
                    for (const EditorSetting &setting : group.settings) {
                        addSettingRow(page, setting, searchPrefix);
                    }
                }
            }

            page.textLabel(
                {
                    .classes = {"settings-description"},
                    .base = {.size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, EMPTY_LABEL_HEIGHT)},
                },
                [this](Amethyst::TextLabelScope &label) { m_emptyLabel = &label.component; });
        });
}

void EditorSettingsWindow::addSettingRow(Amethyst::UIScope &page, const EditorSetting &setting, std::string_view searchPrefix)
{
    SettingRow &row = m_rows.emplace_back();
    row.setting = &setting;
    row.group = m_groupTitles.size() - 1;
    row.searchText = Rapture::StringUtils::toLowercase(std::string(searchPrefix) + " " + std::string(setting.name) + " " +
                                                       std::string(setting.description));

    const bool isDescribed = !setting.description.empty();
    page.frame(
        {
            .base = {.size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, isDescribed ? DESCRIBED_ROW_HEIGHT : ROW_HEIGHT)},
            .style = {.backgroundTransparency = 1.0f},
        },
        [this, &row, &setting, isDescribed](Amethyst::FrameScope &rowScope) {
            row.frame = &rowScope.component;

            const Amethyst::UDim2 textSize(1.0f, CONTROL_LEFT - ROW_GAP, 0.0f, ROW_TEXT_HEIGHT);
            rowScope.textLabel(
                {
                    .classes = {"settings-name"},
                    .base = {.position = Amethyst::UDim2::fromOffset(0.0f, ROW_TEXT_TOP), .size = textSize},
                    .label = std::string(setting.name),
                },
                [&row](Amethyst::TextLabelScope &label) { row.name = &label.component; });
            if (isDescribed) {
                rowScope.textLabel(
                    {
                        .classes = {"settings-description"},
                        .base = {.position = Amethyst::UDim2::fromOffset(0.0f, ROW_TEXT_TOP + ROW_TEXT_HEIGHT), .size = textSize},
                        .label = std::string(setting.description),
                    },
                    [&row](Amethyst::TextLabelScope &label) { row.description = &label.component; });
            }

            addControl(rowScope, row);

            row.resetButton = rowScope.component.add<IconButton>(Icons::SVG_RESET, RESET_ICON_SIZE,
                                                                 std::vector<std::string>{"property-reset-button"});
            row.resetButton->setBaseProperties({
                .anchorPoint = Amethyst::vec2(1.0f, 0.5f),
                .position = Amethyst::UDim2::fromScale(1.0f, 0.5f),
                .size = Amethyst::UDim2::fromOffset(RESET_BUTTON_SIZE, RESET_BUTTON_SIZE),
            });
            row.resetButton->track(row.resetButton->onMouseButton1ClickCb.connect(
                [this, &setting]() { editSetting(setting, EDITOR_CONFIG_TABLE[setting.key].fallback); }));
            ControlTooltip_attach(*row.resetButton, {.name = "Back to the default", .description = {}});

            s_addBottomLine(rowScope, "settings-row-line");
        });
}

void EditorSettingsWindow::addControl(Amethyst::UIScope &rowScope, SettingRow &row)
{
    const EditorSetting &setting = *row.setting;
    const Amethyst::BasePropertiesArgs fieldPlace = {
        .anchorPoint = Amethyst::vec2(0.0f, 0.5f),
        .position = Amethyst::UDim2(1.0f, CONTROL_LEFT, 0.5f, 0.0f),
        .size = Amethyst::UDim2::fromOffset(CONTROL_WIDTH, CONTROL_HEIGHT),
    };

    if (const NumberControl *number = std::get_if<NumberControl>(&setting.control)) {
        Amethyst::BasePropertiesArgs numberPlace = fieldPlace;
        numberPlace.padding =
            Amethyst::UDim4{.right = Amethyst::UDim::fromOffset(NUMBER_PADDING), .left = Amethyst::UDim::fromOffset(NUMBER_PADDING)};
        rowScope.dragInt(
            {
                .classes = {"property-input-field", "settings-field"},
                .base = numberPlace,
                .drag = {.text = {.textXAlignment = Amethyst::TextXAlignment::LEFT}},
                .min = number->min,
                .max = number->max,
                .value = &row.shownNumber,
            },
            [this, &row, &setting, number](Amethyst::DragIntScope &drag) {
                row.control = &drag.component;
                drag.textLabel(
                    {
                        .classes = {"settings-unit"},
                        .base = {.size = Amethyst::UDim2::fromScale(1.0f, 1.0f)},
                        .label = std::string(number->unit),
                    },
                    [&row](Amethyst::TextLabelScope &unit) {
                        row.unit = &unit.component;
                        row.unit->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
                    });
                drag.component.onValueChanged = [this, &setting](int64_t value) { editSetting(setting, value); };
            });
        return;
    }

    if (const ChoiceControl *choice = std::get_if<ChoiceControl>(&setting.control)) {
        rowScope.dropdown(
            {
                .classes = {"property-input-field", "property-dropdown", "settings-field"},
                .base = fieldPlace,
                .dropdown = {.popupWidth = CONTROL_WIDTH},
            },
            [this, &row, &setting, choice](Amethyst::DropdownScope &dropdown) {
                row.control = &dropdown.component;
                row.dropdown = &dropdown.component;
                for (size_t i = 0; i < choice->labels.size(); i++) {
                    dropdown.action(std::string(choice->labels[i]),
                                    [this, &setting, i]() { editSetting(setting, s_makeChoiceValue(setting.key, i)); });
                }
            });
        return;
    }

    rowScope.checkbox(
        {
            .base = {.anchorPoint = Amethyst::vec2(0.0f, 0.5f),
                     .position = Amethyst::UDim2(1.0f, CONTROL_LEFT, 0.5f, 0.0f),
                     .size = Amethyst::UDim2::fromOffset(CHECKBOX_SIZE, CHECKBOX_SIZE)},
            .value = &row.shownToggle,
        },
        [this, &row, &setting](Amethyst::CheckboxScope &checkbox) {
            row.control = &checkbox.component;
            checkbox.component.onValueChanged = [this, &setting](bool value) { editSetting(setting, value); };
        });
}

void EditorSettingsWindow::buildFooter(Amethyst::UIScope &body)
{
    body.frame(
        {
            .classes = {"settings-footer"},
            .base = {.anchorPoint = Amethyst::vec2(0.0f, 1.0f),
                     .position = Amethyst::UDim2(0.0f, SIDEBAR_WIDTH, 1.0f, 0.0f),
                     .size = Amethyst::UDim2(1.0f, -SIDEBAR_WIDTH, 0.0f, FOOTER_HEIGHT)},
        },
        [this](Amethyst::FrameScope &footer) {
            m_footer = &footer.component;

            const auto addButton = [&footer](std::string label, std::string styleClass, float right, std::function<void()> onClick) {
                footer.textButton(
                    {
                        .classes = {std::move(styleClass)},
                        .base = {.anchorPoint = Amethyst::vec2(1.0f, 0.5f),
                                 .position = Amethyst::UDim2(1.0f, -right, 0.5f, 0.0f),
                                 .size = Amethyst::UDim2::fromOffset(FOOTER_BUTTON_WIDTH, FOOTER_BUTTON_HEIGHT)},
                        .label = std::move(label),
                    },
                    [&onClick](Amethyst::TextButtonScope &button) {
                        button.component.track(button.component.onMouseButton1ClickCb.connect(std::move(onClick)));
                    });
            };
            addButton("Cancel", "generic-text-button", PAGE_PADDING_X + FOOTER_BUTTON_WIDTH + FOOTER_BUTTON_GAP, [this]() { cancelEdits(); });
            addButton("Apply", "accent-text-button", PAGE_PADDING_X, [this]() { applyEdits(); });
        });
}

void EditorSettingsWindow::selectCategory(std::optional<size_t> category)
{
    m_selectedCategory = category;
    m_searchField->clear();
    m_page->setScrollingFrameProperties({.canvasPosition = Amethyst::UDim2::fromOffset(0.0f, 0.0f)});
    refreshShownRows();
}

void EditorSettingsWindow::editSetting(const EditorSetting &setting, ConfigValue value)
{
    m_edited.set(setting.key, value);
    refreshValues();
}

void EditorSettingsWindow::applyEdits()
{
    for (const SettingRow &row : m_rows) {
        m_config->set(row.setting->key, m_edited.getValue(row.setting->key));
    }
    refreshValues();
    if (onApplied) {
        onApplied();
    }
}

void EditorSettingsWindow::cancelEdits()
{
    m_edited = *m_config;
    refreshValues();
}

bool EditorSettingsWindow::hasEdits() const
{
    return std::ranges::any_of(m_rows, [this](const SettingRow &row) {
        return m_edited.getValue(row.setting->key) != m_config->getValue(row.setting->key);
    });
}

void EditorSettingsWindow::refreshShownRows()
{
    const bool isSearching = !m_searchText.empty();
    std::vector<bool> isGroupShown(m_groupTitles.size(), false);
    std::vector<bool> isCategoryShown(m_categoryTitles.size(), false);
    // a chosen category keeps its title even when there is nothing in it
    if (!isSearching && m_selectedCategory.has_value()) {
        isCategoryShown[*m_selectedCategory] = true;
    }

    bool isAnyRowShown = false;
    for (const SettingRow &row : m_rows) {
        const size_t category = m_groupTitles[row.group].category;
        const bool isShown = isSearching ? row.searchText.find(m_searchText) != std::string::npos
                                         : !m_selectedCategory.has_value() || *m_selectedCategory == category;
        row.frame->setBaseProperties({.visible = isShown});
        if (isShown) {
            isGroupShown[row.group] = true;
            isCategoryShown[category] = true;
            isAnyRowShown = true;
        }
    }

    for (size_t i = 0; i < m_groupTitles.size(); i++) {
        m_groupTitles[i].frame->setBaseProperties({.visible = isGroupShown[i]});
    }
    for (size_t i = 0; i < m_categoryTitles.size(); i++) {
        m_categoryTitles[i]->setBaseProperties({.visible = isCategoryShown[i]});
        s_setButtonGuiState(*m_categoryButtons[i], Amethyst::GUI_STATE_ACTIVE, !isSearching && m_selectedCategory == i);
    }
    s_setButtonGuiState(*m_allCategoriesButton, Amethyst::GUI_STATE_ACTIVE, !isSearching && !m_selectedCategory.has_value());

    m_emptyLabel->setText(isSearching ? "No settings found" : "There is nothing to set here yet");
    m_emptyLabel->setBaseProperties({.visible = !isAnyRowShown});
}

void EditorSettingsWindow::refreshValues()
{
    for (SettingRow &row : m_rows) {
        const EditorSetting &setting = *row.setting;
        const ConfigValue &value = m_edited.getValue(setting.key);

        if (const ChoiceControl *choice = std::get_if<ChoiceControl>(&setting.control)) {
            row.dropdown->setText(std::string(choice->labels[s_getChoiceIndex(value, choice->labels.size())]));
        } else if (const bool *on = std::get_if<bool>(&value)) {
            row.shownToggle = *on;
        } else {
            row.shownNumber = std::get<int64_t>(value);
        }

        const bool isUsed = !setting.requirement.has_value() || m_edited.getValue(setting.requirement->key) == setting.requirement->value;
        row.control->setBaseProperties({.interactable = isUsed});
        row.control->markDirty();
        row.name->setBaseProperties({.interactable = isUsed});
        if (row.unit != nullptr) {
            row.unit->setBaseProperties({.interactable = isUsed});
        }
        if (row.description != nullptr) {
            row.description->setBaseProperties({.interactable = isUsed});
        }
        row.resetButton->setBaseProperties({
            .interactable = isUsed,
            .visible = value != EDITOR_CONFIG_TABLE[setting.key].fallback,
        });
    }

    const bool isEdited = hasEdits();
    m_footer->setBaseProperties({.visible = isEdited});
    m_page->setBaseProperties({.size = Amethyst::UDim2(1.0f, -SIDEBAR_WIDTH, 1.0f, isEdited ? -FOOTER_HEIGHT : 0.0f)});
}
