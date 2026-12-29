#include <rapture/core/utils/Result.h>

#include <gtest/gtest.h>

#include <memory>

static Rapture::Result<std::unique_ptr<int>> s_makeNumber(bool succeed)
{
    if (!succeed) {
        return Rapture::Failure("no number");
    }
    return std::make_unique<int>(4);
}

static Rapture::Result<std::string> s_passFailureOn()
{
    Rapture::Result<std::unique_ptr<int>> number = s_makeNumber(false);
    if (number.failed()) {
        return Rapture::Failure(number.error());
    }
    return std::string("made it");
}

TEST(Result, HoldsTheValueOfWhatSucceeded)
{
    Rapture::Result<std::unique_ptr<int>> number = s_makeNumber(true);
    ASSERT_TRUE(number.succeeded());

    std::unique_ptr<int> taken = std::move(number).value();
    EXPECT_EQ(*taken, 4);
}

TEST(Result, PassesTheReasonOn)
{
    Rapture::Result<std::string> result = s_passFailureOn();
    ASSERT_TRUE(result.failed());
    EXPECT_EQ(result.error(), "no number");
}

TEST(Result, TellsAStringValueFromAReason)
{
    EXPECT_TRUE(Rapture::Result<std::string>(std::string("text")).succeeded());
}

TEST(Result, WithoutAValueOnlySaysWhetherItWorked)
{
    EXPECT_TRUE(Rapture::Result<void>().succeeded());
    EXPECT_EQ(Rapture::Result<void>(Rapture::Failure("refused")).error(), "refused");
}
