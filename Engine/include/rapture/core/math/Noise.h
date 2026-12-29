#ifndef RAPTURE__NOISE_H
#define RAPTURE__NOISE_H

#include <cstdint>

namespace Rapture::math {

/**
 * @brief How layers of the same noise are stacked, each finer and weaker than the last
 */
struct NoiseLayering {
    int32_t layerCount;
    float persistence; ///< strength of each layer relative to the one before
    float lacunarity;  ///< fineness of each layer relative to the one before
};

/**
 * @brief Smooth random hills and dips, about one per unit
 * @param x Position along the first axis
 * @param y Position along the second axis
 * @param seed Picks which noise it is
 * @return The noise, minus one to one
 */
float perlinNoise2D(double x, double y, uint32_t seed = 0);

/**
 * @brief Perlin noise folded into sharp connected ridges
 * @param x Position along the first axis
 * @param y Position along the second axis
 * @param sharpness How narrow the ridges are
 * @param seed Picks which noise it is
 * @return The noise, zero to one with the ridges at one
 */
float ridgedNoise2D(double x, double y, float sharpness, uint32_t seed = 0);

/**
 * @brief Layers of Perlin noise
 * @param x Position along the first axis
 * @param y Position along the second axis
 * @param layering How the layers are stacked
 * @param seed Picks which noise it is
 * @return The noise, minus one to one
 */
float layeredPerlinNoise2D(double x, double y, const NoiseLayering &layering, uint32_t seed = 0);

/**
 * @brief Layers of ridged noise
 * @param x Position along the first axis
 * @param y Position along the second axis
 * @param sharpness How narrow the ridges are
 * @param layering How the layers are stacked
 * @param seed Picks which noise it is
 * @return The noise, zero to one
 */
float layeredRidgedNoise2D(double x, double y, float sharpness, const NoiseLayering &layering, uint32_t seed = 0);

} // namespace Rapture::math

#endif // RAPTURE__NOISE_H
