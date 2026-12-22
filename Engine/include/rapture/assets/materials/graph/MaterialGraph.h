#ifndef RAPTURE__MATERIAL_GRAPH_H
#define RAPTURE__MATERIAL_GRAPH_H

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/materials/MaterialParameters.h>
#include <rapture/assets/materials/graph/GraphDomain.h>
#include <rapture/assets/materials/graph/MaterialGraphTypes.h>
#include <rapture/graph/NodeGraph.h>

namespace Rapture {

/**
 * @brief An authored material graph, built from the material node set
 */
struct MaterialGraph : NodeGraph {
    GraphDomain domain = GD_SURFACE; // which inputs the nodes may read and which passes it compiles to

    /**
     * @brief Serializes this graph as it stands, whether or not it compiles
     * @return The serialized bytes
     */
    std::vector<uint8_t> serialize() const;

    /**
     * @brief Rebuilds a graph from a blob
     * @param blob The serialized bytes
     * @return The graph, or empty on failure
     */
    static std::optional<MaterialGraph> deserialize(std::span<const uint8_t> blob);
};

} // namespace Rapture

#endif // RAPTURE__MATERIAL_GRAPH_H
