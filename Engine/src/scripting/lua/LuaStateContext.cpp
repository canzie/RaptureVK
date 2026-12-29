#include "scripting/lua/LuaStateContext.h"

#include <rapture/core/utils/TypeInfo.h>
#include <rapture/core/utils/rp_assert.h>
#include <rapture/messages/MessageLog.h>

namespace Rapture::scripting {

static constexpr const char *CONTEXT_REGISTRY_KEY = "rapture.context";

LuaStateContext::LuaStateContext(sol::state_view lua, Scene &scene) : m_scene(scene)
{
    lua.registry()[CONTEXT_REGISTRY_KEY] = sol::light(*this);
}

LuaStateContext &LuaStateContext::of(sol::state_view lua)
{
    sol::optional<sol::light<LuaStateContext>> context =
        lua.registry()[CONTEXT_REGISTRY_KEY].get<sol::optional<sol::light<LuaStateContext>>>();
    RP_ASSERT(context.has_value(), "this state has no context installed");

    return *context->value();
}

MessageLocation LuaStateContext::currentLocation(lua_State *lua) const
{
    const LuaScriptRun *run = m_runs.currentRun();
    if (run == nullptr) {
        return {};
    }

    std::optional<LuaCallFrame> frame = getCurrentLuaFrame(lua);
    if (!frame.has_value()) {
        return run->identity.location();
    }
    return locateLuaLine(run->identity, m_modules, frame->sourceName, frame->line);
}

void LuaStateContext::warnClassHasNoLuaSide(lua_State *lua, const TypeInfo &type)
{
    if (m_warnedTypeIds.insert(type.id).second) {
        MessageLog::warning("scripts cannot use '" + std::string(type.name) + "' yet", currentLocation(lua));
    }
}

} // namespace Rapture::scripting
