#include <rapture/messages/MessageLog.h>

#include <gtest/gtest.h>

#include <thread>

TEST(MessageLog, KeepsTheTextLevelAndLocation)
{
    const uint64_t before = Rapture::MessageLog::revision();
    Rapture::MessageLog::error("KeepsTheText", {.name = "Test", .location = Rapture::GraphNodeLocation{.asset = 7, .nodeId = 3}});

    std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(before);
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_EQ(messages[0].text, "KeepsTheText");
    EXPECT_EQ(messages[0].level, Rapture::MESSAGE_LEVEL_ERROR);
    EXPECT_EQ(messages[0].location.location,
              decltype(Rapture::MessageLocation::location)(Rapture::GraphNodeLocation{.asset = 7, .nodeId = 3}));
    EXPECT_TRUE(Rapture::MessageLog::messagesSince(Rapture::MessageLog::revision()).empty());
}

TEST(MessageLog, CountsRepeatedErrorsEvenWhenTheyAlternate)
{
    const uint64_t before = Rapture::MessageLog::revision();
    for (int i = 0; i < 5; i++) {
        Rapture::MessageLog::error("Alternate", {.name = "Test", .location = Rapture::AssetLocation{.asset = 1}});
        Rapture::MessageLog::error("Alternate", {.name = "Test", .location = Rapture::AssetLocation{.asset = 2}});
    }

    std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(before);
    ASSERT_EQ(messages.size(), 2u);
    EXPECT_EQ(messages[0].count, 5u);
    EXPECT_EQ(messages[1].count, 5u);
}

TEST(MessageLog, ReturnsAMessageAgainOnceItRepeats)
{
    Rapture::MessageLog::error("Repeats later");
    const uint64_t before = Rapture::MessageLog::revision();
    Rapture::MessageLog::error("Repeats later");

    std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(before);
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_EQ(messages[0].count, 2u);
}

TEST(MessageLog, InfoStaysInTheOrderItHappened)
{
    const uint64_t before = Rapture::MessageLog::revision();
    Rapture::MessageLog::info("open");
    Rapture::MessageLog::info("close");
    Rapture::MessageLog::info("open");
    Rapture::MessageLog::info("open");

    std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(before);
    ASSERT_EQ(messages.size(), 3u);
    EXPECT_EQ(messages[2].text, "open");
    EXPECT_EQ(messages[2].count, 2u);
}

TEST(MessageLog, DropsTheOldestWhenFull)
{
    const uint64_t before = Rapture::MessageLog::revision();
    for (size_t i = 0; i < Rapture::MessageLog::MAX_MESSAGES + 10; i++) {
        Rapture::MessageLog::info("full " + std::to_string(i));
    }

    std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(before);
    ASSERT_EQ(messages.size(), Rapture::MessageLog::MAX_MESSAGES);
    EXPECT_EQ(messages.front().text, "full 10");
}

TEST(MessageLog, TakesMessagesFromManyThreads)
{
    const uint64_t before = Rapture::MessageLog::revision();
    std::vector<std::thread> threads;
    for (int thread = 0; thread < 4; thread++) {
        threads.emplace_back([thread]() {
            for (int i = 0; i < 50; i++) {
                Rapture::MessageLog::warning("thread " + std::to_string(thread) + " " + std::to_string(i));
            }
        });
    }
    for (std::thread &thread : threads) {
        thread.join();
    }

    EXPECT_EQ(Rapture::MessageLog::messagesSince(before).size(), 200u);
}

TEST(MessageLog, DescribesALocationByItsLineOrNode)
{
    EXPECT_EQ((Rapture::MessageLocation{.name = "Door.lua", .location = Rapture::ScriptLocation{.script = 1, .line = 18, .object = 0}}).describe(),
              "Door.lua:18");
    EXPECT_EQ((Rapture::MessageLocation{.name = "Brick", .location = Rapture::GraphNodeLocation{.asset = 1, .nodeId = 4}}).describe(),
              "Brick, node 4");
    EXPECT_EQ(Rapture::MessageLocation{.name = "wall.png"}.describe(), "wall.png");
}
