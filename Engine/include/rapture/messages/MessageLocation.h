#ifndef RAPTURE__MESSAGE_LOCATION_H
#define RAPTURE__MESSAGE_LOCATION_H

#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/core/utils/UUID.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

namespace Rapture {

/**
 * @brief Nothing in the project to go to
 */
struct NoLocation {
    /**
     * @brief This location as text
     * @param name What the file or asset is called
     * @return The name
     */
    std::string describe(std::string_view name) const;

    bool operator==(const NoLocation &) const = default;
};

/**
 * @brief An asset as a whole
 */
struct AssetLocation {
    AssetHandle asset = INVALID_ASSET_HANDLE;

    /**
     * @brief This location as text
     * @param name What the asset is called
     * @return The name
     */
    std::string describe(std::string_view name) const;

    bool operator==(const AssetLocation &) const = default;
};

/**
 * @brief A line of a script, and the scene object that was running it
 */
struct ScriptLocation {
    AssetHandle script = INVALID_ASSET_HANDLE;
    uint32_t line = 0;
    UUID object = 0;

    /**
     * @brief This location as text
     * @param name What the script is called
     * @return The name and the line, such as "Door.lua:18"
     */
    std::string describe(std::string_view name) const;

    bool operator==(const ScriptLocation &) const = default;
};

/**
 * @brief A node of the graph an asset holds
 */
struct GraphNodeLocation {
    AssetHandle asset = INVALID_ASSET_HANDLE;
    uint32_t nodeId = 0;

    /**
     * @brief This location as text
     * @param name What the asset is called
     * @return The name and the node, such as "Brick, node 4"
     */
    std::string describe(std::string_view name) const;

    bool operator==(const GraphNodeLocation &) const = default;
};

/**
 * @brief The place in the user's project a message is about
 */
struct MessageLocation {
    /// What the asset or file was called when the message was added
    std::string name;
    std::variant<NoLocation, AssetLocation, ScriptLocation, GraphNodeLocation> location = {};

    /**
     * @brief The location as text
     * @return The name and the place in it, such as "Door.lua:18"
     */
    std::string describe() const;

    bool operator==(const MessageLocation &) const = default;
};

} // namespace Rapture

#endif // RAPTURE__MESSAGE_LOCATION_H
