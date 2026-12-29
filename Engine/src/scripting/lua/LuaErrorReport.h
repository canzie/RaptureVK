#ifndef RAPTURE__LUAERRORREPORT_H
#define RAPTURE__LUAERRORREPORT_H

#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/messages/MessageLocation.h>

#include <sol/sol.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Rapture {
class ScriptComponent;
}

namespace Rapture::scripting {

class LuaModuleManager;

/**
 * @brief Which script something came from, and the object that was running it
 */
struct LuaScriptIdentity {
    explicit LuaScriptIdentity(const ScriptComponent &script);

    /**
     * @brief A line of the script, run by its object
     */
    MessageLocation locationOf(uint32_t line) const;

    /**
     * @brief The script as a whole
     */
    MessageLocation location() const;

    AssetHandle script = INVALID_ASSET_HANDLE;
    UUID object = 0;
    /// What Lua calls the script in its own messages
    std::string sourceName;
};

/**
 * @brief One Lua function that was running
 */
struct LuaCallFrame {
    std::string function;
    std::string sourceName;
    uint32_t line = 0;
};

/**
 * @brief The Lua functions running in a state right now
 * @param lua The state
 * @return The functions, innermost first, only the innermost of a very deep stack
 */
std::vector<LuaCallFrame> getLuaCallStack(lua_State *lua);

/**
 * @brief The Lua function a state is in right now
 * @param lua The state
 * @return The innermost function, or empty if no Lua function is running
 */
std::optional<LuaCallFrame> getCurrentLuaFrame(lua_State *lua);

/**
 * @brief Finds the line of a script or of a module it uses
 * @param identity The script being run
 * @param modules The modules of its state
 * @param sourceName What Lua calls the one holding the line
 * @param line The line
 * @return The location, empty if nothing goes by that name
 */
MessageLocation locateLuaLine(const LuaScriptIdentity &identity, const LuaModuleManager &modules, std::string_view sourceName,
                              uint32_t line);

/**
 * @brief Cuts the "Door:12: " Lua puts in front of an error
 * @param text The error, left without the prefix
 * @param sourceName The script the prefix has to name
 * @return The line, or empty if the error does not start with one
 */
std::optional<uint32_t> takeLuaLinePrefix(std::string &text, std::string_view sourceName);

/**
 * @brief Adds a script's error to the message log
 * @param identity The script
 * @param modules The modules of its state
 * @param text The error as Lua words it
 * @param callStack The functions that were running, innermost first, empty for a script that does not compile
 */
void reportScriptError(const LuaScriptIdentity &identity, const LuaModuleManager &modules, std::string text,
                       const std::vector<LuaCallFrame> &callStack);

} // namespace Rapture::scripting

#endif // RAPTURE__LUAERRORREPORT_H
