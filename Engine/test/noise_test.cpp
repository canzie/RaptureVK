#include <rapture/core/math/Noise.h>

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>

using namespace Rapture;

static constexpr float TOLERANCE = 0.00001f;
static constexpr float SHARPNESS = 2.0f;
static constexpr math::NoiseLayering LAYERING{.layerCount = 4, .persistence = 0.5f, .lacunarity = 2.0f};

struct ExpectedNoise {
    double x;
    double y;
    uint32_t seed;
    float perlin;
    float ridged;
    float layeredPerlin;
    float layeredRidged;
};

// calculated outside the engine, a terrain changes shape when these do
static constexpr ExpectedNoise EXPECTED[] = {
    {0.5, 0.5, 0, 0.426777f, 0.328585f, 0.227614f, 0.641912f},
    {0.3, 0.7, 42, 0.486877f, 0.263296f, 0.405840f, 0.319329f},
    {0.3, 0.7, 43, 0.026943f, 0.946840f, -0.010985f, 0.760468f},
    {-12.25, 8.6, 42, -0.208064f, 0.627163f, -0.247608f, 0.585599f},
    {1000.4, -2000.9, 7, -0.035912f, 0.929466f, -0.123239f, 0.783214f},
};

TEST(Noise, ReturnsTheExpectedValueForAPositionAndSeed)
{
    for (const ExpectedNoise &expected : EXPECTED) {
        SCOPED_TRACE(testing::Message() << "x " << expected.x << " y " << expected.y << " seed " << expected.seed);
        EXPECT_NEAR(math::perlinNoise2D(expected.x, expected.y, expected.seed), expected.perlin, TOLERANCE);
        EXPECT_NEAR(math::ridgedNoise2D(expected.x, expected.y, SHARPNESS, expected.seed), expected.ridged, TOLERANCE);
        EXPECT_NEAR(math::layeredPerlinNoise2D(expected.x, expected.y, LAYERING, expected.seed), expected.layeredPerlin, TOLERANCE);
        EXPECT_NEAR(math::layeredRidgedNoise2D(expected.x, expected.y, SHARPNESS, LAYERING, expected.seed), expected.layeredRidged,
                    TOLERANCE);
    }
}

TEST(Noise, StaysInItsRange)
{
    for (int i = -500; i < 500; ++i) {
        const double x = i * 0.137;
        const double y = i * -0.071;
        EXPECT_LE(std::abs(math::layeredPerlinNoise2D(x, y, LAYERING)), 1.0f);
        const float ridged = math::layeredRidgedNoise2D(x, y, SHARPNESS, LAYERING);
        EXPECT_GE(ridged, 0.0f);
        EXPECT_LE(ridged, 1.0f);
    }
}
