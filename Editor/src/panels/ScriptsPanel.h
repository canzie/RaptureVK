#ifndef RAPTURE__SCRIPTS_PANEL_H
#define RAPTURE__SCRIPTS_PANEL_H

#include "panels/Panel.h"

#include <components/context_menu.h>
#include <components/tree_view.h>
#include <rapture/assets/asset_manager/AssetCommon.h>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace Amethyst {
class TextInput;
} // namespace Amethyst

/**
 * @brief The project's folders with the scripts in them
 */
class ScriptsPanel : public Panel {
  public:
    std::string_view typeName() const override { return "ScriptsPanel"; }
    explicit ScriptsPanel(const WorkspaceContext &context);

    void onUpdate(float dt) override;

    /**
     * @brief Reads the folders again before the next frame
     */
    void requestRefresh() { m_needsRefresh = true; }

    /**
     * @brief Tells which scripts are open
     * @param openScripts The scripts
     */
    void setOpenScripts(std::set<Rapture::AssetHandle> openScripts);

    /**
     * @brief Tells which script is in front
     * @param script The script, INVALID_ASSET_HANDLE for none
     */
    void setShownScript(Rapture::AssetHandle script);

    /**
     * @brief The folder that is selected, or the one the selected script is in
     * @return The folder, the content folder when nothing is selected
     */
    std::filesystem::path getSelectedFolder() const;

  public:
    std::function<void(Rapture::AssetHandle)> onScriptClicked;
    /// Creates a script in a folder and returns it, INVALID_ASSET_HANDLE if it could not be created
    std::function<Rapture::AssetHandle(const std::filesystem::path &)> createScriptIn;
    /// Called after the folders were read again
    std::function<void()> onRefreshed;

  protected:
    void build(Amethyst::UIScope &scope) override;
    void onRootDestroyed() override;
    void onShown() override { requestRefresh(); }

  private:
    /**
     * @brief A folder, or a script asset
     */
    struct Entry {
        std::filesystem::path path;
        /// INVALID_ASSET_HANDLE for a folder
        Rapture::AssetHandle script = Rapture::INVALID_ASSET_HANDLE;
        uint16_t depth = 0;
        /// Whether a folder has a script anywhere below it
        bool holdsScripts = false;

        bool isFolder() const { return script == Rapture::INVALID_ASSET_HANDLE; }
    };

    void buildSearchBar();
    void buildTree(Amethyst::UIScope &scope);

    /**
     * @brief Reads a folder and everything below it into the entries
     * @return Whether there is a script in it
     */
    bool readFolder(const std::filesystem::path &folder, uint16_t depth);
    void refresh();
    void showSelectedRow();
    bool isExpanded(const Entry &folder) const;

    void buildRow(uint32_t row);
    void addNameField(Amethyst::UIScope &cell, const Entry &entry, float left);

    void onRowClicked(uint32_t row);
    void showEntryMenu(uint32_t row, Amethyst::vec2 position);
    void showContentFolderMenu(Amethyst::vec2 position);
    void openMenu(std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> items, Amethyst::vec2 position);

    /**
     * @brief The menu items that create something in a folder
     */
    std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> buildCreateItems(const std::filesystem::path &folder);
    void createScript(const std::filesystem::path &folder);
    void createFolder(const std::filesystem::path &folder);

    void startRenaming(const std::filesystem::path &path);
    void applyNewName();

  private:
    Amethyst::TreeView *m_tree = nullptr;
    Amethyst::ContextMenu *m_menu = nullptr;

    std::filesystem::path m_contentFolder;
    /// One for each row of the tree
    std::vector<Entry> m_entries;
    /// The folders that were opened or closed by hand
    std::map<std::filesystem::path, bool> m_expandedByHand;
    /// Empty while a script is selected
    std::filesystem::path m_selectedFolder;
    std::set<Rapture::AssetHandle> m_openScripts;
    Rapture::AssetHandle m_shownScript = Rapture::INVALID_ASSET_HANDLE;
    std::string m_loweredSearch;
    bool m_needsRefresh = true;

    /// Empty while nothing is being renamed
    std::filesystem::path m_renamedPath;
    Amethyst::TextInput *m_nameField = nullptr;
    std::string m_newName;
    bool m_hasNewName = false;
};

#endif // RAPTURE__SCRIPTS_PANEL_H
