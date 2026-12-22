#ifndef RAPTURE__NODE_GRAPH_H
#define RAPTURE__NODE_GRAPH_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <rapture/graph/NodeSet.h>
#include <rapture/graph/PinTypes.h>

namespace Rapture {

/**
 * @brief A value a graph exposes to its instances, read by the parameter nodes that name it
 */
struct GraphParameter {
    uint32_t id = 0;
    std::string name = {};
    PinType type = PinType::FLOAT;
    PinValue defaultValue = {};
    bool locked = false;
    std::optional<PinValue> min = std::nullopt; // lowest value an instance may set, component by component
    std::optional<PinValue> max = std::nullopt; // highest value an instance may set, component by component
};

/**
 * @brief One placed node instance in a graph
 */
struct GraphNode {
    uint32_t id = 0;
    NodeTypeId type = INVALID_NODE_TYPE;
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
 * @brief An authored graph of nodes from one node set: the nodes, their connections, the parameters and the output node
 */
struct NodeGraph {
    std::string name;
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
};

} // namespace Rapture

#endif // RAPTURE__NODE_GRAPH_H
