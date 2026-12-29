#include "scripting/lua/LuaEventSignal.h"

#include "scripting/lua/LuaStateContext.h"
#include <rapture/core/utils/rp_assert.h>

namespace Rapture::scripting {

void LuaEventConnection::disconnect()
{
    if (m_connection != nullptr) {
        m_connection->disconnect();
    }
}

bool LuaEventConnection::connected() const
{
    return m_connection != nullptr && m_connection->connected();
}

LuaEventConnection LuaEventSignal::connect(const sol::main_protected_function &callback, sol::this_state state)
{
    return subscribe(callback, state, false);
}

LuaEventConnection LuaEventSignal::once(const sol::main_protected_function &callback, sol::this_state state)
{
    return subscribe(callback, state, true);
}

LuaEventConnection LuaEventSignal::subscribe(const sol::main_protected_function &callback, sol::this_state state, bool once)
{
    if (m_owner.get() == nullptr || m_connect == nullptr) {
        luaL_error(state, "the object this signal belongs to has been destroyed");
    }

    if (!callback.valid()) {
        luaL_error(state, "expected a function to connect");
    }

    LuaScriptRunManager &runs = LuaStateContext::of(sol::state_view(state)).runs();
    LuaScriptRun *run = runs.currentRun();
    RP_ASSERT(run != nullptr, "Lua is only ever running on behalf of a script");

    return LuaEventConnection(run->connections.keep(m_connect(runs, *run, callback, once)));
}

} // namespace Rapture::scripting
