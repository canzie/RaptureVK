#ifndef RAPTURE__MATERIAL_NODE_REGISTRY_H
#define RAPTURE__MATERIAL_NODE_REGISTRY_H

#include <string>
#include <vector>

#include <rapture/assets/materials/graph/MaterialGraphTypes.h>
#include <rapture/graph/NodeSet.h>

namespace Rapture {

/**
 * @brief The GLSL a material node type compiles to
 *
 * An expression references an input pin as {pinName}, a domain input as {$inputName} and the texture its settings pick or
 * describe as {texture}.
 */
struct MaterialNodeGlsl {
    std::vector<std::string> outputExpressions = {}; // one per output pin, empty on a parameter node
    std::vector<std::string> suppliedInputs = {};    // the value of each input pin the node supplies itself, by input pin
    std::vector<std::string> requiredInputs = {};    // the domain inputs the expressions reference
};

/**
 * @brief The material node set and the GLSL of each of its nodes
 */
class MaterialNodeRegistry {
  public:
    /**
     * @brief The node types a material graph is built from
     * @return The node set
     */
    static const NodeSet &getNodeSet();

    /**
     * @brief Look up the GLSL of a node type
     * @param type The node type
     * @return The GLSL, or nullptr if the type is unknown
     */
    static const MaterialNodeGlsl *findGlsl(NodeTypeId type);

    /**
     * @brief Add or replace a material node
     * @param definition The node definition, keyed by its type
     * @param outputExpressions The GLSL expression of each output pin, empty for a parameter node
     * @param suppliedInputs The GLSL expression of each input pin the node supplies itself, by input pin
     */
    static void registerNode(NodeDefinition definition, std::vector<std::string> outputExpressions = {},
                             std::vector<std::string> suppliedInputs = {});

    /**
     * @brief Register the built-in node set (idempotent)
     */
    static void registerBuiltins();
};

} // namespace Rapture

#endif // RAPTURE__MATERIAL_NODE_REGISTRY_H
