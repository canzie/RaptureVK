#include "scripting/lua/LuaHandle.h"

#include "scripting/lua/LuaStateContext.h"
#include <rapture/core/utils/TypeInfo.h>

namespace Rapture::scripting {

std::vector<LuaHandleBase::Push> LuaHandleBase::s_pushByTypeId;

LuaHandleBase::LuaHandleBase(Instance *object) : m_object(object)
{
    if (object != nullptr) {
        m_alive = object->aliveFlag();
    }
}

Instance *LuaHandleBase::get() const
{
    if (m_alive == nullptr || !*m_alive) {
        return nullptr;
    }

    return m_object;
}

void LuaHandleBase::registerType(const TypeInfo &type, Push push)
{
    if (s_pushByTypeId.size() <= type.id) {
        s_pushByTypeId.resize(type.id + 1, nullptr);
    }

    s_pushByTypeId[type.id] = push;
}

bool LuaHandleBase::hasLuaSide(const TypeInfo &type)
{
    return type.id < s_pushByTypeId.size() && s_pushByTypeId[type.id] != nullptr;
}

sol::object LuaHandleBase::push(sol::state_view lua, Instance *instance)
{
    if (instance == nullptr) {
        return sol::make_object(lua, sol::lua_nil);
    }

    const TypeInfo &type = instance->type();
    if (!hasLuaSide(type)) {
        LuaStateContext::of(lua).warnClassHasNoLuaSide(lua, type);
        return sol::make_object(lua, sol::lua_nil);
    }

    return s_pushByTypeId[type.id](lua, instance);
}

} // namespace Rapture::scripting
