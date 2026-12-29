#include <rapture/messages/MessageLocation.h>

namespace Rapture {

std::string NoLocation::describe(std::string_view name) const
{
    return std::string(name);
}

std::string AssetLocation::describe(std::string_view name) const
{
    return std::string(name);
}

std::string ScriptLocation::describe(std::string_view name) const
{
    return std::string(name) + ":" + std::to_string(line);
}

std::string GraphNodeLocation::describe(std::string_view name) const
{
    return std::string(name) + ", node " + std::to_string(nodeId);
}

std::string MessageLocation::describe() const
{
    return std::visit([this](const auto &type) { return type.describe(name); }, location);
}

} // namespace Rapture
