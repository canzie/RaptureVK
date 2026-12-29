#include <rapture/core/utils/StringFormat.h>

#include <gtest/gtest.h>

#include <chrono>
#include <ctime>

TEST(StringFormat, GivesTheLocalTimeOfDay)
{
    std::tm local{};
    local.tm_sec = 7;
    local.tm_min = 3;
    local.tm_hour = 14;
    local.tm_mday = 5;
    local.tm_mon = 5;
    local.tm_year = 126;
    local.tm_isdst = -1;
    EXPECT_EQ(Rapture::StringFormat_timeOfDay(std::chrono::system_clock::from_time_t(std::mktime(&local))), "14:03:07");
}
