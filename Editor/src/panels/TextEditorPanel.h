#ifndef RAPTURE__TEXT_EDITOR_PANEL_H
#define RAPTURE__TEXT_EDITOR_PANEL_H

#include "panels/Panel.h"
#include "text/LuaHighlightedText.h"
#include "text/TextBuffer.h"
#include "ui/code/CodeView.h"

#include <amethyst/Amethyst.h>

#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/core/events/Events.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

class FindBar;

/**
 * @brief Edits the Lua of one script
 */
class TextEditorPanel : public Panel {
  public:
    std::string_view typeName() const override { return "TextEditorPanel"; }
    TextEditorPanel(const WorkspaceContext &context, std::string title);
    ~TextEditorPanel() override;

    void onUpdate(float dt) override;
    void onConfigChanged() override;

    /**
     * @brief Read a script's Lua file into the editor, replacing whatever it holds.
     * @param handle The script asset whose Lua to edit
     * @return Whether the Lua file could be read
     */
    bool openScript(Rapture::AssetHandle handle);

    Rapture::AssetHandle getScript() const { return m_script; }

    /**
     * @brief Puts the cursor at the start of a line and brings the line into view.
     * @param line The line, counted from 1
     */
    void showLine(uint32_t line);

    /**
     * @brief Write the contents back to where they were read from.
     * @return Whether they could be written
     */
    bool save();

    /**
     * @brief The Lua file being edited, wherever it is now
     */
    std::filesystem::path getPath() const;

    /**
     * @brief Whether there are edits that have not been written back.
     */
    bool isModified() const { return m_buffer.revision() != m_savedRevision; }

    /**
     * @brief Marks the lines something is wrong with
     * @param lines The lines counted from 0, replacing those marked before
     */
    void setErrorLines(std::vector<uint64_t> lines);

  public:
    /// Called with the contents once they were written to the file
    std::function<void(std::string_view)> onSaved;

  protected:
    void build(Amethyst::UIScope &scope) override;
    void onRootDestroyed() override;

  private:
    /**
     * @brief How many columns the settings move a line in by, at least 1
     */
    uint32_t getIndentWidth() const;
    void insertIndent();
    void refreshIndentation();

    void buildStatusLine(Amethyst::UIScope &scope);

    /**
     * @brief Handles the keys the text area does not know what to do with here
     * @param event The key
     * @return Whether it was handled
     */
    bool onEditorKey(const Amethyst::KeyEvent &event);

    /**
     * @brief Works out again what depends on the text
     */
    void refreshAfterEdit();
    void refreshStatusLine();

    void openFindBar();
    void closeFindBar();

    /**
     * @brief Looks for the searched text again
     */
    void findMatches();

    /**
     * @brief Goes to the first match at or behind the cursor
     */
    void showMatchFromCursor();

    /**
     * @brief Goes to a match a number of matches further, going around at the ends
     * @param count How many matches further, negative to go back
     */
    void stepToMatch(int64_t count);

  private:
    TextBuffer m_buffer;
    LuaHighlightedText m_code{m_buffer};
    Rapture::AssetHandle m_script = Rapture::INVALID_ASSET_HANDLE;
    uint64_t m_savedRevision = 0;

    size_t m_errorCount = 0;
    uint64_t m_refreshedRevision = UINT64_MAX;

    CodeView *m_view = nullptr;
    Rapture::EventSubscription m_assetRenamedListener;

    FindBar *m_findBar = nullptr;
    bool m_isFindBarOpen = false;
    std::vector<Amethyst::TextRange> m_matches;
    size_t m_currentMatch = 0;

    Amethyst::Frame *m_errorDot = nullptr;
    Amethyst::TextLabel *m_errorLabel = nullptr;
    Amethyst::TextLabel *m_unsavedLabel = nullptr;
    Amethyst::TextLabel *m_cursorLabel = nullptr;
    Amethyst::TextLabel *m_indentationLabel = nullptr;
    Amethyst::TextLabel *m_lineEndingLabel = nullptr;
};

#endif // RAPTURE__TEXT_EDITOR_PANEL_H
