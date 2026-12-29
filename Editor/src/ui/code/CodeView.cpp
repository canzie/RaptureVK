#include "ui/code/CodeView.h"

#include <rapture/core/utils/TracyProfiler.h>

#include <algorithm>
#include <string_view>

static constexpr float GUTTER_WIDTH = 58.0f;
static constexpr float GUTTER_LINE_WIDTH = 1.0f;
static constexpr float LINE_NUMBER_WIDTH = 44.0f;
static constexpr float ERROR_DOT_SIZE = 7.0f;
static constexpr float ERROR_DOT_CENTER = 51.0f;
static constexpr float TEXT_LEFT_PADDING = 14.0f;
static constexpr float TEXT_TOP_PADDING = 8.0f;
static constexpr float INDENT_GUIDE_WIDTH = 1.0f;
static constexpr float ERROR_UNDERLINE_HEIGHT = 1.0f;
static constexpr float ERROR_UNDERLINE_BOTTOM_GAP = 2.0f;

static constexpr int32_t MARKS_Z_INDEX = 0;
static constexpr int32_t TEXT_Z_INDEX = 1;

static constexpr std::string_view VIEW_CLASS = "code-view";
static constexpr std::string_view TEXT_CLASS = "code-view-text";
static constexpr std::string_view GUTTER_LINE_CLASS = "code-view-gutter-line";
static constexpr std::string_view LINE_NUMBER_CLASS = "code-view-line-number";
static constexpr std::string_view CURRENT_LINE_NUMBER_CLASS = "code-view-line-number-current";
static constexpr std::string_view CURRENT_LINE_CLASS = "code-view-current-line";
static constexpr std::string_view ERROR_LINE_CLASS = "code-view-error-line";
static constexpr std::string_view ERROR_DOT_CLASS = "code-view-error-dot";
static constexpr std::string_view ERROR_UNDERLINE_CLASS = "code-view-error-underline";
static constexpr std::string_view INDENT_GUIDE_CLASS = "code-view-indent-guide";
static constexpr std::string_view MATCH_CLASS = "code-view-match";
static constexpr std::string_view CURRENT_MATCH_CLASS = "code-view-match-current";

/**
 * @brief The columns of a line an error is about, those of the name its message quotes or else the whole line
 */
static Amethyst::TextRange s_findErrorRange(std::string_view line, const CodeError &error)
{
    const size_t opening = error.message.find('\'');
    const size_t closing = opening != std::string::npos ? error.message.find('\'', opening + 1) : std::string::npos;
    if (closing != std::string::npos && closing > opening + 1) {
        const std::string_view quoted = std::string_view(error.message).substr(opening + 1, closing - opening - 1);
        if (const size_t start = line.find(quoted); start != std::string_view::npos) {
            return {{error.line, start}, {error.line, start + quoted.size()}};
        }
    }

    const size_t first = line.find_first_not_of(" \t");
    if (first == std::string_view::npos) {
        return {{error.line, 0}, {error.line, 0}};
    }
    return {{error.line, first}, {error.line, line.find_last_not_of(" \t") + 1}};
}

static bool s_isBlank(std::string_view line)
{
    return line.find_first_not_of(" \t") == std::string_view::npos;
}

/**
 * @brief How many columns are before the first character of a line
 */
static uint32_t s_countIndentColumns(std::string_view line, uint32_t tabWidth)
{
    uint32_t columns = 0;
    for (char character : line) {
        if (character == '\t') {
            columns += tabWidth - columns % tabWidth;
        } else if (character == ' ') {
            columns++;
        } else {
            break;
        }
    }
    return columns;
}

CodeView::CodeView(LuaHighlightedText &code) : m_code(code)
{
    addClass(VIEW_CLASS);
    setBaseProperties({.clipsDescendants = true});

    auto *gutterLine = add<Amethyst::Frame>();
    gutterLine->addClass(GUTTER_LINE_CLASS);
    gutterLine->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
    gutterLine->setBaseProperties({
        .position = Amethyst::UDim2::fromOffset(GUTTER_WIDTH - GUTTER_LINE_WIDTH, 0.0f),
        .size = Amethyst::UDim2(0.0f, GUTTER_LINE_WIDTH, 1.0f, 0.0f),
    });

    m_text = add<Amethyst::TextArea>();
    m_text->addClass(TEXT_CLASS);
    m_text->setBaseProperties({
        .clipsDescendants = true,
        .padding = Amethyst::UDim4{.top = Amethyst::UDim::fromOffset(TEXT_TOP_PADDING), .left = Amethyst::UDim::fromOffset(TEXT_LEFT_PADDING)},
        .position = Amethyst::UDim2::fromOffset(GUTTER_WIDTH, 0.0f),
        .size = Amethyst::UDim2(1.0f, -GUTTER_WIDTH, 1.0f, 0.0f),
        .zIndex = TEXT_Z_INDEX,
    });
    m_text->setSource(&m_code);
}

