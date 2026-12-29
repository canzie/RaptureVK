#include "ScriptsPanel.h"

#include "ContentBrowserOperations.h"
#include "Icons.h"
#include "ui/AssetVisuals.h"
#include "ui/ControlTooltip.h"
#include "ui/controls/IconButton.h"
#include "ui/controls/SearchField.h"
#include "ui/menus/ContextMenuItems.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/core/utils/StringUtils.h>
#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/scene/Project.h>

#include <components/context_menu_item.h>
#include <components/text_input.h>
#include <components/text_label.h>
#include <components/ui_scope.h>

#include <algorithm>
#include <iterator>
#include <system_error>
#include <utility>

static constexpr float MARGIN = 8.0f;
static constexpr float SEARCH_FIELD_HEIGHT = 26.0f;
static constexpr float BUTTON_ROW_TOP = 38.0f;
static constexpr float BUTTON_SIZE = 24.0f;
static constexpr float BUTTON_ICON_SIZE = 14.0f;
static constexpr float BUTTON_GAP = 2.0f;
static constexpr float TREE_TOP = 66.0f;
static constexpr float ROW_HEIGHT = 26.0f;
static constexpr float INDENT = 14.0f;
static constexpr float CHEVRON_SIZE = 12.0f;
static constexpr float CHEVRON_PADDING = 4.0f;
static constexpr float ICON_SIZE = 14.0f;
static constexpr float ICON_GAP = 6.0f;
static constexpr float OPEN_NOTE_RIGHT = 10.0f;

static constexpr std::string_view BUTTON_CLASS = "content-browser-nav-button";
static constexpr std::string_view FOLDER_ICON_CLASS = "treeview-icon-folder";
static constexpr std::string_view EMPTY_FOLDER_ICON_CLASS = "scripts-empty-folder-icon";
static constexpr std::string_view NAME_CLASS = "scripts-name";
static constexpr std::string_view OPEN_NAME_CLASS = "scripts-name-open";
static constexpr std::string_view EMPTY_FOLDER_NAME_CLASS = "scripts-name-empty-folder";
static constexpr std::string_view OPEN_NOTE_CLASS = "scripts-open-note";
static constexpr std::string_view NAME_FIELD_CLASS = "property-input-field";

static std::string s_getScriptFileName(Rapture::AssetHandle script)
{
    return Rapture::AssetManager::getAssetMetadata(script).getSourcePath().filename().string();
}

static Rapture::AssetHandle s_findScriptAt(const std::filesystem::path &path)
{
    const Rapture::AssetHandle asset = Rapture::AssetManager::findAssetByPath(path);
    const bool isScript = asset != Rapture::INVALID_ASSET_HANDLE &&
                          Rapture::AssetManager::getAssetMetadata(asset).assetType == Rapture::ASSET_SCRIPT;
    return isScript ? asset : Rapture::INVALID_ASSET_HANDLE;
}

ScriptsPanel::ScriptsPanel(const WorkspaceContext &context)
    : Panel("Scripts", context), m_contentFolder(context.editor->project->getContentDirectory())
{
    m_icon = Icons::SVG_FOLDER;
}

void ScriptsPanel::onRootDestroyed()
{
    m_tree = nullptr;
    m_menu = nullptr;
    m_nameField = nullptr;
}

void ScriptsPanel::build(Amethyst::UIScope &scope)
{
    buildSearchField();
    buildButtonRow();
    buildTree(scope);

    m_menu = m_root->add<Amethyst::ContextMenu>();
    m_menu->setRowFactories({.separator = [] { return std::make_unique<SeparatorMenuItemView>(); }});
}

void ScriptsPanel::buildSearchField()
{
    auto *searchField = m_root->add<SearchField>("Search scripts");
    searchField->setBaseProperties({
        .position = Amethyst::UDim2::fromOffset(MARGIN, MARGIN),
        .size = Amethyst::UDim2(1.0f, -2.0f * MARGIN, 0.0f, SEARCH_FIELD_HEIGHT),
    });
    searchField->setOnTextChanged([this](const std::string &text) {
        m_loweredSearch = Rapture::StringUtils::toLowercase(text);
        requestRefresh();
    });
}

