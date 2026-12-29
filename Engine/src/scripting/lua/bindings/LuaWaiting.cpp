#include "scripting/lua/bindings/LuaBindings.h"

#include "scripting/lua/LuaStateContext.h"

namespace Rapture::scripting {

static int s_wait(lua_State *lua)
{
    const double seconds = luaL_optnumber(lua, 1, 0.0);
    LuaScriptRunManager &runs = LuaStateContext::of(lua).runs();
    if (runs.currentCoroutine() != lua) {
        return luaL_error(lua, "wait cannot be used inside coroutine.create or coroutine.wrap, use spawn instead");
    }
    if (lua_isyieldable(lua) == 0) {
        return luaL_error(lua, "wait cannot be used while a script loads through require, or in a function given to table.sort, string.gsub and the like");
    }

    runs.requestWait(seconds);
    return lua_yield(lua, 0);
}

static int s_spawn(lua_State *lua)
{
    luaL_checktype(lua, 1, LUA_TFUNCTION);
    LuaStateContext::of(lua).runs().spawn(lua, 1);
    return 0;
}

static int s_delay(lua_State *lua)
{
    const double seconds = luaL_checknumber(lua, 1);
    luaL_checktype(lua, 2, LUA_TFUNCTION);
    LuaStateContext::of(lua).runs().delay(lua, 2, seconds);
    return 0;
}

void registerWaitBindings(sol::state_view lua)
{
    lua_register(lua.lua_state(), "wait", &s_wait);
    lua_register(lua.lua_state(), "spawn", &s_spawn);
    lua_register(lua.lua_state(), "delay", &s_delay);
}

} // namespace Rapture::scripting
