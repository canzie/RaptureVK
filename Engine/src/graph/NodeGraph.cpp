#include <rapture/graph/NodeGraph.h>

namespace Rapture {

const GraphNode *NodeGraph::findNode(uint32_t id) const
{
    for (const auto &node : nodes) {
        if (node.id == id) {
            return &node;
        }
    }
    return nullptr;
}

const GraphParameter *NodeGraph::findParameter(uint32_t id) const
{
    for (const GraphParameter &parameter : parameters) {
        if (parameter.id == id) {
            return &parameter;
        }
    }
    return nullptr;
}

} // namespace Rapture
