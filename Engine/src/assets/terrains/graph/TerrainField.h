#ifndef RAPTURE__TERRAIN_FIELD_H
#define RAPTURE__TERRAIN_FIELD_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Rapture {

/**
 * @brief A rectangle of a terrain's height samples, which may reach past the terrain's edge
 */
struct TerrainRegion {
    int32_t x = 0;
    int32_t z = 0;
    uint32_t width = 0;
    uint32_t depth = 0;

    /**
     * @brief The region with a border added on every side
     * @param border How many samples wide the border is
     * @return The larger region
     */
    TerrainRegion getGrown(uint32_t border) const
    {
        const auto offset = static_cast<int32_t>(border);
        return {x - offset, z - offset, width + 2 * border, depth + 2 * border};
    }

    size_t getSampleCount() const { return static_cast<size_t>(width) * depth; }

    bool operator==(const TerrainRegion &other) const = default;
};

/**
 * @brief One number for every sample of a region
 */
struct TerrainField {
    TerrainRegion region;
    std::vector<float> samples; ///< row major

    TerrainField() = default;
    explicit TerrainField(const TerrainRegion &fieldRegion) : region(fieldRegion), samples(fieldRegion.getSampleCount()) {}

    /**
     * @brief The number at one sample of the terrain
     * @param x Sample column of the terrain, inside the region
     * @param z Sample row of the terrain, inside the region
     * @return The number
     */
    float getAt(int32_t x, int32_t z) const
    {
        return samples[static_cast<size_t>(z - region.z) * region.width + static_cast<size_t>(x - region.x)];
    }

    /**
     * @brief Sets every number of the field
     * @param getSample Called with the terrain's sample column and row, returns the number there
     */
    template <typename GetSample>
    void fill(const GetSample &getSample)
    {
        size_t index = 0;
        for (uint32_t row = 0; row < region.depth; ++row) {
            const int32_t z = region.z + static_cast<int32_t>(row);
            for (uint32_t column = 0; column < region.width; ++column) {
                samples[index++] = getSample(region.x + static_cast<int32_t>(column), z);
            }
        }
    }
};

} // namespace Rapture

#endif // RAPTURE__TERRAIN_FIELD_H
