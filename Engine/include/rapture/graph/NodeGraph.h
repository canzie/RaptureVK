#ifndef RAPTURE__NODE_GRAPH_H
#define RAPTURE__NODE_GRAPH_H

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <rapture/graph/NodeSet.h>
#include <rapture/graph/PinTypes.h>

namespace Rapture {

/**
 * @brief How many nodes a graph may hold
 */
constexpr uint32_t MAX_GRAPH_NODES = 2048;

/**
 * @brief The node id every graph keeps free to mean no node
 */
constexpr uint32_t INVALID_GRAPH_NODE_ID = 0;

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
    uint32_t id = INVALID_GRAPH_NODE_ID;
    NodeTypeId type = INVALID_NODE_TYPE;
    std::vector<std::optional<PinValue>> inputValues = {}; // authored value per input pin, nullopt when unset
    std::vector<std::optional<PinValue>> settingValues = {}; // authored value per setting, nullopt when unset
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
 * @brief One pin of one node, packed so it can key a map
 */
using GraphPinKey = uint64_t;

/**
 * @brief Pack a node id and one of its pin indices into a single key
 * @param nodeId The owning node
 * @param pinIndex The pin index on that node
 * @return The combined key
 */
inline GraphPinKey Graph_pinKey(uint32_t nodeId, uint32_t pinIndex)
{
    return (static_cast<uint64_t>(nodeId) << 32) | pinIndex;
}

/**
 * @brief An authored graph of nodes from one node set: the nodes, their connections, the parameters and the output node
 */
struct NodeGraph {
    std::string name;
    std::vector<GraphNode> nodes;
    std::vector<GraphConnection> connections;
    std::vector<GraphParameter> parameters;
    uint32_t outputNodeId = INVALID_GRAPH_NODE_ID;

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
     * @brief Serializes the graph as it stands, whether or not it is complete
     * @param nodeSet The node set its nodes are from
     * @return The serialized bytes
     */
    std::vector<uint8_t> serialize(const NodeSet &nodeSet) const;

    /**
     * @brief Rebuilds a graph from a blob, a node whose type the set no longer has keeps an invalid type
     * @param blob The serialized bytes
     * @param nodeSet The node set its nodes are from
     * @return The graph, or empty if the blob is damaged or holds more than MAX_GRAPH_NODES nodes
     */
    static std::optional<NodeGraph> deserialize(std::span<const uint8_t> blob, const NodeSet &nodeSet);
};

} // namespace Rapture

#endif // RAPTURE__NODE_GRAPH_H
