#include <rapture/assets/materials/graph/MaterialGraphCompiler.h>

#include "graph/NodeGraphIndex.h"

#include <cstdio>
#include <cstring>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include <rapture/assets/materials/graph/MaterialNodeRegistry.h>
#include <rapture/assets/materials/graph/NoiseNodeTexture.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/rp_assert.h>

namespace Rapture {

using DiagnosticList = std::vector<GraphDiagnostic>;

// One emitted GLSL local standing in for a node output pin, tracked so consumers can reference it
struct EmittedVar {
    std::string var;
    PinType type;
};
using EmittedMap = std::unordered_map<GraphPinKey, EmittedVar>;

/**
 * @brief Every slot of the instance slice: the inline pin values by pin, the parameters and own textures by node
 */
struct SliceLayout {
    GraphSlotMapping pins = {};
    std::unordered_map<uint32_t, GraphPoolSlot> parameters = {}; // parameter node id -> its slot
    std::unordered_map<uint32_t, GraphBufferOffset> ownTextures = {}; // node id -> the texture its settings pick or describe
};

/**
 * @brief Indexed, resolved view of a graph, built once and shared by every compile phase
 *
 * Validation, resource assignment and each pass emit read these maps instead of re-scanning the
 * node and connection lists, so the compiler is linear in the graph size rather than quadratic.
 */
struct GraphContext {
    const MaterialGraph &graph;
    const GraphDomainDefinition &domain;
    const GraphNode &sink;
    const NodeDefinition &sinkDef;
    NodeGraphIndex index;
};

static void s_addDiagnostic(DiagnosticList &diagnostics, GraphDiagnosticLevel level, std::string message,
                            uint32_t nodeId)
{
    diagnostics.push_back({level, std::move(message), nodeId});
}

static void s_replaceAll(std::string &str, std::string_view from, std::string_view to)
{
    size_t pos = 0;
    while ((pos = str.find(from, pos)) != std::string::npos) {
        str.replace(pos, from.length(), to);
        pos += to.length();
    }
}

static std::string s_formatFloat(float value)
{
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%g", value);
    std::string result = buffer;
    if (result.find('.') == std::string::npos && result.find('e') == std::string::npos && result.find('n') == std::string::npos) {
        result += ".0";
    }
    return result;
}

static std::string s_literal(const PinValue &value, PinType type)
{
    switch (type) {
    case PinType::FLOAT:
        return s_formatFloat(value.f);
    case PinType::INT:
        return std::to_string(value.i);
    case PinType::VEC2:
        return "vec2(" + s_formatFloat(value.v2.x) + ", " + s_formatFloat(value.v2.y) + ")";
    case PinType::VEC3:
        return "vec3(" + s_formatFloat(value.v3.x) + ", " + s_formatFloat(value.v3.y) + ", " + s_formatFloat(value.v3.z) + ")";
    case PinType::VEC4:
        return "vec4(" + s_formatFloat(value.v4.x) + ", " + s_formatFloat(value.v4.y) + ", " + s_formatFloat(value.v4.z) + ", " +
               s_formatFloat(value.v4.w) + ")";
    case PinType::TEXTURE:
        RP_CORE_ERROR("Graph compiler asked for a numeric literal of a texture pin, textures carry no literal");
        break;
    }
    return "vec4(0.0)";
}

static std::string s_coerce(std::string_view expr, PinType from, PinType to)
{
    if (from == to) return std::string(expr);

    uint32_t fromComponents = Graph_pinTypeComponents(from);
    uint32_t toComponents = Graph_pinTypeComponents(to);

    // A scalar source converts or splats through the target type constructor
    if (fromComponents == 1) {
        return std::string(Graph_pinTypeGlsl(to)) + "(" + std::string(expr) + ")";
    }
    // A vector into a scalar takes the first channel, converting to int if needed
    if (toComponents == 1) {
        std::string channel = "(" + std::string(expr) + ").x";
        return to == PinType::INT ? "int(" + channel + ")" : channel;
    }

    if (fromComponents > toComponents) {
        return "(" + std::string(expr) + ")" + (toComponents == 2 ? ".xy" : ".xyz");
    }
    if (from == PinType::VEC2 && to == PinType::VEC3) return "vec3(" + std::string(expr) + ", 0.0)";
    if (from == PinType::VEC2 && to == PinType::VEC4) return "vec4(" + std::string(expr) + ", 0.0, 0.0)";
    if (from == PinType::VEC3 && to == PinType::VEC4) return "vec4(" + std::string(expr) + ", 1.0)";
    return std::string(expr);
}

// A single raw uint of the instance slice, read as u_graphPool.data[base + offset]
static std::string s_poolElem(GraphBufferOffset offset)
{
    return "u_graphPool.data[base + " + std::to_string(offset) + "]";
}

// The instance slice value at offset, reconstructed at its pin type from the packed uints
static std::string s_poolRead(GraphBufferOffset offset, PinType type)
{
    switch (type) {
    case PinType::FLOAT:
        return "uintBitsToFloat(" + s_poolElem(offset) + ")";
    case PinType::INT:
        return "int(" + s_poolElem(offset) + ")";
    case PinType::VEC2:
        return "vec2(uintBitsToFloat(" + s_poolElem(offset) + "), uintBitsToFloat(" + s_poolElem(offset + 1) + "))";
    case PinType::VEC3:
        return "vec3(uintBitsToFloat(" + s_poolElem(offset) + "), uintBitsToFloat(" + s_poolElem(offset + 1) +
               "), uintBitsToFloat(" + s_poolElem(offset + 2) + "))";
    case PinType::VEC4:
        return "vec4(uintBitsToFloat(" + s_poolElem(offset) + "), uintBitsToFloat(" + s_poolElem(offset + 1) +
               "), uintBitsToFloat(" + s_poolElem(offset + 2) + "), uintBitsToFloat(" + s_poolElem(offset + 3) + "))";
    case PinType::TEXTURE:
        return s_poolElem(offset);
    }
    return "0.0";
}

// Write a value's component bit patterns into the slice, growing it to fit
static void s_packValue(GraphInstanceData &slice, GraphBufferOffset offset, const PinValue &value, PinType type)
{
    uint32_t components = Graph_pinTypeComponents(type);
    if (slice.size() < offset + components) slice.resize(offset + components, 0u);

    if (type == PinType::INT) {
        slice[offset] = static_cast<uint32_t>(value.i);
        return;
    }
    for (uint32_t component = 0; component < components; ++component) {
        float scalar = (&value.v4.x)[component];
        std::memcpy(&slice[offset + component], &scalar, sizeof(float));
    }
}

/**
 * @brief Report every node reading an input its domain does not provide
 */
static void s_validateDomainInputs(const GraphContext &ctx, DiagnosticList &diagnostics)
{
    for (const auto &node : ctx.graph.nodes) {
        if (ctx.index.findDefinition(node.id) == nullptr) {
            continue; // unregistered type already reported
        }

        std::string_view missing;
        if (!Graph_nodeFitsDomain(*MaterialNodeRegistry::findGlsl(node.type), ctx.domain, &missing)) {
            s_addDiagnostic(diagnostics, GraphDiagnosticLevel::ERROR,
                            "node type " + std::string(MaterialNodeRegistry::getNodeSet().getTypeName(node.type)) + " reads the input '" +
                                std::string(missing) + "', which the " + Graph_domainName(ctx.domain.id) +
                                " domain does not provide",
                            node.id);
        }
    }
}

/**
 * @brief Report every texture pin on a live node that has no texture wired or set
 *
 * A texture pin has no literal fallback, so a live one must be wired or authored. A dead node is
 * never emitted, so it may be left unfinished.
 */
static void s_validateLiveTexturePins(const GraphContext &ctx, const std::vector<uint32_t> &order, DiagnosticList &diagnostics)
{
    for (uint32_t nodeId : order) {
        const GraphNode *node = ctx.index.findNode(nodeId);
        const NodeDefinition *def = ctx.index.findDefinition(nodeId);
        for (uint32_t i = 0; i < def->inputs.size(); ++i) {
            if (def->inputs[i].type != PinType::TEXTURE) {
                continue;
            }
            bool wired = ctx.index.findWireInto(nodeId, i) != nullptr;
            bool authored = i < node->inputValues.size() && node->inputValues[i].has_value() &&
                            node->inputValues[i]->texture != INVALID_ASSET_HANDLE;
            if (!wired && !authored) {
                s_addDiagnostic(diagnostics, GraphDiagnosticLevel::ERROR,
                                "input pin '" + def->inputs[i].name + "' requires a texture but none is connected or set", nodeId);
            }
        }
    }
}

/**
 * @brief The texture setting of a node, or -1 when it has none
 */
static int s_findTextureSetting(const NodeDefinition &def)
{
    for (size_t i = 0; i < def.settings.size(); ++i) {
        if (def.settings[i].type == PinType::TEXTURE) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

/**
 * @brief The texture picked in a node's settings, INVALID_ASSET_HANDLE when it picks none
 */
static AssetHandle s_getPickedTexture(const GraphNode &node, const NodeDefinition &def)
{
    const int setting = s_findTextureSetting(def);
    if (setting < 0 || static_cast<size_t>(setting) >= node.settingValues.size() ||
        !node.settingValues[static_cast<size_t>(setting)].has_value()) {
        return INVALID_ASSET_HANDLE;
    }
    return node.settingValues[static_cast<size_t>(setting)]->texture;
}

/**
 * @brief Report every live node that picks a texture in its settings but has none picked
 */
static void s_validateLivePickedTextures(const GraphContext &ctx, const std::vector<uint32_t> &order, DiagnosticList &diagnostics)
{
    for (uint32_t nodeId : order) {
        const NodeDefinition *def = ctx.index.findDefinition(nodeId);
        if (s_findTextureSetting(*def) >= 0 && s_getPickedTexture(*ctx.index.findNode(nodeId), *def) == INVALID_ASSET_HANDLE) {
            s_addDiagnostic(diagnostics, GraphDiagnosticLevel::ERROR, "'" + def->name + "' has no texture picked",
                            nodeId);
        }
    }
}

/**
 * @brief Report every parameter without a name or with a name another parameter already uses
 *
 * An instance sets a parameter by name, so a name must pick out exactly one slot.
 */
static void s_validateParameterNames(const MaterialGraph &graph, DiagnosticList &diagnostics)
{
    std::unordered_set<std::string_view> names;
    for (const GraphParameter &parameter : graph.parameters) {
        if (parameter.name.empty()) {
            s_addDiagnostic(diagnostics, GraphDiagnosticLevel::ERROR, "a parameter has no name", INVALID_GRAPH_NODE_ID);
        } else if (!names.insert(parameter.name).second) {
            s_addDiagnostic(diagnostics, GraphDiagnosticLevel::ERROR,
                            "parameter name '" + parameter.name + "' is used by more than one parameter", INVALID_GRAPH_NODE_ID);
        }
    }
}

/**
 * @brief Emit an info diagnostic for every node that does not feed the output
 */
static void s_reportDeadNodes(const GraphContext &ctx, const std::vector<uint32_t> &order, DiagnosticList &diagnostics)
{
    std::unordered_set<uint32_t> reachable(order.begin(), order.end());
    for (const auto &node : ctx.graph.nodes) {
        if (reachable.count(node.id) == 0) {
            s_addDiagnostic(diagnostics, GraphDiagnosticLevel::INFO,
                            "node does not affect the output and was eliminated", node.id);
        }
    }
}

static GraphBufferOffset s_reserveSlot(GraphInstanceData &defaults, GraphBufferOffset &next, PinType type)
{
    GraphBufferOffset offset = next;
    next += Graph_pinTypeComponents(type);
    if (defaults.size() < next) {
        defaults.resize(next, 0u);
    }
    return offset;
}

// TODO: an optimised compile that bakes inline values into literals instead of giving them slots
/**
 * @brief Lay out the instance slice: one slot per parameter a live node reads, per unwired authored pin and per own texture
 *
 * A wired pin draws its value from upstream and an unauthored pin bakes its literal default. Every
 * unwired texture pin counts as authored, since validation rejected a live one with nothing set. The
 * layout is shared by every pass, and depends on the graph alone so a recompile reproduces it.
 */
static void s_assignResources(const GraphContext &ctx, const std::vector<uint32_t> &order, SliceLayout &layout,
                              CompileResult &result)
{
    GraphBufferOffset next = 0;
    std::unordered_map<uint32_t, GraphPoolSlot> parameterSlots;
    for (uint32_t nodeId : order) {
        const GraphNode *node = ctx.index.findNode(nodeId);
        const NodeDefinition *def = ctx.index.findDefinition(nodeId);

        if (def->parameter) {
            const GraphParameter &parameter = *ctx.graph.findParameter(node->parameterId);
            auto [slot, firstReader] = parameterSlots.try_emplace(parameter.id);
            if (firstReader) {
                GraphBufferOffset offset = s_reserveSlot(result.defaults, next, parameter.type);
                if (parameter.type == PinType::TEXTURE) {
                    result.textureSlots.push_back({.offset = offset, .texture = parameter.defaultValue.texture});
                } else {
                    s_packValue(result.defaults, offset, parameter.defaultValue, parameter.type);
                }
                slot->second = {offset, parameter.type};
                result.parameters.push_back({.name = parameter.name,
                                             .type = parameter.type,
                                             .offset = offset,
                                             .defaultValue = parameter.defaultValue,
                                             .locked = parameter.locked,
                                             .min = parameter.min,
                                             .max = parameter.max});
            }
            layout.parameters[nodeId] = slot->second;
            continue;
        }

        const bool isNoiseNode = NoiseNodeTexture::isNoiseNode(node->type);
        if (isNoiseNode || s_findTextureSetting(*def) >= 0) {
            GraphBufferOffset offset = s_reserveSlot(result.defaults, next, PinType::TEXTURE);
            layout.ownTextures[nodeId] = offset;
            result.textureSlots.push_back({.offset = offset,
                                           .texture = s_getPickedTexture(*node, *def),
                                           .noiseNodeId = isNoiseNode ? nodeId : INVALID_GRAPH_NODE_ID});
        }

        for (uint32_t i = 0; i < def->inputs.size(); ++i) {
            if (ctx.index.findWireInto(nodeId, i) != nullptr || def->inputs[i].suppliedByNode) {
                continue;
            }

            const PinDef &pin = def->inputs[i];
            if (pin.type == PinType::TEXTURE) {
                GraphBufferOffset offset = s_reserveSlot(result.defaults, next, PinType::TEXTURE);
                layout.pins.slots[Graph_pinKey(nodeId, i)] = {offset, PinType::TEXTURE};
                bool authored = i < node->inputValues.size() && node->inputValues[i].has_value();
                result.textureSlots.push_back({.offset = offset, .texture = authored ? node->inputValues[i]->texture : INVALID_ASSET_HANDLE});
                continue;
            }

            if (i >= node->inputValues.size() || !node->inputValues[i].has_value()) {
                continue;
            }
            GraphBufferOffset offset = s_reserveSlot(result.defaults, next, pin.type);
            s_packValue(result.defaults, offset, *node->inputValues[i], pin.type);
            layout.pins.slots[Graph_pinKey(nodeId, i)] = {offset, pin.type};
        }
    }
    result.mapping = layout.pins;
}

/**
 * @brief Resolve the expression feeding one input pin, coerced to the pin type
 *
 * A wired pin uses its upstream local; an unwired pin takes what its node supplies for it, reads its
 * authored slot from the instance slice, or bakes its literal default when nothing was authored.
 */
static std::string s_resolveInput(const GraphContext &ctx, const SliceLayout &layout, const EmittedMap &emitted,
                                  const GraphNode &node, const PinDef &pin, uint32_t pinIndex)
{
    if (const GraphConnection *wire = ctx.index.findWireInto(node.id, pinIndex)) {
        auto it = emitted.find(Graph_pinKey(wire->srcNode, wire->srcPin));
        if (it != emitted.end()) {
            return s_coerce(it->second.var, it->second.type, pin.type);
        }
    }

    if (pin.suppliedByNode) {
        return MaterialNodeRegistry::findGlsl(node.type)->suppliedInputs[pinIndex];
    }

    auto slot = layout.pins.slots.find(Graph_pinKey(node.id, pinIndex));
    if (pin.type == PinType::TEXTURE) {
        RP_ASSERT(slot != layout.pins.slots.end(), "texture pin reached codegen without a slot, validation should have rejected it");
        return s_poolElem(slot->second.offset);
    }
    if (slot != layout.pins.slots.end()) {
        return s_poolRead(slot->second.offset, slot->second.type);
    }
    return s_literal(pin.defaultValue, pin.type);
}

/**
 * @brief Substitute a node definition template into its concrete GLSL expression
 *
 * A {pin} placeholder resolves to an upstream local or a slice read, {texture} to the slot of the node's
 * own texture, a {$name} placeholder to the domain's expression for that input.
 */
static std::string s_emitNodeExpr(const GraphContext &ctx, const NodeDefinition &def, const GraphNode &node,
                                  const SliceLayout &layout, const EmittedMap &emitted, std::string_view templateStr)
{
    std::string expr(templateStr);
    for (uint32_t i = 0; i < def.inputs.size(); ++i) {
        s_replaceAll(expr, "{" + def.inputs[i].name + "}", s_resolveInput(ctx, layout, emitted, node, def.inputs[i], i));
    }
    if (auto ownTexture = layout.ownTextures.find(node.id); ownTexture != layout.ownTextures.end()) {
        s_replaceAll(expr, "{texture}", s_poolElem(ownTexture->second));
    }
    Graph_substituteDomainInputs(expr, ctx.domain);
    return expr;
}

/**
 * @brief Emit one local per live node output, in dependency order, into emitted
 */
static std::string s_emitLocals(const GraphContext &ctx, const std::vector<uint32_t> &order, const SliceLayout &layout,
                                EmittedMap &emitted)
{
    std::string body;
    uint32_t counter = 0;
    for (uint32_t nodeId : order) {
        if (nodeId == ctx.sink.id) continue;
        const GraphNode *node = ctx.index.findNode(nodeId);
        const NodeDefinition *def = ctx.index.findDefinition(nodeId);
        const MaterialNodeGlsl *glsl = MaterialNodeRegistry::findGlsl(node->type);

        for (uint32_t pin = 0; pin < def->outputs.size(); ++pin) {
            if (!ctx.index.isOutputUsed(nodeId, pin)) continue;
            const PinDef &outPin = def->outputs[pin];
            std::string var = "_n" + std::to_string(counter++);

            std::string expr;
            if (def->parameter) {
                const GraphPoolSlot &slot = layout.parameters.at(nodeId);
                expr = s_poolRead(slot.offset, slot.type);
            } else {
                expr = s_emitNodeExpr(ctx, *def, *node, layout, emitted, glsl->outputExpressions[pin]);
            }
            body += std::string(Graph_pinTypeGlsl(outPin.type)) + " " + var + "=" + expr + ";\n";
            emitted[Graph_pinKey(nodeId, pin)] = {std::move(var), outPin.type};
        }
    }
    return body;
}

/**
 * @brief The sink input pin a field binds to, or -1 for a constant field or an absent pin
 */
static int s_fieldPin(const NodeDefinition &sinkDef, const GraphOutputField &field)
{
    if (field.constant) {
        return -1;
    }
    for (uint32_t i = 0; i < sinkDef.inputs.size(); ++i) {
        if (sinkDef.inputs[i].name == field.name) return static_cast<int>(i);
    }
    return -1;
}

/**
 * @brief A field's fallback with its domain input references bound
 */
static std::string s_fallbackExpr(const GraphContext &ctx, const GraphOutputField &field)
{
    std::string expr(field.fallback);
    Graph_substituteDomainInputs(expr, ctx.domain);
    return expr;
}

/**
 * @brief The value expression for one output field: its bound pin, its authored slot, its fallback, or its pin's default
 */
static std::string s_emitFieldValue(const GraphContext &ctx, const GraphOutputField &field, const SliceLayout &layout,
                                    const EmittedMap &emitted)
{
    int pinIndex = s_fieldPin(ctx.sinkDef, field);
    if (pinIndex < 0) {
        return s_fallbackExpr(ctx, field);
    }

    uint32_t pin = static_cast<uint32_t>(pinIndex);
    if (const GraphConnection *wire = ctx.index.findWireInto(ctx.sink.id, pin)) {
        auto it = emitted.find(Graph_pinKey(wire->srcNode, wire->srcPin));
        if (it != emitted.end()) {
            return s_coerce(it->second.var, it->second.type, field.type);
        }
    }

    auto slot = layout.pins.slots.find(Graph_pinKey(ctx.sink.id, pin));
    if (slot != layout.pins.slots.end()) {
        return s_coerce(s_poolRead(slot->second.offset, slot->second.type), slot->second.type, field.type);
    }
    if (!field.fallback.empty()) {
        return s_fallbackExpr(ctx, field);
    }
    const PinDef &pinDef = ctx.sinkDef.inputs[pin];
    return s_coerce(s_literal(pinDef.defaultValue, pinDef.type), pinDef.type, field.type);
}

/**
 * @brief The nodes feeding the sink pins this pass's fields drive, its topo roots
 */
static std::vector<uint32_t> s_passRoots(const GraphContext &ctx, const GraphPassDefinition &pass)
{
    std::vector<uint32_t> roots;
    for (const auto &field : pass.fields) {
        int pinIndex = s_fieldPin(ctx.sinkDef, field);
        if (pinIndex < 0) {
            continue;
        }
        if (const GraphConnection *wire = ctx.index.findWireInto(ctx.sink.id, static_cast<uint32_t>(pinIndex))) {
            roots.push_back(wire->srcNode);
        }
    }
    return roots;
}

/**
 * @brief Compile one pass to its GLSL function body: DCE from the pass roots, locals, then field writes
 */
static CompiledFunction s_emitPass(const GraphContext &ctx, const GraphPassDefinition &pass, const SliceLayout &layout)
{
    const std::optional<std::vector<uint32_t>> order = ctx.index.orderNodesFeeding(s_passRoots(ctx, pass));
    RP_ASSERT(order.has_value(), "a graph with a cycle reached codegen, validation should have rejected it");

    EmittedMap emitted;
    std::string body = s_emitLocals(ctx, *order, layout, emitted);
    for (const auto &field : pass.fields) {
        body += "surf." + std::string(field.name) + "=" + s_emitFieldValue(ctx, field, layout, emitted) + ";\n";
    }

    CompiledFunction function;
    function.glslBody = std::string(pass.structName) + " surf;\n" + body + "return surf;\n";
    return function;
}

CompileResult MaterialGraphCompiler::compile(const MaterialGraph &graph)
{
    CompileResult result;

    const GraphDomainDefinition *domain = GraphDomainRegistry::forId(graph.domain);
    if (domain == nullptr) {
        s_addDiagnostic(result.diagnostics, GraphDiagnosticLevel::ERROR,
                        "graph names the domain " + std::string(Graph_domainName(graph.domain)) + ", which is not registered",
                        INVALID_GRAPH_NODE_ID);
        return result;
    }

    if (graph.nodes.size() > MAX_GRAPH_NODES) {
        s_addDiagnostic(result.diagnostics, GraphDiagnosticLevel::ERROR,
                        "graph has " + std::to_string(graph.nodes.size()) + " nodes, it can have at most " +
                            std::to_string(MAX_GRAPH_NODES),
                        INVALID_GRAPH_NODE_ID);
        return result;
    }

    if (graph.outputNodeId == INVALID_GRAPH_NODE_ID) {
        s_addDiagnostic(result.diagnostics, GraphDiagnosticLevel::ERROR, "graph has no output node", INVALID_GRAPH_NODE_ID);
        return result;
    }
    const GraphNode *sink = graph.findNode(graph.outputNodeId);
    if (sink == nullptr) {
        s_addDiagnostic(result.diagnostics, GraphDiagnosticLevel::ERROR,
                        "graph has no output node with id " + std::to_string(graph.outputNodeId), INVALID_GRAPH_NODE_ID);
        return result;
    }
    const NodeDefinition *sinkDef = MaterialNodeRegistry::getNodeSet().findDefinition(sink->type);
    if (sinkDef == nullptr) {
        s_addDiagnostic(result.diagnostics, GraphDiagnosticLevel::ERROR,
                        "the output node type has no registered definition", sink->id);
        return result;
    }
    if (sink->type != domain->sinkType) {
        s_addDiagnostic(result.diagnostics, GraphDiagnosticLevel::ERROR,
                        "graph output node is a " + std::string(MaterialNodeRegistry::getNodeSet().getTypeName(sink->type)) + " but the " +
                            Graph_domainName(domain->id) + " domain sinks into a " +
                            std::string(MaterialNodeRegistry::getNodeSet().getTypeName(domain->sinkType)),
                        sink->id);
        return result;
    }
    result.domain = domain->id;

    const GraphContext ctx{graph, *domain, *sink, *sinkDef, NodeGraphIndex(graph, MaterialNodeRegistry::getNodeSet())};

    std::vector<uint32_t> nodeIds;
    for (const GraphNode &node : graph.nodes) {
        nodeIds.push_back(node.id);
    }
    ctx.index.checkNodes(nodeIds, result.diagnostics);
    s_validateDomainInputs(ctx, result.diagnostics);
    if (result.hasErrors()) return result;

    // The full order from the sink drives dead-node reporting and the slice layout shared by passes
    const std::optional<std::vector<uint32_t>> fullOrder = ctx.index.orderNodesFeeding(std::span(&graph.outputNodeId, 1));
    if (!fullOrder.has_value()) {
        s_addDiagnostic(result.diagnostics, GraphDiagnosticLevel::ERROR, "graph contains a cycle", INVALID_GRAPH_NODE_ID);
        return result;
    }
    s_reportDeadNodes(ctx, *fullOrder, result.diagnostics);
    s_validateLiveTexturePins(ctx, *fullOrder, result.diagnostics);
    s_validateLivePickedTextures(ctx, *fullOrder, result.diagnostics);
    s_validateParameterNames(graph, result.diagnostics);
    ctx.index.checkParameterNodes(*fullOrder, result.diagnostics);
    if (result.hasErrors()) {
        return result;
    }

    SliceLayout layout;
    s_assignResources(ctx, *fullOrder, layout, result);

    for (uint32_t pass = 0; pass < GP_COUNT; ++pass) {
        result.functions[pass] = s_emitPass(ctx, domain->passes[pass], layout);
    }

    result.success = true;
    return result;
}

} // namespace Rapture
