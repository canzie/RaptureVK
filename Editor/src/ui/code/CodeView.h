#ifndef RAPTURE__CODE_VIEW_H
#define RAPTURE__CODE_VIEW_H

#include "text/LuaHighlightedText.h"

#include <amethyst/Amethyst.h>
#include <components/frame.h>
#include <components/text_area.h>
#include <components/text_label.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

/**
 * @brief Something wrong with a line of code
 */
struct CodeError {
    /// Counted from 0
    uint64_t line = 0;
    std::string message;

    bool operator==(const CodeError &) const = default;
};

/**
 * @brief Shows and edits Lua, with line numbers beside it and marks on what stands out
 */
class CodeView : public Amethyst::Frame {
  public:
    /**
     * @brief Creates a view of a script
     * @param code The script, which must outlive every use of the view but not the view itself
     */
    explicit CodeView(LuaHighlightedText &code);

    Amethyst::TextArea &getTextArea() { return *m_text; }
    const Amethyst::TextArea &getTextArea() const { return *m_text; }

    /**
     * @brief Marks the lines something is wrong with
     * @param errors What is wrong, replacing what was marked before
     */
    void setErrors(std::vector<CodeError> errors);

    /**
     * @brief Highlights places in the text
     * @param matches The places, in order, replacing those highlighted before
     * @param currentMatch The one that stands out from the others
     */
    void setMatches(std::vector<Amethyst::TextRange> matches, size_t currentMatch);

    /**
     * @brief Sets how wide a tab is and how far apart the indentation guides are
     * @param columns The number of columns
     */
    void setIndentWidth(uint32_t columns);

    /**
     * @brief Puts the cursor somewhere and brings its line into view, with some lines around it
     * @param position Where the cursor goes
     */
    void showPosition(Amethyst::TextPosition position);

    /**
     * @brief How many lines fit in the view, 0 before the first draw
     */
    uint64_t getVisibleLineCount() const;

    /**
     * @brief Moves the line numbers and marks to where their lines are now, called once per frame
     */
    void updateMarks();

  private:
    /**
     * @brief Everything the place and look of the marks depends on
     */
    struct MarkState {
        uint64_t revision = UINT64_MAX;
        uint64_t firstLine = 0;
        uint64_t cursorLine = 0;
        uint64_t marksRevision = 0;
        /// Where the first visible line starts in this view, moved by scrolling sideways
        Amethyst::vec2 textStart = {0.0f, 0.0f};
        Amethyst::vec2 size = {0.0f, 0.0f};
        float lineHeight = 0.0f;

        bool operator==(const MarkState &) const = default;
    };

    struct LineNumber {
        Amethyst::TextLabel *label = nullptr;
        uint64_t line = UINT64_MAX;
        bool isCurrent = false;
    };

    struct MarkFrame {
        Amethyst::Frame *frame = nullptr;
        std::string_view styleClass;
    };

    void addLineNumber();
    void showLineNumbers(uint64_t lastLine);

    /**
     * @brief Where a position in the text is drawn in this view
     */
    Amethyst::vec2 getPointInView(Amethyst::TextPosition position) const;

    /**
     * @brief Places a colored rectangle over the ones placed before it
     * @param position Its top left corner in this view
     * @param size Its size
     * @param styleClass The theme class it takes its color from, which must outlive this
     */
    void placeMark(Amethyst::vec2 position, Amethyst::vec2 size, std::string_view styleClass);
    void placeLineMarks(uint64_t lastLine);
    void placeIndentGuides(uint64_t line);
    void placeMatches(uint64_t lastLine);
    void placeErrorUnderlines(uint64_t lastLine);

    /**
     * @brief The line whose indentation a line's guides follow, which for an empty line is one of those around it
     */
    uint64_t getLineGuidesFollow(uint64_t line) const;

  private:
    LuaHighlightedText &m_code;
    Amethyst::TextArea *m_text = nullptr;
    std::vector<MarkFrame> m_markFrames;
    size_t m_placedMarkCount = 0;
    std::vector<LineNumber> m_lineNumbers;

    std::vector<CodeError> m_errors;
    std::vector<Amethyst::TextRange> m_matches;
    size_t m_currentMatch = 0;
    uint32_t m_indentWidth = 4;

    uint64_t m_marksRevision = 0;
    MarkState m_shownState;
};

#endif // RAPTURE__CODE_VIEW_H
