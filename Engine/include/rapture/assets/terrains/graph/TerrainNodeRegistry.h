#ifndef RAPTURE__TERRAIN_NODE_REGISTRY_H
#define RAPTURE__TERRAIN_NODE_REGISTRY_H

#include <rapture/graph/NodeSet.h>

namespace Rapture {

/**
 * @brief The node types a terrain graph is built from
 */
enum TerrainNodeType : NodeTypeId {
    TNT_NONE = INVALID_NODE_TYPE,
    TNT_CONSTANT,
    TNT_PARAMETER,
    TNT_HEIGHT,
    TNT_SLOPE,
    TNT_POSITION,
    TNT_SURFACE_LAYER_WEIGHT,
    TNT_PERLIN_NOISE,
    TNT_RIDGED_NOISE,
    TNT_RANGE,
    TNT_REMAP,
    TNT_BLUR,
    TNT_WARP,
    TNT_ADD,
    TNT_SUBTRACT,
    TNT_MULTIPLY,
    TNT_DIVIDE,
    TNT_MINIMUM,
    TNT_MAXIMUM,
    TNT_MIX,
    TNT_INVERT,
    TNT_ABSOLUTE,
    TNT_POWER,
    TNT_OUTPUT,
};

/**
 * @brief The groups terrain nodes are listed in
 */
enum TerrainNodeCategory : uint32_t {
    TNC_INPUT,
    TNC_NOISE,
    TNC_SHAPE,
    TNC_FILTER,
    TNC_MATH,
    TNC_OUTPUT,
};

/**
 * @brief The input pins of the output node
 */
enum TerrainOutputPin : uint32_t {
    TERRAIN_OUTPUT_PIN_HEIGHT,
    TERRAIN_OUTPUT_PIN_COVERAGE,
    TERRAIN_OUTPUT_PIN_COUNT,
};

/**
 * @brief The terrain node set
 */
class TerrainNodeRegistry {
  public:
    /**
     * @brief The node types a terrain graph is built from
     * @return The node set
     */
    static const NodeSet &getNodeSet();
};

} // namespace Rapture

#endif // RAPTURE__TERRAIN_NODE_REGISTRY_H
