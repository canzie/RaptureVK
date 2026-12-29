#include "text/TextBuffer.h"
#include "text/TextSearch.h"

#include <gtest/gtest.h>

TEST(TextSearch, FindsEveryPlaceRegardlessOfCase)
{
    const TextBuffer buffer("body = Body\n\nsomebody");
    const std::vector<Amethyst::TextRange> found = TextSearch::findAll(buffer, "BODY");

    ASSERT_EQ(found.size(), 3u);
    EXPECT_EQ(found[0].start, (Amethyst::TextPosition{0, 0}));
    EXPECT_EQ(found[1].start, (Amethyst::TextPosition{0, 7}));
    EXPECT_EQ(found[2].start, (Amethyst::TextPosition{2, 4}));
    EXPECT_EQ(found[2].end, (Amethyst::TextPosition{2, 8}));
}

TEST(TextSearch, MatchesDoNotOverlapAndNothingMatchesNothing)
{
    const TextBuffer buffer("aaaa");
    EXPECT_EQ(TextSearch::findAll(buffer, "aa").size(), 2u);
    EXPECT_TRUE(TextSearch::findAll(buffer, "").empty());
    EXPECT_TRUE(TextSearch::findAll(buffer, "b").empty());
}
