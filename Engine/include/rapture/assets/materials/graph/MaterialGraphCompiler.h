#ifndef RAPTURE__MATERIAL_GRAPH_COMPILER_H
#define RAPTURE__MATERIAL_GRAPH_COMPILER_H

#include <array>
#include <cstdint>
#include <optional>
#include <rapture/assets/asset_manager/Asset.h>
#include <string>
#include <unordered_map>
#include <vector>

#include <rapture/assets/materials/GraphInstanceData.h>
#include <rapture/assets/materials/MaterialParameters.h>
#include <rapture/assets/materials/graph/GraphDomain.h>
#include <rapture/assets/materials/graph/MaterialGraph.h>

namespace Rapture {

/**
 * @brief Codegen scheme version, bumped when the emitted GLSL shape changes
 *
 * Stamped into the generated file so stale or incompatible output can be detected.
 */
constexpr uint32_t MATERIAL_GRAPH_COMPILER_VERSION = 7;

/**
 * @brief Severity of a compile diagnostic, ordered least to most severe
 */
enum class MaterialCompilerDiagnosticLevel {
    NONE,    // no severity, an unset default
    INFO,    // informational, e.g. a dead node was eliminated
    WARNING, // suspicious but compilable
    ERROR,   // compilation cannot proceed
};

/**
 * @brief One compile message, optionally tied to the node that caused it
 */
struct MaterialCompilerDiagnostic {
    MaterialCompilerDiagnosticLevel level = MaterialCompilerDiagnosticLevel::NONE;
    std::string message;
    uint32_t nodeId = UINT32_MAX; // UINT32_MAX means graph level, not a specific node
};

using GraphNodeId = uint32_t;
using GraphBufferOffset = uint32_t;
using GraphPinKey = uint64_t;

/**
 * @brief Pack a node id and one of its pin indices into a single key
 * @param nodeId The owning node
 * @param pinIndex The input pin index on that node
 * @return The combined key
 */
inline GraphPinKey Graph_pinKey(GraphNodeId nodeId, uint32_t pinIndex)
{
    return (static_cast<uint64_t>(nodeId) << 32) | pinIndex;
}

/**
 * @brief A value packed into the instance slice: where it sits and its pin type
 */
struct GraphPoolSlot {
    GraphBufferOffset offset = 0;
    PinType type = PinType::FLOAT;
};

/**
 * @brief Where each authored inline pin value lives in the instance slice, for editor writes
 */
struct GraphSlotMapping {
    std::unordered_map<GraphPinKey, GraphPoolSlot> slots;
};

/**
 * @brief A parameter a compiled graph exposes to its instances
 */
struct CompiledParameter {
    ParameterId name;
    PinType type = PinType::FLOAT;
    GraphBufferOffset offset = 0;
    PinValue defaultValue = {};
    bool locked = false;
    std::optional<PinValue> min = std::nullopt;
    std::optional<PinValue> max = std::nullopt;
};

/**
 * @brief A slot of the instance slice that holds a texture, and its default
 */
struct GraphTextureSlot {
    GraphBufferOffset offset = 0;
    AssetHandle texture = INVALID_ASSET_HANDLE;
    uint32_t noiseNodeId = INVALID_GRAPH_NODE_ID; // the noise node whose generated texture goes here, if any
};

/**
 * @brief One compiled pass of a graph: the GLSL body of its function
 */
struct CompiledFunction {
    std::string glslBody;
};

/**
 * @brief Result of compiling one graph: the emitted GLSL passes plus the data they expect
 */
struct CompileResult {
    bool success = false;
    std::vector<MaterialCompilerDiagnostic> diagnostics;

    GraphDomain domain = GD_SURFACE;     // the domain the graph belongs to
    std::array<CompiledFunction, GP_COUNT> functions; // one per pass, sharing the slice layout below
    GraphId graphId = 0;                    // global identifier for the graph among all registered graphs

    GraphInstanceData defaults; // packed default slice
    GraphSlotMapping mapping;                  // inline pin values, by (node, pin)
    std::vector<CompiledParameter> parameters; // parameter nodes, by name
    std::vector<GraphTextureSlot> textureSlots;

    /**
     * @brief Whether any diagnostic is an error
     * @return True if at least one ERROR diagnostic was recorded
     */
    bool hasErrors() const
    {
        for (const auto &diagnostic : diagnostics) {
            if (diagnostic.level == MaterialCompilerDiagnosticLevel::ERROR) return true;
        }
        return false;
    }
};

/**
 * @brief Compiles a MaterialGraph into a straight-line GLSL surface function
 */
class MaterialGraphCompiler {
  public:
    /**
     * @brief Compile a graph to GLSL and its default instance pool
     * @param graph The authored graph to compile
     * @return The compile result; check success, and diagnostics for messages
     */
    CompileResult compile(const MaterialGraph &graph);
};

} // namespace Rapture

#endif // RAPTURE__MATERIAL_GRAPH_COMPILER_H
