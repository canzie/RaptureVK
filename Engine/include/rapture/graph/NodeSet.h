#ifndef RAPTURE__NODE_SET_H
#define RAPTURE__NODE_SET_H

#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <rapture/graph/PinTypes.h>

namespace Rapture {

/**
 * @brief Identifies a node type within one node set
 */
using NodeTypeId = uint32_t;

/**
 * @brief The id every node set keeps free to mean no type
 */
constexpr NodeTypeId INVALID_NODE_TYPE = 0;

/**
 * @brief What a node type is called, how it is grouped and which pins it has
 */
struct NodeDefinition {
    NodeTypeId type;
    std::string typeName = {}; // what saved graphs call the type, unique in the set and never changed
    std::string name;
    uint32_t category; // one of the node set's categories
    std::string description;
    std::vector<PinDef> inputs = {};
    std::vector<PinDef> outputs = {};
    std::vector<PinDef> settings = {}; // values authored on the node that nothing can be wired into
    std::string variantLabel = {}; // what tells this node apart from its other variants
    std::vector<NodeTypeId> variants =
        {};                 // the node types doing this operation on other value types, itself included, empty when there are none
    bool parameter = false; // a named value an instance overrides
    bool constant = false;  // a value authored on the node, its input takes no connection
};

/**
 * @brief The node types one kind of graph is built from
 */
class NodeSet {
  public:
    /**
     * @brief Creates a set without nodes
     * @param categoryNames The name of every category its nodes are grouped in, in the order they are listed
     */
    explicit NodeSet(std::vector<const char *> categoryNames);

    /**
     * @brief Add or replace a node definition
     * @param definition The definition, keyed by its type
     */
    void registerNode(NodeDefinition definition);

    /**
     * @brief Look up a node definition by its type
     * @param type The node type
     * @return The definition, or nullptr if the set has no such type
     */
    const NodeDefinition *findDefinition(NodeTypeId type) const;

    /**
     * @brief Look up a node definition by the name saved graphs call its type
     * @param typeName The type name
     * @return The definition, or nullptr if the set has no such type
     */
    const NodeDefinition *findDefinitionByTypeName(std::string_view typeName) const;

    /**
     * @brief The name saved graphs call a node type
     * @param type The node type
     * @return The type name, or an empty view if the set has no such type
     */
    std::string_view getTypeName(NodeTypeId type) const;

    /**
     * @brief Every node definition of the set
     * @return The definitions, in the order they were registered
     */
    const std::deque<NodeDefinition> &getDefinitions() const { return m_definitions; }

    /**
     * @brief The categories the set groups its nodes in
     * @return The name of every category, indexed by a definition's category
     */
    const std::vector<const char *> &getCategoryNames() const { return m_categoryNames; }

  private:
    std::vector<const char *> m_categoryNames;
    std::deque<NodeDefinition> m_definitions;
    std::unordered_map<NodeTypeId, size_t> m_definitionIndices;
};

} // namespace Rapture

#endif // RAPTURE__NODE_SET_H
