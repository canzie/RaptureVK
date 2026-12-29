#include "scripting/lua/LuaErrorReport.h"

#include "scripting/lua/LuaModuleManager.h"

#include <rapture/scene/instances/ScriptComponent.h>
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/messages/MessageLog.h>
#include <rapture/scene/instances/SceneObject.h>

#include <charconv>
#include <utility>

namespace Rapture::scripting {

static constexpr size_t MAX_CALL_FRAMES = 32;

std::optional<uint32_t> takeLuaLinePrefix(std::string &text, std::string_view sourceName)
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

static LuaCallFrame s_readFrame(lua_State *lua, lua_Debug &info)
{
    lua_getinfo(lua, "Sln", &info);
    return {.function = s_getFunctionName(info),
            .sourceName = info.short_src,
            .line = info.currentline > 0 ? static_cast<uint32_t>(info.currentline) : 0};
}

std::vector<LuaCallFrame> getLuaCallStack(lua_State *lua)
{
    std::vector<LuaCallFrame> frames;
    lua_Debug info{};
    for (int level = 0; frames.size() < MAX_CALL_FRAMES && lua_getstack(lua, level, &info) == 1; level++) {
        LuaCallFrame frame = s_readFrame(lua, info);
        if (frame.line > 0) {
            frames.push_back(std::move(frame));
        }
    }
    return frames;
}

std::optional<LuaCallFrame> getCurrentLuaFrame(lua_State *lua)
{
    lua_Debug info{};
    for (int level = 0; lua_getstack(lua, level, &info) == 1; level++) {
        LuaCallFrame frame = s_readFrame(lua, info);
        if (frame.line > 0) {
            return frame;
        }
    }
    return std::nullopt;
}

MessageLocation locateLuaLine(const LuaScriptIdentity &identity, const LuaModuleManager &modules, std::string_view sourceName,
                              uint32_t line)
{
    if (sourceName == identity.sourceName) {
        return identity.locationOf(line);
    }

    const AssetHandle module = modules.findScriptBySourceName(sourceName);
    if (module == INVALID_ASSET_HANDLE) {
        return {};
    }
    return {.name = std::string(sourceName), .location = ScriptLocation{.script = module, .line = line, .object = identity.object}};
}

/**
 * @brief Cuts the line Lua puts in front of an error, which may be in the script or in one of the modules
 */
static std::optional<MessageLocation> s_takeLocationPrefix(const LuaScriptIdentity &identity, const LuaModuleManager &modules,
                                                           std::string &text)
{
    if (std::optional<uint32_t> line = takeLuaLinePrefix(text, identity.sourceName)) {
        return identity.locationOf(*line);
    }

    const std::string sourceName = text.substr(0, text.find(':'));
    if (modules.findScriptBySourceName(sourceName) == INVALID_ASSET_HANDLE) {
        return std::nullopt;
    }
    if (std::optional<uint32_t> line = takeLuaLinePrefix(text, sourceName)) {
        return locateLuaLine(identity, modules, sourceName, *line);
    }
    return std::nullopt;
}

void reportScriptError(const LuaScriptIdentity &identity, const LuaModuleManager &modules, std::string text,
                       const std::vector<LuaCallFrame> &callStack)
{
    std::vector<MessageStackFrame> frames;
    frames.reserve(callStack.size());
    for (const LuaCallFrame &frame : callStack) {
        frames.push_back(
            {.function = frame.function, .location = locateLuaLine(identity, modules, frame.sourceName, frame.line)});
    }

    MessageLocation location = identity.location();
    if (std::optional<MessageLocation> prefix = s_takeLocationPrefix(identity, modules, text)) {
        location = std::move(*prefix);
    } else if (!frames.empty()) {
        location = frames.front().location;
    }

    MessageLog::error(std::move(text), std::move(location), std::move(frames));
}

} // namespace Rapture::scripting
