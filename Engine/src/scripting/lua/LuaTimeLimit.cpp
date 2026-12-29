#include "scripting/lua/LuaTimeLimit.h"

#include "scripting/lua/LuaStateContext.h"

namespace Rapture::scripting {

static constexpr int INSTRUCTIONS_BETWEEN_CHECKS = 10000;

void LuaTimeLimit::enable(lua_State *lua, Seconds limit)
{
    m_limit = limit;
    lua_sethook(lua, &onInstructionsRun, LUA_MASKCOUNT, INSTRUCTIONS_BETWEEN_CHECKS);
}

void LuaTimeLimit::restart()
{
    m_start = std::chrono::steady_clock::now();
    m_isExceeded = false;
}

void LuaTimeLimit::onInstructionsRun(lua_State *lua, lua_Debug *info)
{
    (void)info;

    LuaTimeLimit &timeLimit = LuaStateContext::of(lua).runs().timeLimit();
    if (std::chrono::steady_clock::now() - timeLimit.m_start > timeLimit.m_limit) {
        timeLimit.m_isExceeded = true;
    }

    if (!timeLimit.m_isExceeded) {
        if (lua_gethookcount(lua) != INSTRUCTIONS_BETWEEN_CHECKS) {
            lua_sethook(lua, &onInstructionsRun, LUA_MASKCOUNT, INSTRUCTIONS_BETWEEN_CHECKS);
        }
        return;
    }

    // a pcall can catch the error, so it is raised again at the very next instruction until the script is left
    lua_sethook(lua, &onInstructionsRun, LUA_MASKCOUNT, 1);

    luaL_where(lua, 0);
    lua_pushfstring(lua, "ran for more than %f seconds without returning, so it is stopped until the next play", timeLimit.m_limit.count());
    lua_concat(lua, 2);
    lua_error(lua);
}

} // namespace Rapture::scripting
