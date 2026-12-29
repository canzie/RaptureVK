#ifndef RAPTURE__MESSAGE_LOCATION_H
#define RAPTURE__MESSAGE_LOCATION_H

#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/core/utils/UUID.h>

#include <cstdint>
#include <string>
#include <variant>

namespace Rapture {

/**
 * @brief An asset as a whole
 */
struct AssetLocation {
    AssetHandle asset = INVALID_ASSET_HANDLE;

    bool operator==(const AssetLocation &) const = default;
};

/**
 * @brief A line of a script, and the scene object that was running it
 */
struct ScriptLocation {
    AssetHandle script = INVALID_ASSET_HANDLE;
    uint32_t line = 0;
    UUID object = 0;

    bool operator==(const ScriptLocation &) const = default;
};

/**
 * @brief A node of the graph an asset holds
 */
struct GraphNodeLocation {
    AssetHandle asset = INVALID_ASSET_HANDLE;
    uint32_t nodeId = 0;

    bool operator==(const GraphNodeLocation &) const = default;
};

/**
 * @brief The place in the user's project a message is about
 */
struct MessageLocation {
    /// What the asset or file was called when the message was added
    std::string name;
    /// std::monostate when there is nothing in the project to go to
    std::variant<std::monostate, AssetLocation, ScriptLocation, GraphNodeLocation> location = {};

    bool operator==(const MessageLocation &) const = default;
};

} // namespace Rapture

#endif // RAPTURE__MESSAGE_LOCATION_H
