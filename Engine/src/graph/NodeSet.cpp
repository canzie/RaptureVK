#include <rapture/graph/NodeSet.h>

#include <unordered_set>
#include <utility>

#include <rapture/core/utils/rp_assert.h>

namespace Rapture {

/**
 * @brief Assert a node definition uses no duplicate pin names
 *
 * A pin is addressed by its name, so names must be unique within a direction.
 */
static void s_validateDefinition(const NodeDefinition &def)
{
    auto checkPins = [&](const std::vector<PinDef> &pins, const char *direction) {
        std::unordered_set<std::string> names;
        for (const auto &pin : pins) {
            [[maybe_unused]] bool unique = names.insert(pin.name).second;
            RP_ASSERT(unique, "node '{}' has a duplicate {} pin name '{}'", def.name, direction, pin.name);
        }
    };
    checkPins(def.inputs, "input");
    checkPins(def.outputs, "output");
}

NodeSet::NodeSet(std::vector<std::string> categoryNames) : m_categoryNames(std::move(categoryNames)) {}

void NodeSet::registerNode(NodeDefinition definition)
{
    RP_ASSERT(definition.type != INVALID_NODE_TYPE, "node '{}' has no type", definition.name);
    RP_ASSERT(definition.category < m_categoryNames.size(), "node '{}' is in a category its node set does not have",
              definition.name);
    s_validateDefinition(definition);

    auto [it, added] = m_definitionIndices.try_emplace(definition.type, m_definitions.size());
    if (added) {
        m_definitions.push_back(std::move(definition));
    } else {
        m_definitions[it->second] = std::move(definition);
    }
}

const NodeDefinition *NodeSet::findDefinition(NodeTypeId type) const
{
    auto it = m_definitionIndices.find(type);
    return it == m_definitionIndices.end() ? nullptr : &m_definitions[it->second];
}

} // namespace Rapture