void CodeView::setErrors(std::vector<CodeError> errors)
{
    if (m_errors != errors) {
        m_errors = std::move(errors);
        m_marksRevision++;
    }
}

void CodeView::setMatches(std::vector<Amethyst::TextRange> matches, size_t currentMatch)
{
    m_matches = std::move(matches);
    m_currentMatch = currentMatch;
    m_marksRevision++;
}

void CodeView::setIndentWidth(uint32_t columns)
{
    m_indentWidth = columns;
    m_text->setTextAreaProperties({.tabSize = static_cast<float>(columns)});
    m_marksRevision++;
}

uint64_t CodeView::getVisibleLineCount() const
{
    const float lineHeight = m_text->getLineHeight();
    return lineHeight > 0.0f ? static_cast<uint64_t>(std::max(0.0f, m_text->absoluteContentSize.y) / lineHeight) : 0;
}

void CodeView::showPosition(Amethyst::TextPosition position)
{
    const uint64_t firstLine = m_text->getFirstVisibleLine();
    const uint64_t visibleLines = getVisibleLineCount();
    const bool isInView = position.line >= firstLine && position.line < firstLine + visibleLines;
    if (!isInView) {
        const uint64_t linesAbove = visibleLines / 3;
        m_text->scrollToLine(position.line > linesAbove ? position.line - linesAbove : 0);
    }
    m_text->setCursorPosition(position);
}

Amethyst::vec2 CodeView::getPointInView(Amethyst::TextPosition position) const
{
    return m_text->getPointOf(position) - absolutePosition;
}

void CodeView::updateMarks()
{
    RAPTURE_PROFILE_FUNCTION();

    const float lineHeight = m_text->getLineHeight();
    if (lineHeight <= 0.0f || absoluteSize.y <= 0.0f) {
        return;
    }

    const uint64_t firstLine = m_text->getFirstVisibleLine();
    const MarkState state = {
        .revision = m_code.revision(),
        .firstLine = firstLine,
        .cursorLine = m_text->getCursorPosition().line,
        .marksRevision = m_marksRevision,
        .textStart = getPointInView({firstLine, 0}),
        .size = absoluteSize,
        .lineHeight = lineHeight,
    };
    if (state == m_shownState) {
        return;
    }
    m_shownState = state;

    // the last line in view may be cut off
    const uint64_t lastLine = std::min(firstLine + getVisibleLineCount(), m_code.lineCount() - 1);

    m_placedMarkCount = 0;
    placeLineMarks(lastLine);
    for (uint64_t line = firstLine; line <= lastLine; line++) {
        placeIndentGuides(line);
    }
    placeMatches(lastLine);
    placeErrorUnderlines(lastLine);
    for (size_t i = m_placedMarkCount; i < m_markFrames.size(); i++) {
        m_markFrames[i].frame->setBaseProperties({.visible = false});
    }

    showLineNumbers(lastLine);
}

void CodeView::addLineNumber()
{
    auto *label = add<Amethyst::TextLabel>();
    label->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
    label->addClass(LINE_NUMBER_CLASS);
    label->setBaseProperties({.zIndex = TEXT_Z_INDEX});
    m_lineNumbers.push_back({.label = label});
}

void CodeView::showLineNumbers(uint64_t lastLine)
{
    const uint64_t firstLine = m_shownState.firstLine;
    const size_t shownCount = lastLine - firstLine + 1;
    while (m_lineNumbers.size() < shownCount) {
        addLineNumber();
    }

    for (size_t i = 0; i < m_lineNumbers.size(); i++) {
        LineNumber &number = m_lineNumbers[i];
        const uint64_t line = firstLine + i;
        if (i >= shownCount) {
            number.label->setBaseProperties({.visible = false});
            continue;
        }

        number.label->setBaseProperties({
            .position = Amethyst::UDim2::fromOffset(0.0f, m_shownState.textStart.y + static_cast<float>(i) * m_shownState.lineHeight),
            .size = Amethyst::UDim2::fromOffset(LINE_NUMBER_WIDTH, m_shownState.lineHeight),
            .visible = true,
        });
        if (number.line != line) {
            number.line = line;
            number.label->setText(std::to_string(line + 1));
        }
        const bool isCurrent = line == m_shownState.cursorLine;
        if (number.isCurrent != isCurrent) {
            number.isCurrent = isCurrent;
            number.label->setClasses({isCurrent ? CURRENT_LINE_NUMBER_CLASS : LINE_NUMBER_CLASS});
        }
    }
}

