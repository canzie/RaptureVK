#ifndef RAPTURE__NODE_GRAPH_INDEX_H
#define RAPTURE__NODE_GRAPH_INDEX_H

#include <rapture/graph/GraphDiagnostic.h>
#include <rapture/graph/NodeGraph.h>
#include <rapture/graph/NodeSet.h>

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Rapture {

/**
 * @brief A graph's nodes and wires by id and pin, with the checks and ordering every kind of graph needs to run
 *
 * The graph and the node set have to outlive it, and the graph can not change.
 */
class NodeGraphIndex {
  public:
    /**
     * @brief Indexes a graph
     * @param graph The graph
     * @param nodeSet The node set its nodes are from
     */
    NodeGraphIndex(const NodeGraph &graph, const NodeSet &nodeSet);

    /**
     * @brief Look up a node
     * @param nodeId The node id
     * @return The node, or nullptr if the graph has no such node
     */
    const GraphNode *findNode(uint32_t nodeId) const;

    /**
     * @brief Look up the definition of a node's type
     * @param nodeId The node id
     * @return The definition, or nullptr if the graph has no such node or its type is unknown
     */
    const NodeDefinition *findDefinition(uint32_t nodeId) const;

    /**
     * @brief Look up the wire into an input pin
     * @param nodeId The node id
     * @param inputPin The input pin
     * @return The wire, or nullptr if nothing is connected
     */
    const GraphConnection *findWireInto(uint32_t nodeId, uint32_t inputPin) const;

    /**
     * @brief Whether any wire starts at an output pin
     * @param nodeId The node id
     * @param outputPin The output pin
     * @return True if a wire does
     */
    bool isOutputUsed(uint32_t nodeId, uint32_t outputPin) const;

    /**
     * @brief Orders the nodes feeding some nodes, each after the ones it reads
     * @param rootIds The nodes to walk back from, which are ordered too
     * @return The node ids in order, or empty if there is a loop
     */
    std::optional<std::vector<uint32_t>> orderNodesFeeding(std::span<const uint32_t> rootIds) const;

    /**
     * @brief Checks that nodes have a known type and that the wires into them fit
     * @param nodeIds The nodes to check
     * @param diagnostics Receives an error for everything wrong
     */
    void checkNodes(std::span<const uint32_t> nodeIds, std::vector<GraphDiagnostic> &diagnostics) const;

    /**
     * @brief Checks that parameter nodes read a parameter of the type they output
     * @param nodeIds The nodes to check, all of a known type
     * @param diagnostics Receives an error for everything wrong
     */
    void checkParameterNodes(std::span<const uint32_t> nodeIds, std::vector<GraphDiagnostic> &diagnostics) const;

  private:
    bool checkWireEnds(const GraphConnection &wire, std::vector<GraphDiagnostic> &diagnostics) const;

  private:
    const NodeGraph &m_graph;
    std::unordered_map<uint32_t, const GraphNode *> m_nodeOfId;
    std::unordered_map<uint32_t, const NodeDefinition *> m_definitionOfId;
    std::unordered_map<GraphPinKey, const GraphConnection *> m_wireIntoPin;
    std::unordered_map<uint32_t, std::vector<uint32_t>> m_sourcesOfId;
    std::unordered_set<GraphPinKey> m_usedOutputs;
};

} // namespace Rapture

#endif // RAPTURE__NODE_GRAPH_INDEX_H
