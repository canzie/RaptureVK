#include <rapture/scripting/LuaSyntax.h>

#include <gtest/gtest.h>

using Rapture::scripting::LuaSyntax;

TEST(LuaSyntax, AcceptsValidLuaWithoutRunningIt)
{
    EXPECT_FALSE(LuaSyntax::findError("").has_value());
    EXPECT_FALSE(LuaSyntax::findError("local x = 1\nerror('only when it runs')").has_value());
}

TEST(LuaSyntax, GivesTheLineAndTheMessageWithoutItsPrefix)
{
    const auto error = LuaSyntax::findError("local x = 1\nlocal y = = 2\n");
    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->line, 2u);
    EXPECT_TRUE(error->message.starts_with("unexpected symbol")) << error->message;
}

TEST(LuaSyntax, RefusesCompiledLua)
{
    EXPECT_TRUE(LuaSyntax::findError("\x1bLua").has_value());
}
