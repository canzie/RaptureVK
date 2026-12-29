#include "scripting/lua/LuaStateContext.h"

#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/TypeInfo.h>
#include <rapture/core/utils/rp_assert.h>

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

void LuaStateContext::warnClassHasNoLuaSide(const TypeInfo &type)
{
    if (m_warnedTypeIds.insert(type.id).second) {
        RP_CORE_WARN("scripts cannot use '{}' yet, the class has no Lua side", type.name);
    }
}

} // namespace Rapture::scripting
