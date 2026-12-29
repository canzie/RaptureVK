#include <rapture/graph/NodeSet.h>

#include <algorithm>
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
    checkPins(def.settings, "setting");
}

NodeSet::NodeSet(std::vector<const char *> categoryNames) : m_categoryNames(std::move(categoryNames)) {}

void NodeSet::registerNode(NodeDefinition definition)
{
    RP_ASSERT(definition.type != INVALID_NODE_TYPE, "node '{}' has no type", definition.name);
    RP_ASSERT(definition.category < m_categoryNames.size(), "node '{}' is in a category its node set does not have",
              definition.name);
    RP_ASSERT(!definition.typeName.empty(), "node '{}' has no type name", definition.name);
    [[maybe_unused]] const NodeDefinition *sameName = findDefinitionByTypeName(definition.typeName);
    RP_ASSERT(sameName == nullptr || sameName->type == definition.type, "two node types are called '{}'", definition.typeName);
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

const NodeDefinition *NodeSet::findDefinitionByTypeName(std::string_view typeName) const
{
    auto it = std::find_if(m_definitions.begin(), m_definitions.end(),
                           [typeName](const NodeDefinition &definition) { return definition.typeName == typeName; });
    return it != m_definitions.end() ? &*it : nullptr;
}

std::string_view NodeSet::getTypeName(NodeTypeId type) const
{
    const NodeDefinition *definition = findDefinition(type);
    return definition != nullptr ? std::string_view(definition->typeName) : std::string_view();
}

} // namespace Rapture
