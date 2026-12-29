#ifndef RAPTURE__EDITOR_SETTINGS_WINDOW_H
#define RAPTURE__EDITOR_SETTINGS_WINDOW_H

#include "app/EditorConfig.h"

#include <amethyst/Amethyst.h>
#include <components/popup.h>
#include <components/ui_scope.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class IconButton;
class IconLabelButton;
class SearchField;
struct EditorSetting;

/**
 * @brief The window floating over the editor its own settings are changed in, which changes the config only once the
 * edits are applied
 */
class EditorSettingsWindow {
  public:
    /**
     * @brief Builds the window, closed, as a child of a frame
     * @param parent The frame the window belongs to, which it is destroyed with
     * @param config The config the settings are read from and applied to, which has to outlive this
     */
    EditorSettingsWindow(Amethyst::Frame &parent, EditorConfig &config);
    ~EditorSettingsWindow();

    EditorSettingsWindow(const EditorSettingsWindow &) = delete;
    EditorSettingsWindow &operator=(const EditorSettingsWindow &) = delete;

    /**
     * @brief Opens the window in the middle of the editor, showing the settings that are applied
     */
    void open();

    /**
     * @brief Closes the window, dropping the edits that were not applied
     */
    void close();

  public:
    /// Called once edits were written to the config
    std::function<void()> onApplied;

  private:
    struct SettingRow {
        const EditorSetting *setting = nullptr;
        size_t group = 0;
        std::string searchText;

        Amethyst::Frame *frame = nullptr;
        Amethyst::TextLabel *name = nullptr;
        Amethyst::TextLabel *description = nullptr;
        Amethyst::TextLabel *unit = nullptr;
        Amethyst::UIObject *control = nullptr;
        Amethyst::Dropdown *dropdown = nullptr;
        IconButton *resetButton = nullptr;

        int64_t shownNumber = 0;
        bool shownToggle = false;
    };

    struct GroupTitle {
        size_t category = 0;
        Amethyst::Frame *frame = nullptr;
    };

    void buildSidebar(Amethyst::UIScope &body);
    void buildPage(Amethyst::UIScope &body);
    void buildFooter(Amethyst::UIScope &body);

    /**
     * @brief Adds the button a category is chosen with
     * @param sidebar The scope of the list the button is added to
     * @param category The category, empty for all of them
     */
    void addCategoryButton(Amethyst::UIScope &sidebar, std::optional<size_t> category);
    void addSettingRow(Amethyst::UIScope &page, const EditorSetting &setting, std::string_view searchPrefix);
    void addControl(Amethyst::UIScope &rowScope, SettingRow &row);

    void selectCategory(std::optional<size_t> category);

    /**
     * @brief Changes a setting without applying it yet
     * @param setting The setting to change
     * @param value The value it takes
     */
    void editSetting(const EditorSetting &setting, ConfigValue value);
    void applyEdits();
    void cancelEdits();
    bool hasEdits() const;

    /**
     * @brief Shows the rows that belong to the chosen category, or that match the search
     */
    void refreshShownRows();

    /**
     * @brief Shows the edited values, which rows are locked, and the buttons that apply or cancel
     */
    void refreshValues();

  private:
    EditorConfig *m_config = nullptr;
    EditorConfig m_edited;

    std::optional<size_t> m_selectedCategory = 0;
    std::string m_searchText;

    Amethyst::Popup *m_window = nullptr;
    Amethyst::EventConnection m_windowDestroyConn;
    SearchField *m_searchField = nullptr;
    Amethyst::ScrollingFrame *m_page = nullptr;
    Amethyst::Frame *m_footer = nullptr;
    Amethyst::TextLabel *m_emptyLabel = nullptr;
    IconLabelButton *m_allCategoriesButton = nullptr;
    std::vector<IconLabelButton *> m_categoryButtons;
    std::vector<Amethyst::TextLabel *> m_categoryTitles;
    std::vector<GroupTitle> m_groupTitles;
    // the controls point at the values in here, so a row never moves
    std::deque<SettingRow> m_rows;
};

#endif // RAPTURE__EDITOR_SETTINGS_WINDOW_H
