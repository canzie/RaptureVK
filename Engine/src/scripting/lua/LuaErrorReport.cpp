#include "scripting/lua/LuaErrorReport.h"

#include "scene/instances/scene_components/ScriptComponent.h"
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/messages/MessageLog.h>
#include <rapture/scene/instances/SceneObject.h>

#include <charconv>
#include <utility>

namespace Rapture::scripting {

static constexpr size_t MAX_CALL_FRAMES = 32;

/**
 * @brief Cuts the "Door:12: " Lua puts in front of an error
 * @param text The error, left without the prefix
 * @param sourceName The script the prefix has to name
 * @return The line, or empty if the error does not start with one
 */
static std::optional<uint32_t> s_takeLinePrefix(std::string &text, std::string_view sourceName)
{
    if (!text.starts_with(sourceName) || text.size() <= sourceName.size() || text[sourceName.size()] != ':') {
        return std::nullopt;
    }

    const char *digits = text.data() + sourceName.size() + 1;
    const char *textEnd = text.data() + text.size();
    uint32_t line = 0;
    const auto [digitsEnd, error] = std::from_chars(digits, textEnd, line);
    if (error != std::errc() || !std::string_view(digitsEnd, textEnd).starts_with(": ")) {
        return std::nullopt;
    }

    text.erase(0, static_cast<size_t>(digitsEnd - text.data()) + 2);
    return line;
}

static std::string s_getFunctionName(const lua_Debug &info)
{
    if (info.name != nullptr) {
        return info.name;
    }
    return std::string_view(info.what) == "main" ? "the script itself" : "an unnamed function";
}

LuaScriptIdentity::LuaScriptIdentity(const ScriptComponent &script)
    : script(script.script()), object(script.owner() != nullptr ? script.owner()->id() : INVALID_INSTANCE_ID),
      sourceName(AssetManager::getAssetMetadata(script.script()).getName().substr(0, LUA_IDSIZE - 1))
{
}

MessageLocation LuaScriptIdentity::locationOf(uint32_t line) const
{
    return {.name = sourceName, .location = ScriptLocation{.script = script, .line = line, .object = object}};
}

MessageLocation LuaScriptIdentity::location() const
{
    return {.name = sourceName, .location = AssetLocation{.asset = script}};
}

std::vector<LuaCallFrame> getLuaCallStack(lua_State *lua)
{
    std::vector<LuaCallFrame> frames;
    lua_Debug info{};
    for (int level = 0; frames.size() < MAX_CALL_FRAMES && lua_getstack(lua, level, &info) == 1; level++) {
        lua_getinfo(lua, "Sln", &info);
        if (info.currentline > 0) {
            frames.push_back({.function = s_getFunctionName(info),
                              .sourceName = info.short_src,
                              .line = static_cast<uint32_t>(info.currentline)});
        }
    }
    return frames;
}

std::optional<uint32_t> getCurrentLuaLine(lua_State *lua)
{
    lua_Debug info{};
    for (int level = 0; lua_getstack(lua, level, &info) == 1; level++) {
        lua_getinfo(lua, "l", &info);
        if (info.currentline > 0) {
            return static_cast<uint32_t>(info.currentline);
        }
    }
    return std::nullopt;
}

void reportScriptError(const LuaScriptIdentity &identity, std::string text, const std::vector<LuaCallFrame> &callStack)
{
    std::vector<MessageStackFrame> frames;
    frames.reserve(callStack.size());
    for (const LuaCallFrame &frame : callStack) {
        MessageLocation location;
        if (frame.sourceName == identity.sourceName) {
            location = identity.locationOf(frame.line);
        }
        frames.push_back({.function = frame.function, .location = location});
    }

    MessageLocation location = identity.location();
    if (std::optional<uint32_t> line = s_takeLinePrefix(text, identity.sourceName)) {
        location = identity.locationOf(*line);
    } else if (!frames.empty()) {
        location = frames.front().location;
    }

    MessageLog::error(std::move(text), std::move(location), std::move(frames));
}

} // namespace Rapture::scripting