void ScriptsPanel::buildButtonRow()
{
    float left = MARGIN;
    const auto addButton = [this, &left](std::string_view icon, const ControlTooltip &tooltip, std::function<void()> onClicked) {
        auto *button = m_root->add<IconButton>(icon, BUTTON_ICON_SIZE, std::vector<std::string>{std::string(BUTTON_CLASS)});
        button->setBaseProperties({
            .position = Amethyst::UDim2::fromOffset(left, BUTTON_ROW_TOP),
            .size = Amethyst::UDim2::fromOffset(BUTTON_SIZE, BUTTON_SIZE),
        });
        button->track(button->onMouseButton1ClickCb.connect(std::move(onClicked)));
        ControlTooltip_attach(*button, tooltip);
        left += BUTTON_SIZE + BUTTON_GAP;
    };

    addButton(Icons::SVG_SCRIPT_PLUS, {.name = "New Script", .description = "Creates a script in the selected folder"},
              [this]() { createScript(getSelectedFolder()); });
    addButton(Icons::SVG_FOLDER_PLUS, {.name = "New Folder", .description = "Creates a folder in the selected folder"},
              [this]() { createFolder(getSelectedFolder()); });
    addButton(Icons::SVG_REFRESH, {.name = "Refresh", .description = "Reads the folders again"}, [this]() { requestRefresh(); });
}

void ScriptsPanel::buildTree(Amethyst::UIScope &scope)
{
    scope.treeView(
        {
            .base =
                {
                    .position = Amethyst::UDim2::fromOffset(0.0f, TREE_TOP),
                    .size = Amethyst::UDim2(1.0f, 0.0f, 1.0f, -TREE_TOP),
                },
            .treeView = {.rowHeight = ROW_HEIGHT,
                         .cellPadding = Amethyst::UDim4{{0.0f, 0.0f}},
                         .showColumnSeparators = false,
                         .disclosureTriangleSize = CHEVRON_SIZE,
                         .disclosureTrianglePadding = CHEVRON_PADDING,
                         .indentPerLevel = INDENT,
                         .fillRows = false,
                         .showHeader = false},
        },
        [this](Amethyst::TreeViewScope &tree) {
            m_tree = &tree.component;
            tree.column("", 1.0f);
        });

    m_tree->onRowClicked = [this](uint32_t row) { onRowClicked(row); };
    m_tree->onRowRightClicked = [this](uint32_t row, Amethyst::vec2 position) { showEntryMenu(row, position); };
    m_tree->onEmptySpaceRightClicked = [this](Amethyst::vec2 position) { showContentFolderMenu(position); };
    m_tree->onRowToggled = [this](uint32_t row, bool expanded) {
        // a search opens every folder it found something in, which says nothing about the tree without it
        if (m_loweredSearch.empty() && expanded != isExpanded(m_entries[row])) {
            m_expandedByHand[m_entries[row].path] = expanded;
        }
    };
}

void ScriptsPanel::setOpenScripts(std::set<Rapture::AssetHandle> openScripts)
{
    m_openScripts = std::move(openScripts);
    requestRefresh();
}

void ScriptsPanel::setShownScript(Rapture::AssetHandle script)
{
    if (m_shownScript != script) {
        m_shownScript = script;
        m_selectedFolder.clear();
        showSelectedRow();
    }
}

std::filesystem::path ScriptsPanel::getSelectedFolder() const
{
    if (!m_selectedFolder.empty()) {
        return m_selectedFolder;
    }
    if (m_shownScript != Rapture::INVALID_ASSET_HANDLE) {
        return Rapture::AssetManager::getAssetMetadata(m_shownScript).getSourcePath().parent_path();
    }
    return m_contentFolder;
}

void ScriptsPanel::onUpdate(float dt)
{
    RAPTURE_PROFILE_FUNCTION();

    (void)dt;
    if (m_tree == nullptr) {
        return;
    }

    if (m_hasNewName) {
        applyNewName();
    }
    if (m_needsRefresh) {
        refresh();
    }
}

bool ScriptsPanel::readFolder(const std::filesystem::path &folder, uint16_t depth)
{
    std::vector<std::filesystem::path> folders;
    std::vector<std::filesystem::path> scripts;
    std::error_code ec;
    for (const auto &entry : std::filesystem::directory_iterator(folder, ec)) {
        if (entry.is_directory()) {
            folders.push_back(entry.path());
        } else if (s_findScriptAt(entry.path()) != Rapture::INVALID_ASSET_HANDLE) {
            scripts.push_back(entry.path());
        }
    }
    std::ranges::sort(folders);
    std::ranges::sort(scripts);

    const size_t folderIndex = m_entries.size();
    m_entries.push_back({.path = folder, .depth = depth});
    const auto childDepth = static_cast<uint16_t>(depth + 1);

    bool holdsScripts = false;
    for (const std::filesystem::path &child : folders) {
        holdsScripts |= readFolder(child, childDepth);
    }
    for (const std::filesystem::path &path : scripts) {
        const Rapture::AssetHandle script = s_findScriptAt(path);
        if (Rapture::StringUtils::toLowercase(s_getScriptFileName(script)).find(m_loweredSearch) != std::string::npos) {
            m_entries.push_back({.path = path, .script = script, .depth = childDepth});
            holdsScripts = true;
        }
    }

    m_entries[folderIndex].holdsScripts = holdsScripts;
    const bool isLeftOutOfSearch = !m_loweredSearch.empty() && !holdsScripts;
    if (isLeftOutOfSearch) {
        m_entries.resize(folderIndex);
    }
    return holdsScripts;
}

