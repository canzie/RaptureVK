#ifndef RAPTURE__MATERIAL_GRAPH_H
#define RAPTURE__MATERIAL_GRAPH_H

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/materials/MaterialParameters.h>
#include <rapture/assets/materials/graph/GraphDomain.h>
#include <rapture/assets/materials/graph/MaterialGraphTypes.h>

namespace Rapture {

/**
 * @brief A value a graph exposes to its instances, read by the parameter nodes that name it
 */
struct GraphParameter {
    uint32_t id = 0;
    ParameterId name = {};
    PinType type = PinType::FLOAT;
    PinValue defaultValue = {};
    bool locked = false;
    std::optional<PinValue> min = std::nullopt; // lowest value an instance may set, component by component
    std::optional<PinValue> max = std::nullopt; // highest value an instance may set, component by component
};

/**
 * @brief One placed node instance in a material graph
 */
struct GraphNode {
    uint32_t id = 0;
    GraphNodeType type = GraphNodeType::NONE;
    std::vector<std::optional<PinValue>> inputValues = {}; // authored value per input pin, nullopt when unset
    uint32_t parameterId = 0;                              // only read on parameter nodes
};

/**
 * @brief A directed link from a source node output pin to a destination node input pin
 */
struct GraphConnection {
    uint32_t srcNode = 0;
    uint32_t srcPin = 0;
    uint32_t dstNode = 0;
    uint32_t dstPin = 0;
};

/**
 * @brief An authored surface graph: its domain, nodes, connections, and the output node
 */
struct MaterialGraph {
    std::string name;
    GraphDomain domain = GD_SURFACE; // which inputs the nodes may read and which passes it compiles to
    std::vector<GraphNode> nodes;
    std::vector<GraphConnection> connections;
    std::vector<GraphParameter> parameters;
    uint32_t outputNodeId = 0;

    /**
     * @brief Find a node by id
     * @param id The node id to look up
     * @return Pointer to the node, or nullptr if not present
     */
    const GraphNode *findNode(uint32_t id) const;

    /**
     * @brief Find a parameter by id
     * @param id The parameter id to look up
     * @return Pointer to the parameter, or nullptr if not present
     */
    const GraphParameter *findParameter(uint32_t id) const;

    /**
     * @brief Serializes this graph into a self-contained blob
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
