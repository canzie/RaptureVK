#include <rapture/core/math/Noise.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace Rapture::math {

static uint32_t s_hashLatticePoint(int64_t x, int64_t y, uint32_t seed)
{
    uint32_t hash = seed * 0x9E3779B1u;
    hash ^= static_cast<uint32_t>(x) * 0x85EBCA77u;
    hash = (hash ^ (hash >> 15)) * 0xC2B2AE3Du;
    hash ^= static_cast<uint32_t>(y) * 0x27D4EB2Fu;
    hash = (hash ^ (hash >> 13)) * 0x165667B1u;
    return hash ^ (hash >> 16);
}

static float s_getGradientDot(int64_t latticeX, int64_t latticeY, uint32_t seed, float offsetX, float offsetY)
{
    static constexpr float DIAGONAL = 0.70710678f;
    static constexpr std::array<std::array<float, 2>, 8> GRADIENTS = {{{1.0f, 0.0f},
                                                                       {DIAGONAL, DIAGONAL},
                                                                       {0.0f, 1.0f},
                                                                       {-DIAGONAL, DIAGONAL},
                                                                       {-1.0f, 0.0f},
                                                                       {-DIAGONAL, -DIAGONAL},
                                                                       {0.0f, -1.0f},
                                                                       {DIAGONAL, -DIAGONAL}}};
    const std::array<float, 2> &gradient = GRADIENTS[s_hashLatticePoint(latticeX, latticeY, seed) & 7u];
    return gradient[0] * offsetX + gradient[1] * offsetY;
}

static float s_fade(float t)
{
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

float perlinNoise2D(double x, double y, uint32_t seed)
{
    const double floorX = std::floor(x);
    const double floorY = std::floor(y);
    const auto latticeX = static_cast<int64_t>(floorX);
    const auto latticeY = static_cast<int64_t>(floorY);
    const auto fractionX = static_cast<float>(x - floorX);
    const auto fractionY = static_cast<float>(y - floorY);

    const float corner00 = s_getGradientDot(latticeX, latticeY, seed, fractionX, fractionY);
    const float corner10 = s_getGradientDot(latticeX + 1, latticeY, seed, fractionX - 1.0f, fractionY);
    const float corner01 = s_getGradientDot(latticeX, latticeY + 1, seed, fractionX, fractionY - 1.0f);
    const float corner11 = s_getGradientDot(latticeX + 1, latticeY + 1, seed, fractionX - 1.0f, fractionY - 1.0f);

    const float blendX = s_fade(fractionX);
    const float blendY = s_fade(fractionY);
    const float near = corner00 + (corner10 - corner00) * blendX;
    const float far = corner01 + (corner11 - corner01) * blendX;

    static constexpr float TO_UNIT_RANGE = 1.41421356f;
    return std::clamp((near + (far - near) * blendY) * TO_UNIT_RANGE, -1.0f, 1.0f);
}

float ridgedNoise2D(double x, double y, float sharpness, uint32_t seed)
{
    return std::pow(1.0f - std::abs(perlinNoise2D(x, y, seed)), sharpness);
}

/**
 * @brief Adds up the layers of a noise
 * @return The average of the layers, weighted by their strength
 */
template <typename GetNoise>
static float s_layerNoise(double x, double y, const NoiseLayering &layering, uint32_t seed, const GetNoise &getNoise)
{
    double frequency = 1.0;
    float strength = 1.0f;
    float sum = 0.0f;
    float strengthSum = 0.0f;
    for (int32_t layer = 0; layer < layering.layerCount; ++layer) {
        const uint32_t layerSeed = seed + static_cast<uint32_t>(layer) * 1013u;
        sum += strength * getNoise(x * frequency, y * frequency, layerSeed);
        strengthSum += strength;
        strength *= layering.persistence;
        frequency *= static_cast<double>(layering.lacunarity);
    }
    return strengthSum > 0.0f ? sum / strengthSum : 0.0f;
}

float layeredPerlinNoise2D(double x, double y, const NoiseLayering &layering, uint32_t seed)
{
    return s_layerNoise(x, y, layering, seed, perlinNoise2D);
}

float layeredRidgedNoise2D(double x, double y, float sharpness, const NoiseLayering &layering, uint32_t seed)
{
    return s_layerNoise(x, y, layering, seed, [sharpness](double layerX, double layerY, uint32_t layerSeed) {
        return ridgedNoise2D(layerX, layerY, sharpness, layerSeed);
    });
}

} // namespace Rapture::math