void CodeView::placeMark(Amethyst::vec2 position, Amethyst::vec2 size, std::string_view styleClass)
{
    if (m_placedMarkCount == m_markFrames.size()) {
        auto *frame = add<Amethyst::Frame>();
        frame->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
        frame->setBaseProperties({.zIndex = MARKS_Z_INDEX});
        m_markFrames.push_back({.frame = frame, .styleClass = {}});
    }

    MarkFrame &mark = m_markFrames[m_placedMarkCount++];
    if (mark.styleClass != styleClass) {
        mark.styleClass = styleClass;
        mark.frame->setClasses({styleClass});
    }
    mark.frame->setBaseProperties({
        .position = Amethyst::UDim2::fromOffset(position.x, position.y),
        .size = Amethyst::UDim2::fromOffset(size.x, size.y),
        .visible = true,
    });
}

void CodeView::placeLineMarks(uint64_t lastLine)
{
    const auto placeOverLine = [this](uint64_t line, std::string_view styleClass) {
        placeMark({0.0f, getPointInView({line, 0}).y}, {absoluteSize.x, m_shownState.lineHeight}, styleClass);
    };

    if (m_shownState.cursorLine >= m_shownState.firstLine && m_shownState.cursorLine <= lastLine) {
        placeOverLine(m_shownState.cursorLine, CURRENT_LINE_CLASS);
    }
    for (const CodeError &error : m_errors) {
        if (error.line < m_shownState.firstLine || error.line > lastLine) {
            continue;
        }
        placeOverLine(error.line, ERROR_LINE_CLASS);
        const float lineCenter = getPointInView({error.line, 0}).y + m_shownState.lineHeight * 0.5f;
        placeMark({ERROR_DOT_CENTER - ERROR_DOT_SIZE * 0.5f, lineCenter - ERROR_DOT_SIZE * 0.5f}, {ERROR_DOT_SIZE, ERROR_DOT_SIZE},
                  ERROR_DOT_CLASS);
    }
}

uint64_t CodeView::getLineGuidesFollow(uint64_t line) const
{
    if (!s_isBlank(m_code.line(line))) {
        return line;
    }

    uint64_t above = line;
    while (above > 0 && s_isBlank(m_code.line(above))) {
        above--;
    }
    uint64_t below = line;
    while (below + 1 < m_code.lineCount() && s_isBlank(m_code.line(below))) {
        below++;
    }
    const bool isAboveLessIndented =
        s_countIndentColumns(m_code.line(above), m_indentWidth) < s_countIndentColumns(m_code.line(below), m_indentWidth);
    return isAboveLessIndented ? above : below;
}

void CodeView::placeIndentGuides(uint64_t line)
{
    const uint64_t followedLine = getLineGuidesFollow(line);
    const std::string_view text = m_code.line(followedLine);
    const uint32_t indentedColumns = s_countIndentColumns(text, m_indentWidth);

    const float top = getPointInView({line, 0}).y;
    uint32_t nextGuide = 0;
    for (size_t character = 0; character < text.size() && nextGuide < indentedColumns; character++) {
        if (s_countIndentColumns(text.substr(0, character), m_indentWidth) != nextGuide) {
            continue;
        }
        const float left = getPointInView({followedLine, character}).x;
        if (left >= GUTTER_WIDTH) {
            placeMark({left, top}, {INDENT_GUIDE_WIDTH, m_shownState.lineHeight}, INDENT_GUIDE_CLASS);
        }
        nextGuide += m_indentWidth;
    }
}

void CodeView::placeMatches(uint64_t lastLine)
{
    const auto firstInView = std::ranges::lower_bound(m_matches, Amethyst::TextPosition{m_shownState.firstLine, 0}, {},
                                                      &Amethyst::TextRange::start);
    for (auto match = firstInView; match != m_matches.end() && match->start.line <= lastLine; ++match) {
        const Amethyst::vec2 start = getPointInView(match->start);
        const float left = std::max(start.x, GUTTER_WIDTH);
        const float right = getPointInView(match->end).x;
        if (right > left) {
            const bool isCurrent = static_cast<size_t>(match - m_matches.begin()) == m_currentMatch;
            placeMark({left, start.y}, {right - left, m_shownState.lineHeight}, isCurrent ? CURRENT_MATCH_CLASS : MATCH_CLASS);
        }
    }
}

void CodeView::placeErrorUnderlines(uint64_t lastLine)
{
    for (const CodeError &error : m_errors) {
        if (error.line < m_shownState.firstLine || error.line > lastLine) {
            continue;
        }

        const Amethyst::TextRange range = s_findErrorRange(m_code.line(error.line), error);
        const Amethyst::vec2 start = getPointInView(range.start);
        const float left = std::max(start.x, GUTTER_WIDTH);
        const float right = getPointInView(range.end).x;
        if (right > left) {
            const float top = start.y + m_shownState.lineHeight - ERROR_UNDERLINE_BOTTOM_GAP - ERROR_UNDERLINE_HEIGHT;
            placeMark({left, top}, {right - left, ERROR_UNDERLINE_HEIGHT}, ERROR_UNDERLINE_CLASS);
        }
    }
}
