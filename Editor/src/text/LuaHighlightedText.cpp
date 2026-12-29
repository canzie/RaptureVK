#include "text/LuaHighlightedText.h"

#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/rp_assert.h>

#include <tree_sitter/api.h>
#include <tree_sitter/tree-sitter-lua.h>

#include <string>

// a capture name becomes the theme class syntax-<name>, no part of the code may match twice
static constexpr std::string_view HIGHLIGHT_PATTERNS = R"(
[
  "and" "do" "else" "elseif" "end" "for" "function" "goto" "if" "in"
  "local" "not" "or" "repeat" "return" "then" "until" "while"
  (break_statement) (nil) (true) (false)
] @keyword

(string) @string
(number) @number
(comment) @comment

(function_call
  name: [
    (identifier) @function
    (dot_index_expression field: (identifier) @function)
    (method_index_expression method: (identifier) @function)
  ])

(function_declaration
  name: [
    (identifier) @function
    (dot_index_expression field: (identifier) @function)
    (method_index_expression method: (identifier) @function)
  ])
)";

static TSPoint s_toPoint(Amethyst::TextPosition position)
{
    return TSPoint{static_cast<uint32_t>(position.line), static_cast<uint32_t>(position.column)};
}

static uint32_t s_byteOffsetOf(const TextBuffer &buffer, Amethyst::TextPosition position)
{
    uint64_t offset = position.column;
    for (uint64_t line = 0; line < position.line; line++) {
        offset += buffer.lineLength(line) + 1;
    }
    return static_cast<uint32_t>(offset);
}

static Amethyst::TextPosition s_endOfInsertedText(Amethyst::TextPosition start, std::string_view text)
{
    for (char character : text) {
        if (character == '\n') {
            start.line++;
            start.column = 0;
        } else {
            start.column++;
        }
    }
    return start;
}

static const char *s_readBuffer(void *payload, uint32_t, TSPoint position, uint32_t *bytesRead)
{
    const TextBuffer &buffer = *static_cast<const TextBuffer *>(payload);
    const std::string_view line = buffer.line(position.row);
    if (position.column < line.size()) {
        *bytesRead = static_cast<uint32_t>(line.size()) - position.column;
        return line.data() + position.column;
    }

    const bool hasNextLine = static_cast<uint64_t>(position.row) + 1 < buffer.lineCount();
    *bytesRead = hasNextLine ? 1 : 0;
    return "\n";
}

void LuaHighlightedText::TreeSitterDeleter::operator()(TSParser *parser) const
{
    ts_parser_delete(parser);
}

void LuaHighlightedText::TreeSitterDeleter::operator()(TSQuery *query) const
{
    ts_query_delete(query);
}

void LuaHighlightedText::TreeSitterDeleter::operator()(TSQueryCursor *cursor) const
{
    ts_query_cursor_delete(cursor);
}

void LuaHighlightedText::TreeSitterDeleter::operator()(TSTree *tree) const
{
    ts_tree_delete(tree);
}

LuaHighlightedText::LuaHighlightedText(TextBuffer &buffer)
    : m_buffer(buffer), m_parser(ts_parser_new()), m_queryCursor(ts_query_cursor_new())
{
    const TSLanguage *language = tree_sitter_lua();
    const bool isLanguageSupported = ts_parser_set_language(m_parser.get(), language);
    RP_ASSERT(isLanguageSupported, "the Lua grammar does not fit this version of tree-sitter");

    uint32_t errorOffset = 0;
    TSQueryError error = TSQueryErrorNone;
    m_query.reset(ts_query_new(language, HIGHLIGHT_PATTERNS.data(), static_cast<uint32_t>(HIGHLIGHT_PATTERNS.size()), &errorOffset,
                               &error));
    if (m_query == nullptr) {
        RP_ERROR("the Lua highlight patterns are wrong at byte {}", errorOffset);
    }
    RP_ASSERT(m_query != nullptr, "the Lua highlight patterns do not fit the grammar");

    for (uint32_t i = 0; i < ts_query_capture_count(m_query.get()); i++) {
        uint32_t length = 0;
        const char *name = ts_query_capture_name_for_id(m_query.get(), i, &length);
        m_captureClasses.push_back(Amethyst::Style::classToken("syntax-" + std::string(name, length)));
    }

    reparse();
}

LuaHighlightedText::~LuaHighlightedText() = default;

void LuaHighlightedText::reparse()
{
    parse(nullptr);
}

void LuaHighlightedText::parse(const TSTree *editedTree)
{
    TSInput input{};
    input.payload = &m_buffer;
    input.read = s_readBuffer;
    input.encoding = TSInputEncodingUTF8;
    m_tree.reset(ts_parser_parse(m_parser.get(), editedTree, input));
}

void LuaHighlightedText::replace(Amethyst::TextRange range, std::string_view with)
{
    const Amethyst::TextPosition newEnd = s_endOfInsertedText(range.start, with);

    TSInputEdit edit{};
    edit.start_byte = s_byteOffsetOf(m_buffer, range.start);
    edit.old_end_byte = s_byteOffsetOf(m_buffer, range.end);
    edit.new_end_byte = edit.start_byte + static_cast<uint32_t>(with.size());
    edit.start_point = s_toPoint(range.start);
    edit.old_end_point = s_toPoint(range.end);
    edit.new_end_point = s_toPoint(newEnd);

    m_buffer.replace(range, with);
    ts_tree_edit(m_tree.get(), &edit);
    parse(m_tree.get());
}

void LuaHighlightedText::appendLineRuns(uint64_t index, std::vector<Amethyst::TextRun> &out) const
{
    const uint32_t row = static_cast<uint32_t>(index);
    const uint64_t lineLength = m_buffer.lineLength(index);

    ts_query_cursor_set_point_range(m_queryCursor.get(), TSPoint{row, 0}, TSPoint{row + 1, 0});
    ts_query_cursor_exec(m_queryCursor.get(), m_query.get(), ts_tree_root_node(m_tree.get()));

    TSQueryMatch match{};
    uint32_t captureIndex = 0;
    while (ts_query_cursor_next_capture(m_queryCursor.get(), &match, &captureIndex)) {
        const TSQueryCapture &capture = match.captures[captureIndex];
        const TSPoint start = ts_node_start_point(capture.node);
        const TSPoint end = ts_node_end_point(capture.node);
        if (start.row > row || end.row < row) {
            continue;
        }

        const uint64_t startColumn = start.row < row ? 0 : start.column;
        const uint64_t endColumn = end.row > row ? lineLength : end.column;
        if (startColumn < endColumn) {
            out.push_back({startColumn, endColumn, m_captureClasses[capture.index]});
        }
    }
}
