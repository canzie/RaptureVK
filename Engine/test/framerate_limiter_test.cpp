#include <rapture/core/utils/FramerateLimiter.h>

#include <gtest/gtest.h>

#include <thread>

using Rapture::FramerateLimiter;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

static Clock::duration s_measureFrames(FramerateLimiter &limiter, uint32_t frameCount)
{
    const auto start = Clock::now();
    for (uint32_t frame = 0; frame < frameCount; frame++) {
        limiter.waitForNextFrame();
    }
    return Clock::now() - start;
}

TEST(FramerateLimiterTest, FramesAreSpacedOutByTheLimit)
{
    FramerateLimiter limiter;
    limiter.setLimit(100);
    limiter.waitForNextFrame();

    EXPECT_GE(s_measureFrames(limiter, 10), milliseconds(99));
}

TEST(FramerateLimiterTest, FramesAfterASlowOneAreNotRushed)
{
    FramerateLimiter limiter;
    limiter.setLimit(100);
    limiter.waitForNextFrame();
    std::this_thread::sleep_for(milliseconds(50));
    limiter.waitForNextFrame();

    EXPECT_GE(s_measureFrames(limiter, 3), milliseconds(29));
}

TEST(FramerateLimiterTest, NoLimitDoesNotWait)
{
    FramerateLimiter limiter;
    limiter.setLimit(1);
    limiter.waitForNextFrame();
    limiter.setLimit(0);

    EXPECT_LT(s_measureFrames(limiter, 100), milliseconds(500));
}
