#include <rapture/graph/NodeGraph.h>

#include <rapture/core/utils/ByteStream.h>
#include <rapture/core/utils/Log.h>

#include <unordered_set>

namespace Rapture {

static constexpr uint32_t GRAPH_BLOB_MAGIC = 0x52474E52; // "RNGR", identifies the blob as a node graph
static constexpr uint32_t GRAPH_BLOB_VERSION = 1;

// The fewest bytes one element takes, which bounds how many of them a blob can hold
static constexpr size_t MIN_AUTHORED_VALUE_BYTES = sizeof(uint8_t);
static constexpr size_t MIN_NODE_BYTES = 5 * sizeof(uint32_t);
static constexpr size_t CONNECTION_BYTES = 4 * sizeof(uint32_t);
static constexpr size_t MIN_PARAMETER_BYTES = 3 * sizeof(uint32_t) + sizeof(PinValue) + 3 * sizeof(uint8_t);

static void s_writeOptionalValue(ByteWriter &writer, const std::optional<PinValue> &value)
{
    writer.write(static_cast<uint8_t>(value.has_value() ? 1 : 0));
    if (value.has_value()) {
        writer.write(*value);
    }
}

static std::optional<PinValue> s_readOptionalValue(ByteReader &reader)
{
    if (reader.read<uint8_t>() == 0) {
        return std::nullopt;
    }
    return reader.read<PinValue>();
}

static void s_writeAuthoredValues(ByteWriter &writer, const std::vector<std::optional<PinValue>> &values)
{
    writer.write(static_cast<uint32_t>(values.size()));
    for (const std::optional<PinValue> &value : values) {
        s_writeOptionalValue(writer, value);
    }
}

static std::vector<std::optional<PinValue>> s_readAuthoredValues(ByteReader &reader)
{
    const uint32_t count = reader.readCount(MIN_AUTHORED_VALUE_BYTES);
    std::vector<std::optional<PinValue>> values;
    values.reserve(count);
    for (uint32_t i = 0; i < count && !reader.hasFailed(); ++i) {
        values.push_back(s_readOptionalValue(reader));
    }
    return values;
}

static GraphNode s_readNode(ByteReader &reader, const NodeSet &nodeSet)
{
    GraphNode node;
    node.id = reader.read<uint32_t>();
    const std::string typeName = reader.readString();
    const NodeDefinition *definition = nodeSet.findDefinitionByTypeName(typeName);
    if (definition != nullptr) {
        node.type = definition->type;
    } else if (!reader.hasFailed()) {
        RP_CORE_WARN("Graph node {} has the unknown type '{}'", node.id, typeName);
    }
    node.inputValues = s_readAuthoredValues(reader);
    node.settingValues = s_readAuthoredValues(reader);
    node.parameterId = reader.read<uint32_t>();
    return node;
}

static std::optional<GraphParameter> s_readParameter(ByteReader &reader)
{
    GraphParameter parameter;
    parameter.id = reader.read<uint32_t>();
    parameter.name = reader.readString();
    const std::string typeName = reader.readString();
    const std::optional<PinType> type = Graph_pinTypeFromName(typeName);
    if (!type.has_value()) {
        RP_CORE_ERROR("Graph parameter '{}' has the unknown type '{}'", parameter.name, typeName);
        return std::nullopt;
    }
    parameter.type = *type;
    parameter.defaultValue = reader.read<PinValue>();
    parameter.locked = reader.read<uint8_t>() != 0;
    parameter.min = s_readOptionalValue(reader);
    parameter.max = s_readOptionalValue(reader);
    return parameter;
}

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

std::vector<uint8_t> NodeGraph::serialize(const NodeSet &nodeSet) const
{
    ByteWriter writer;
    writer.write(GRAPH_BLOB_MAGIC);
    writer.write(GRAPH_BLOB_VERSION);
    writer.writeString(name);
    writer.write(outputNodeId);

    writer.write(static_cast<uint32_t>(nodes.size()));
    for (const GraphNode &node : nodes) {
        const NodeDefinition *definition = nodeSet.findDefinition(node.type);
        writer.write(node.id);
        writer.writeString(definition != nullptr ? std::string_view(definition->typeName) : std::string_view());
        s_writeAuthoredValues(writer, node.inputValues);
        s_writeAuthoredValues(writer, node.settingValues);
        writer.write(node.parameterId);
    }

    writer.write(static_cast<uint32_t>(connections.size()));
    for (const GraphConnection &connection : connections) {
        writer.write(connection);
    }

    writer.write(static_cast<uint32_t>(parameters.size()));
    for (const GraphParameter &parameter : parameters) {
        writer.write(parameter.id);
        writer.writeString(parameter.name);
        writer.writeString(Graph_pinTypeName(parameter.type));
        writer.write(parameter.defaultValue);
        writer.write(static_cast<uint8_t>(parameter.locked ? 1 : 0));
        s_writeOptionalValue(writer, parameter.min);
        s_writeOptionalValue(writer, parameter.max);
    }
    return writer.take();
}

std::optional<NodeGraph> NodeGraph::deserialize(std::span<const uint8_t> blob, const NodeSet &nodeSet)
{
    ByteReader reader(blob);
    if (reader.read<uint32_t>() != GRAPH_BLOB_MAGIC) {
        RP_CORE_ERROR("Graph blob has an invalid magic");
        return std::nullopt;
    }
    const uint32_t version = reader.read<uint32_t>();
    if (version != GRAPH_BLOB_VERSION) {
        RP_CORE_ERROR("Graph blob version {} is unsupported", version);
        return std::nullopt;
    }

    NodeGraph graph;
    graph.name = reader.readString();
    graph.outputNodeId = reader.read<uint32_t>();

    const uint32_t nodeCount = reader.readCount(MIN_NODE_BYTES);
    if (nodeCount > MAX_GRAPH_NODES) {
        RP_CORE_ERROR("Graph '{}' has {} nodes, a graph holds at most {}", graph.name, nodeCount, MAX_GRAPH_NODES);
        return std::nullopt;
    }
    graph.nodes.reserve(nodeCount);
    std::unordered_set<uint32_t> nodeIds;
    for (uint32_t i = 0; i < nodeCount && !reader.hasFailed(); ++i) {
        graph.nodes.push_back(s_readNode(reader, nodeSet));
        const uint32_t nodeId = graph.nodes.back().id;
        if (!reader.hasFailed() && (nodeId == INVALID_GRAPH_NODE_ID || !nodeIds.insert(nodeId).second)) {
            RP_CORE_ERROR("Graph '{}' uses the node id {} twice or without it being valid", graph.name, nodeId);
            return std::nullopt;
        }
    }

    const uint32_t connectionCount = reader.readCount(CONNECTION_BYTES);
    graph.connections.reserve(connectionCount);
    for (uint32_t i = 0; i < connectionCount; ++i) {
        graph.connections.push_back(reader.read<GraphConnection>());
    }

    const uint32_t parameterCount = reader.readCount(MIN_PARAMETER_BYTES);
    graph.parameters.reserve(parameterCount);
    for (uint32_t i = 0; i < parameterCount && !reader.hasFailed(); ++i) {
        std::optional<GraphParameter> parameter = s_readParameter(reader);
        if (!parameter.has_value()) {
            return std::nullopt;
        }
        graph.parameters.push_back(std::move(*parameter));
    }

    if (reader.hasFailed()) {
        RP_CORE_ERROR("Graph '{}' is truncated", graph.name);
        return std::nullopt;
    }
    return graph;
}

} // namespace Rapture
