#ifndef RAPTURE__TERRAIN_NODE_CALLBACKS_H
#define RAPTURE__TERRAIN_NODE_CALLBACKS_H

#include "assets/terrains/graph/TerrainField.h"

#include <rapture/graph/NodeSet.h>

#include <functional>
#include <span>

namespace Rapture {

/**
 * @brief The terrain a graph reads, both functions fill the whole field and repeat the edge past the terrain
 */
struct TerrainGraphSource {
    std::function<void(TerrainField &field)> readHeight;
    std::function<void(uint32_t surfaceLayerId, TerrainField &field)> readSurfaceLayerWeight;
};

/**
 * @brief What an input pin holds, a field or the same number everywhere
 */
class TerrainPinInput {
  public:
    explicit TerrainPinInput(float number) : m_number(number) {}
    explicit TerrainPinInput(const TerrainField &field) : m_field(&field) {}

    /**
     * @brief The input at one sample of the terrain
     * @param x Sample column of the terrain
     * @param z Sample row of the terrain
     * @return The number there
     */
    float getAt(int32_t x, int32_t z) const { return m_field != nullptr ? m_field->getAt(x, z) : m_number; }

  private:
    const TerrainField *m_field = nullptr;
    float m_number = 0.0f;
};

/**
 * @brief Everything a node reads when it runs
 */
struct TerrainNodeInputs {
    std::span<const TerrainPinInput> pins;
    std::span<const PinValue> settings;
    const TerrainGraphSource &source;
    float sampleSpacing;
};

/**
 * @brief The functions a terrain node type runs with
 *
 * The result at a sample may only depend on that sample's place on the terrain, never on the region being filled.
 */
struct TerrainNodeCallbacks {
    /// Fills one field per output pin, all of the same region, a sample that is not finite becomes zero
    void (*evaluate)(const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) = nullptr;
    /// How many samples past its own region the node reads its inputs, null when it stays inside
    uint32_t (*getReach)(std::span<const PinValue> settings, float sampleSpacing) = nullptr;

    /**
     * @brief Look up how a node type runs
     * @param type The node type
     * @return The callbacks, or nullptr if the type is unknown or does not run
     */
    static const TerrainNodeCallbacks *find(NodeTypeId type);
};

} // namespace Rapture

#endif // RAPTURE__TERRAIN_NODE_CALLBACKS_H