void ScriptsPanel::refresh()
{
    m_needsRefresh = false;
    m_nameField = nullptr;
    m_tree->clear();
    m_entries.clear();
    readFolder(m_contentFolder, 0);

    for (uint32_t row = 0; row < m_entries.size(); row++) {
        m_tree->addRow(m_entries[row].depth);
        buildRow(row);
    }
    if (m_loweredSearch.empty()) {
        for (uint32_t row = 0; row < m_entries.size(); row++) {
            if (m_entries[row].isFolder() && !isExpanded(m_entries[row])) {
                m_tree->collapse(row);
            }
        }
    }
    showSelectedRow();
}

bool ScriptsPanel::isExpanded(const Entry &folder) const
{
    const auto byHand = m_expandedByHand.find(folder.path);
    if (byHand != m_expandedByHand.end()) {
        return byHand->second;
    }
    return folder.holdsScripts || folder.path == m_contentFolder;
}

void ScriptsPanel::showSelectedRow()
{
    if (m_tree == nullptr) {
        return;
    }

    auto selected = m_entries.end();
    if (!m_selectedFolder.empty()) {
        selected = std::ranges::find(m_entries, m_selectedFolder, &Entry::path);
    } else if (m_shownScript != Rapture::INVALID_ASSET_HANDLE) {
        selected = std::ranges::find(m_entries, m_shownScript, &Entry::script);
    }

    const bool isListed = selected != m_entries.end();
    m_tree->selectedRow = isListed ? static_cast<int32_t>(selected - m_entries.begin()) : Amethyst::TreeView::NO_ROW_SELECTION;
    if (!isListed) {
        m_selectedFolder.clear();
    }
    m_tree->markDirty();
}

