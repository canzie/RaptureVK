#ifndef RAPTURE__LUA_HIGHLIGHTED_TEXT_H
#define RAPTURE__LUA_HIGHLIGHTED_TEXT_H

#include "text/TextBuffer.h"

#include <modules/text_source.h>

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

struct TSParser;
struct TSQuery;
struct TSQueryCursor;
struct TSTree;

/**
 * @brief The Lua code in a TextBuffer, with its keywords, strings, numbers, comments and function names as runs.
 */
class LuaHighlightedText : public Amethyst::TextSourceBase {
  public:
    /**
     * @brief Shows a buffer as Lua.
     * @param buffer The buffer holding the code, which must outlive this
     */
    explicit LuaHighlightedText(TextBuffer &buffer);
    ~LuaHighlightedText() override;

    /**
     * @brief Reads the whole buffer again, after its contents were replaced from outside.
     */
    void reparse();

    uint64_t lineCount() const override { return m_buffer.lineCount(); }
    std::string_view line(uint64_t index) const override { return m_buffer.line(index); }
    void appendLineRuns(uint64_t index, std::vector<Amethyst::TextRun> &out) const override;
    void replace(Amethyst::TextRange range, std::string_view with) override;
    uint64_t revision() const override { return m_buffer.revision(); }

  private:
    struct TreeSitterDeleter {
        void operator()(TSParser *parser) const;
        void operator()(TSQuery *query) const;
        void operator()(TSQueryCursor *cursor) const;
        void operator()(TSTree *tree) const;
    };

    /**
     * @brief Parses the buffer, reusing what an edited tree says has not changed.
     * @param editedTree The tree from before the edit with the edit applied to it, or null to parse everything
     */
    void parse(const TSTree *editedTree);

  private:
    TextBuffer &m_buffer;
    std::unique_ptr<TSParser, TreeSitterDeleter> m_parser;
    std::unique_ptr<TSQuery, TreeSitterDeleter> m_query;
    std::unique_ptr<TSQueryCursor, TreeSitterDeleter> m_queryCursor;
    std::unique_ptr<TSTree, TreeSitterDeleter> m_tree;
    std::vector<Amethyst::StyleKey> m_captureClasses;
};

#endif // RAPTURE__LUA_HIGHLIGHTED_TEXT_H
