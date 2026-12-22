#include <rapture/assets/materials/graph/MaterialGraph.h>

#include <rapture/assets/materials/graph/MaterialNodeRegistry.h>
#include <rapture/core/utils/ByteStream.h>
#include <rapture/core/utils/Log.h>

#include <utility>

namespace Rapture {

std::vector<uint8_t> MaterialGraph::serialize() const
{
    ByteWriter writer;
    writer.writeString(Graph_domainName(domain));
    writer.writeBytes(NodeGraph::serialize(MaterialNodeRegistry::getNodeSet()));
    return writer.take();
}

std::optional<MaterialGraph> MaterialGraph::deserialize(std::span<const uint8_t> blob)
{
    ByteReader reader(blob);
    const std::string domainName = reader.readString();
    if (reader.hasFailed()) {
        RP_CORE_ERROR("Material graph blob is truncated");
        return std::nullopt;
    }

    std::optional<NodeGraph> nodeGraph = NodeGraph::deserialize(reader.getRemaining(), MaterialNodeRegistry::getNodeSet());
    if (!nodeGraph.has_value()) {
        return std::nullopt;
    }

    MaterialGraph graph;
    static_cast<NodeGraph &>(graph) = std::move(*nodeGraph);
    graph.domain = Graph_domainFromName(domainName);
    return graph;
}

} // namespace Rapture