void ScriptsPanel::buildRow(uint32_t row)
{
    const Entry &entry = m_entries[row];
    const bool isOpen = m_openScripts.contains(entry.script);

    std::string_view nameClass = isOpen ? OPEN_NAME_CLASS : NAME_CLASS;
    if (entry.isFolder()) {
        nameClass = entry.holdsScripts ? NAME_CLASS : EMPTY_FOLDER_NAME_CLASS;
    }

    auto cell = std::make_unique<Amethyst::Frame>();
    cell->setBaseProperties({.size = Amethyst::UDim2::fromScale(1.0f, 1.0f)});
    cell->setBaseStyleProperties({.backgroundTransparency = 1.0f});
    cell->propagate(Amethyst::INTERACTION_CATEGORY_ALL);

    Amethyst::UIScope scope(*cell);
    const Amethyst::BasePropertiesArgs iconPlace = {
        .anchorPoint = Amethyst::vec2(0.0f, 0.5f),
        .interactable = false,
        .position = Amethyst::UDim2::fromScale(0.0f, 0.5f),
        .size = Amethyst::UDim2::fromOffset(ICON_SIZE, ICON_SIZE),
    };
    if (entry.isFolder()) {
        scope.imageLabel({
            .classes = {std::string(entry.holdsScripts ? FOLDER_ICON_CLASS : EMPTY_FOLDER_ICON_CLASS)},
            .base = iconPlace,
            .svg = Icons::SVG_FOLDER,
        });
    } else {
        scope.imageLabel({
            .base = iconPlace,
            .image = {.imageColor = Amethyst::Color4(Asset_colorForType(Rapture::ASSET_SCRIPT), 1.0f)},
            .svg = Icons::SVG_SCRIPT,
        });
    }

    const float nameLeft = ICON_SIZE + ICON_GAP;
    if (!m_renamedPath.empty() && m_renamedPath == entry.path) {
        addNameField(scope, entry, nameLeft);
        m_tree->nextCell(std::move(cell));
        m_nameField->focus();
        m_nameField->selectAll();
        return;
    }

    scope.textLabel({
        .classes = {std::string(nameClass)},
        .base = {.interactable = false,
                 .position = Amethyst::UDim2::fromOffset(nameLeft, 0.0f),
                 .size = Amethyst::UDim2(1.0f, -nameLeft, 1.0f, 0.0f)},
        .text = {.textTruncate = Amethyst::TextTruncate::ELLIPSIS},
        .label = entry.isFolder() ? entry.path.filename().string() : s_getScriptFileName(entry.script),
    });
    if (isOpen) {
        scope.textLabel({
            .classes = {std::string(OPEN_NOTE_CLASS)},
            .base = {.anchorPoint = Amethyst::vec2(1.0f, 0.0f),
                     .automaticSize = Amethyst::AutomaticSize::X,
                     .interactable = false,
                     .position = Amethyst::UDim2(1.0f, -OPEN_NOTE_RIGHT, 0.0f, 0.0f),
                     .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
            .label = "open",
        });
    }
    m_tree->nextCell(std::move(cell));
}

void ScriptsPanel::addNameField(Amethyst::UIScope &cell, const Entry &entry, float left)
{
    m_nameField = cell.get().add<Amethyst::TextInput>();
    m_nameField->addClass(NAME_FIELD_CLASS);
    m_nameField->setText(ContentBrowserOperations::getName(entry.path));
    m_nameField->setBaseProperties({
        .position = Amethyst::UDim2::fromOffset(left, 0.0f),
        .size = Amethyst::UDim2(1.0f, -left, 1.0f, 0.0f),
    });

    // applied on the next update, as it rebuilds the tree this field is in
    const auto takeName = [this, field = m_nameField]() {
        if (m_nameField == field) {
            m_newName = field->getText();
            m_hasNewName = true;
        }
    };
    m_nameField->onEnterPressed = takeName;
    m_nameField->onFocusLost = takeName;
}

void ScriptsPanel::onRowClicked(uint32_t row)
{
    const Entry &entry = m_entries[row];
    if (entry.isFolder()) {
        m_selectedFolder = entry.path;
    } else {
        m_selectedFolder.clear();
        onScriptClicked(entry.script);
    }
    showSelectedRow();
}

void ScriptsPanel::showEntryMenu(uint32_t row, Amethyst::vec2 position)
{
    const Entry entry = m_entries[row];
    if (entry.isFolder()) {
        m_selectedFolder = entry.path;
    }
    showSelectedRow();
    if (entry.path == m_contentFolder) {
        showContentFolderMenu(position);
        return;
    }

    std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> items;
    items.push_back(Amethyst::makeActionItem("Rename", [this, path = entry.path]() { startRenaming(path); }));
    // TODO: delete the script or folder
    items.push_back(Amethyst::makeActionItem("Delete", [] {}));
    if (!entry.isFolder()) {
        items.push_back(Amethyst::makeActionItem(
            "Show in Content Browser", [this, script = entry.script]() { m_context.editor->showAssetInContentBrowser(script); }));
    }
    items.push_back(SeparatorMenuItem::create());
    std::ranges::move(buildCreateItems(entry.isFolder() ? entry.path : entry.path.parent_path()), std::back_inserter(items));
    openMenu(std::move(items), position);
}

void ScriptsPanel::showContentFolderMenu(Amethyst::vec2 position)
{
    openMenu(buildCreateItems(m_contentFolder), position);
}

void ScriptsPanel::openMenu(std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> items, Amethyst::vec2 position)
{
    m_menu->setItems(std::move(items));
    m_menu->showAt(position);
}

std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> ScriptsPanel::buildCreateItems(const std::filesystem::path &folder)
{
    std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> items;
    items.push_back(Amethyst::makeActionItem("New Script", [this, folder]() { createScript(folder); }));
    items.push_back(Amethyst::makeActionItem("New Folder", [this, folder]() { createFolder(folder); }));
    return items;
}

void ScriptsPanel::createScript(const std::filesystem::path &folder)
{
    const Rapture::AssetHandle script = createScriptIn(folder);
    if (script != Rapture::INVALID_ASSET_HANDLE) {
        m_expandedByHand[folder] = true;
        startRenaming(Rapture::AssetManager::getAssetMetadata(script).assetPath);
    }
}

void ScriptsPanel::createFolder(const std::filesystem::path &folder)
{
    const std::string name = ContentBrowserOperations::getUnusedFolderName(folder);
    if (ContentBrowserOperations::createFolder(folder, name)) {
        m_expandedByHand[folder] = true;
        startRenaming(folder / name);
    }
}

void ScriptsPanel::startRenaming(const std::filesystem::path &path)
{
    m_renamedPath = path;
    requestRefresh();
}

void ScriptsPanel::applyNewName()
{
    m_hasNewName = false;
    const std::filesystem::path path = std::exchange(m_renamedPath, {});
    if (!m_newName.empty() && m_newName != ContentBrowserOperations::getName(path)) {
        ContentBrowserOperations::rename(path, m_newName);
    }
    requestRefresh();
}
