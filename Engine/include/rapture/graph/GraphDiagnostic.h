#ifndef RAPTURE__GRAPH_DIAGNOSTIC_H
#define RAPTURE__GRAPH_DIAGNOSTIC_H

#include <rapture/graph/NodeGraph.h>

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>

namespace Rapture {

/**
 * @brief How bad a graph diagnostic is, ordered least to most severe
 */
enum class GraphDiagnosticLevel {
    INFO,    // informational, e.g. a dead node was eliminated
    WARNING, // suspicious but the graph can be used
    ERROR,   // the graph can not be used
};

/**
 * @brief One message about a graph, optionally tied to the node that caused it
 */
struct GraphDiagnostic {
    GraphDiagnosticLevel level;
    std::string message;
    uint32_t nodeId = INVALID_GRAPH_NODE_ID; // INVALID_GRAPH_NODE_ID means the whole graph

    /**
     * @brief Whether any of a graph's diagnostics is an error
     * @param diagnostics The diagnostics
     * @return True if the graph can not be used
     */
    static bool containsError(std::span<const GraphDiagnostic> diagnostics)
    {
        return std::any_of(diagnostics.begin(), diagnostics.end(),
                           [](const GraphDiagnostic &diagnostic) { return diagnostic.level == GraphDiagnosticLevel::ERROR; });
    }
};

} // namespace Rapture

#endif // RAPTURE__GRAPH_DIAGNOSTIC_H
