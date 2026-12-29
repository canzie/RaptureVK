#include <rapture/core/utils/StringUtils.h>

#include <gtest/gtest.h>

#include <chrono>
#include <ctime>

TEST(StringUtils, GivesTheLocalTimeOfDay)
{
    std::tm local{};
    local.tm_sec = 7;
    local.tm_min = 3;
    local.tm_hour = 14;
    local.tm_mday = 5;
    local.tm_mon = 5;
    local.tm_year = 126;
    local.tm_isdst = -1;
    EXPECT_EQ(Rapture::StringUtils::timeOfDayToString(std::chrono::system_clock::from_time_t(std::mktime(&local))), "14:03:07");
}

TEST(StringUtils, LowersOnlyAToZ)
{
    EXPECT_EQ(Rapture::StringUtils::toLowercase("Player_1 [ZA]"), "player_1 [za]");
    EXPECT_EQ(Rapture::StringUtils::toLowercase("\xC3\x89"), "\xC3\x89");
}
