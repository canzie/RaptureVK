#include "graph/NodeGraphIndex.h"

#include <string>

namespace Rapture {

template <typename Map>
static typename Map::mapped_type s_findPointer(const Map &map, const typename Map::key_type &key)
{
    auto it = map.find(key);
    return it != map.end() ? it->second : nullptr;
}

NodeGraphIndex::NodeGraphIndex(const NodeGraph &graph, const NodeSet &nodeSet) : m_graph(graph)
{
    for (const GraphNode &node : graph.nodes) {
        m_nodeOfId[node.id] = &node;
        m_definitionOfId[node.id] = nodeSet.findDefinition(node.type);
    }
    for (const GraphConnection &connection : graph.connections) {
        m_wireIntoPin[Graph_pinKey(connection.dstNode, connection.dstPin)] = &connection;
        m_sourcesOfId[connection.dstNode].push_back(connection.srcNode);
        m_usedOutputs.insert(Graph_pinKey(connection.srcNode, connection.srcPin));
    }
}

const GraphNode *NodeGraphIndex::findNode(uint32_t nodeId) const
{
    return s_findPointer(m_nodeOfId, nodeId);
}

const NodeDefinition *NodeGraphIndex::findDefinition(uint32_t nodeId) const
{
    return s_findPointer(m_definitionOfId, nodeId);
}

const GraphConnection *NodeGraphIndex::findWireInto(uint32_t nodeId, uint32_t inputPin) const
{
    return s_findPointer(m_wireIntoPin, Graph_pinKey(nodeId, inputPin));
}

bool NodeGraphIndex::isOutputUsed(uint32_t nodeId, uint32_t outputPin) const
{
    return m_usedOutputs.contains(Graph_pinKey(nodeId, outputPin));
}

std::optional<std::vector<uint32_t>> NodeGraphIndex::orderNodesFeeding(std::span<const uint32_t> rootIds) const
{
    enum class Visit {
        NEW,
        WAITING_FOR_SOURCES,
        ORDERED,
    };
    std::unordered_map<uint32_t, Visit> visitOfNode;
    std::vector<uint32_t> order;
    std::vector<uint32_t> stack;
    for (uint32_t rootId : rootIds) {
        stack.push_back(rootId);
        while (!stack.empty()) {
            const uint32_t nodeId = stack.back();
            const Visit visit = visitOfNode[nodeId];
            if (visit != Visit::NEW) {
                stack.pop_back();
                if (visit == Visit::WAITING_FOR_SOURCES) {
                    visitOfNode[nodeId] = Visit::ORDERED;
                    order.push_back(nodeId);
                }
                continue;
            }

            visitOfNode[nodeId] = Visit::WAITING_FOR_SOURCES;
            auto sources = m_sourcesOfId.find(nodeId);
            if (sources == m_sourcesOfId.end()) {
                continue;
            }
            for (uint32_t sourceId : sources->second) {
                const Visit sourceVisit = visitOfNode[sourceId];
                if (sourceVisit == Visit::WAITING_FOR_SOURCES) {
                    return std::nullopt;
                }
                if (sourceVisit == Visit::NEW && findNode(sourceId) != nullptr) {
                    stack.push_back(sourceId);
                }
            }
        }
    }
    return order;
}

bool NodeGraphIndex::checkWireEnds(const GraphConnection &wire, std::vector<GraphDiagnostic> &diagnostics) const
{
    if (findNode(wire.srcNode) == nullptr) {
        diagnostics.push_back({GraphDiagnosticLevel::ERROR,
                               "connection references a missing source node " + std::to_string(wire.srcNode), wire.dstNode});
        return false;
    }
    if (findNode(wire.dstNode) == nullptr) {
        diagnostics.push_back({GraphDiagnosticLevel::ERROR,
                               "connection references a missing destination node " + std::to_string(wire.dstNode), wire.srcNode});
        return false;
    }

    const NodeDefinition *source = findDefinition(wire.srcNode);
    const NodeDefinition *destination = findDefinition(wire.dstNode);
    if (source == nullptr || destination == nullptr) {
        return false;
    }
    if (wire.srcPin >= source->outputs.size()) {
        diagnostics.push_back({GraphDiagnosticLevel::ERROR,
                               "connection uses output pin " + std::to_string(wire.srcPin) + " but the node has " +
                                   std::to_string(source->outputs.size()),
                               wire.srcNode});
    }
    if (wire.dstPin >= destination->inputs.size()) {
        diagnostics.push_back({GraphDiagnosticLevel::ERROR,
                               "connection uses input pin " + std::to_string(wire.dstPin) + " but the node has " +
                                   std::to_string(destination->inputs.size()),
                               wire.dstNode});
        return false;
    }

    // a texture is a bindless index, so it converts to and from no other pin type
    if (wire.srcPin < source->outputs.size()) {
        const bool sourceIsTexture = source->outputs[wire.srcPin].type == PinType::TEXTURE;
        const bool destinationIsTexture = destination->inputs[wire.dstPin].type == PinType::TEXTURE;
        if (sourceIsTexture != destinationIsTexture) {
            diagnostics.push_back({GraphDiagnosticLevel::ERROR,
                                   "input pin '" + destination->inputs[wire.dstPin].name + "' is wired to a " +
                                       (sourceIsTexture ? "texture" : "non-texture") + " output but takes a " +
                                       (destinationIsTexture ? "texture" : "non-texture") + " value",
                                   wire.dstNode});
        }
    }
    return true;
}

void NodeGraphIndex::checkNodes(std::span<const uint32_t> nodeIds, std::vector<GraphDiagnostic> &diagnostics) const
{
    for (uint32_t nodeId : nodeIds) {
        const GraphNode *node = findNode(nodeId);
        if (node != nullptr && findDefinition(nodeId) == nullptr) {
            diagnostics.push_back(
                {GraphDiagnosticLevel::ERROR, "node uses an unregistered type " + std::to_string(node->type), nodeId});
        }
    }

    const std::unordered_set<uint32_t> checkedIds(nodeIds.begin(), nodeIds.end());
    std::unordered_set<GraphPinKey> wiredInputs;
    for (const GraphConnection &wire : m_graph.connections) {
        const bool destinationIsMissing = findNode(wire.dstNode) == nullptr;
        if (!destinationIsMissing && !checkedIds.contains(wire.dstNode)) {
            continue;
        }
        if (checkWireEnds(wire, diagnostics) && !wiredInputs.insert(Graph_pinKey(wire.dstNode, wire.dstPin)).second) {
            diagnostics.push_back({GraphDiagnosticLevel::ERROR,
                                   "input pin " + std::to_string(wire.dstPin) + " has more than one incoming connection",
                                   wire.dstNode});
        }
    }
}

void NodeGraphIndex::checkParameterNodes(std::span<const uint32_t> nodeIds, std::vector<GraphDiagnostic> &diagnostics) const
{
    for (uint32_t nodeId : nodeIds) {
        const NodeDefinition *definition = findDefinition(nodeId);
        if (!definition->parameter) {
            continue;
        }
        const PinType outputType = definition->outputs[0].type;
        const GraphParameter *parameter = m_graph.findParameter(findNode(nodeId)->parameterId);
        if (parameter == nullptr) {
            diagnostics.push_back({GraphDiagnosticLevel::ERROR, "parameter node reads no parameter of the graph", nodeId});
        } else if (parameter->type != outputType) {
            diagnostics.push_back({GraphDiagnosticLevel::ERROR,
                                   "parameter node outputs a " + std::string(Graph_pinTypeName(outputType)) + " but '" +
                                       parameter->name + "' holds a " + Graph_pinTypeName(parameter->type),
                                   nodeId});
        }
    }
}

} // namespace Rapture
