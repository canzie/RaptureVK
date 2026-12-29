#include "text/LuaHighlightedText.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

using Amethyst::TextRange;
using Amethyst::TextRun;

static std::vector<std::string> s_describeRuns(const LuaHighlightedText &text, uint64_t line)
{
    std::vector<TextRun> runs;
    text.appendLineRuns(line, runs);

    std::vector<std::string> described;
    for (const TextRun &run : runs) {
        std::string name = "unknown";
        for (const char *candidate : {"keyword", "string", "number", "comment", "function"}) {
            if (run.styleClass == Amethyst::Style::classToken("syntax-" + std::string(candidate))) {
                name = candidate;
            }
        }
        described.push_back(name + " " + std::string(text.line(line).substr(run.startColumn, run.endColumn - run.startColumn)));
    }
    return described;
}

using Runs = std::vector<std::string>;

TEST(LuaHighlightedText, NamesThePartsOfALine)
{
    TextBuffer buffer("local x = 5 -- five\nprint(\"hi\", part.move(1), self:jump(nil))\nfunction script.onUpdate(dt)\nend");
    LuaHighlightedText text(buffer);

    EXPECT_EQ(s_describeRuns(text, 0), (Runs{"keyword local", "number 5", "comment -- five"}));
    EXPECT_EQ(s_describeRuns(text, 1),
              (Runs{"function print", "string \"hi\"", "function move", "number 1", "function jump", "keyword nil"}));
    EXPECT_EQ(s_describeRuns(text, 2), (Runs{"keyword function", "function onUpdate"}));
    EXPECT_EQ(s_describeRuns(text, 3), (Runs{"keyword end"}));
}

TEST(LuaHighlightedText, CommentOverSeveralLinesColorsEachOfThem)
{
    TextBuffer buffer("--[[ one\n  two\n\nthree ]] local x");
    LuaHighlightedText text(buffer);

    EXPECT_EQ(s_describeRuns(text, 0), (Runs{"comment --[[ one"}));
    EXPECT_EQ(s_describeRuns(text, 1), (Runs{"comment   two"}));
    EXPECT_EQ(s_describeRuns(text, 2), Runs{});
    EXPECT_EQ(s_describeRuns(text, 3), (Runs{"comment three ]]", "keyword local"}));
}

TEST(LuaHighlightedText, CodeAroundAHalfTypedLineKeepsItsColors)
{
    TextBuffer buffer("local x = 1\nlocal function broken(\nlocal y = 7\nprint(y)");
    LuaHighlightedText text(buffer);

    EXPECT_EQ(s_describeRuns(text, 0), (Runs{"keyword local", "number 1"}));
    EXPECT_EQ(s_describeRuns(text, 3), (Runs{"function print"}));
}

TEST(LuaHighlightedText, EditsGiveTheSameRunsAsReadingEverythingAgain)
{
    TextBuffer buffer("local a = 1\nlocal b = 2\nprint(a)\nlocal d = 4");
    LuaHighlightedText edited(buffer);

    const std::vector<std::pair<TextRange, std::string>> edits = {
        {{{1, 0}, {1, 0}}, "--[["},            // opens a comment that swallows the rest
        {{{2, 8}, {2, 8}}, "]]\nfoo(3)\n"},    // closes it and adds lines
        {{{0, 6}, {1, 4}}, ""},                // removes the opening again, over a line break
        {{{0, 0}, {0, 0}}, "-- \xE2\x82\xAC\n"}, // a character of several bytes
    };
    for (const auto &[range, with] : edits) {
        edited.replace(range, with);

        TextBuffer copy(buffer.text());
        LuaHighlightedText fresh(copy);
        ASSERT_EQ(edited.lineCount(), fresh.lineCount());
        for (uint64_t line = 0; line < fresh.lineCount(); line++) {
            EXPECT_EQ(s_describeRuns(edited, line), s_describeRuns(fresh, line)) << "line " << line << " of\n" << buffer.text();
        }
    }
}

TEST(LuaHighlightedText, LoadingOtherTextNeedsAReparse)
{
    TextBuffer buffer("local a");
    LuaHighlightedText text(buffer);

    buffer.load("x = 'y'");
    text.reparse();
    EXPECT_EQ(s_describeRuns(text, 0), (Runs{"string 'y'"}));

    buffer.load("");
    text.reparse();
    EXPECT_EQ(s_describeRuns(text, 0), Runs{});
}
