#include "scripting/lua/bindings/LuaBindings.h"

#include "scripting/lua/LuaStateContext.h"

#include <string>
#include <string_view>

namespace Rapture::scripting {

static bool s_isBodyRunning(lua_State *lua, const LuaModule &module)
{
    lua_Debug info{};
    for (int level = 0; lua_getstack(lua, level, &info) == 1; level++) {
        lua_getinfo(lua, "S", &info);
        if (std::string_view(info.what) == "main" && module.sourceName == info.short_src) {
            return true;
        }
    }
    return false;
}

/**
 * @brief Pushes the body of a module with globals of its own, or the error if it does not compile
 */
static bool s_pushBody(lua_State *lua, const LuaModule &module)
{
    const std::string_view source = module.script->source();
    const std::string chunkName = "=" + module.sourceName;
    if (luaL_loadbufferx(lua, source.data(), source.size(), chunkName.c_str(), "t") != LUA_OK) {
        return false;
    }

    lua_newtable(lua);
    lua_newtable(lua);
    lua_pushglobaltable(lua);
    lua_setfield(lua, -2, "__index");
    lua_setmetatable(lua, -2);
    lua_setupvalue(lua, -2, 1);
    return true;
}

/**
 * @brief Raises Lua errors, which skip destructors, so nothing in here may own anything
 */
static int s_require(lua_State *lua)
{
    const char *name = luaL_checkstring(lua, 1);
    LuaModule *module = LuaStateContext::of(lua).modules().find(name);
    if (module == nullptr) {
        return luaL_error(lua, "there is no script '%s' in the content folder", name);
    }
    if (module->value.has_value()) {
        module->value->push(lua);
        return 1;
    }
    if (module->hasStarted && s_isBodyRunning(lua, *module)) {
        lua_Debug caller{};
        lua_getstack(lua, 1, &caller);
        lua_getinfo(lua, "S", &caller);
        return luaL_error(lua, "'%s' and '%s' both need the other one to load first", module->sourceName.c_str(), caller.short_src);
    }
    if (module->hasStarted) {
        return luaL_error(lua, "'%s' did not load", name);
    }

    module->hasStarted = true;
    if (!s_pushBody(lua, *module)) {
        return lua_error(lua);
    }
    lua_call(lua, 0, 1);
    if (lua_isnil(lua, -1)) {
        return luaL_error(lua, "'%s' has to return something to be used with require", name);
    }

    module->value.emplace(lua, -1);
    return 1;
}

void registerRequireBinding(sol::state_view lua)
{
    lua_register(lua.lua_state(), "require", &s_require);
}

} // namespace Rapture::scripting
