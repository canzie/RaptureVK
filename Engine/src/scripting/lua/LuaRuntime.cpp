#include "scripting/lua/LuaRuntime.h"

#include <rapture/scene/instances/ScriptComponent.h>
#include "scripting/lua/LuaErrorReport.h"
#include "scripting/lua/LuaHandle.h"
#include "scripting/lua/LuaStateContext.h"
#include "scripting/lua/bindings/LuaBindings.h"
#include <rapture/messages/MessageLog.h>

#include <sol/sol.hpp>

namespace Rapture::scripting {

/**
 * @brief Joins what a script passed into one line, each value written as Lua's tostring writes it
 */
static std::string s_concatenate(const sol::variadic_args &args)
{
    std::string line;
    for (const sol::stack_proxy &argument : args) {
        if (!line.empty()) {
            line += ' ';
        }

        size_t length = 0;
        const char *text = luaL_tolstring(args.lua_state(), argument.stack_index(), &length);
        line.append(text, length);
        lua_pop(args.lua_state(), 1);
    }

    return line;
}

/**
 * @brief Runs where an error is raised, while the functions leading to it are still on the stack
 */
static int s_onLuaError(lua_State *lua)
{
    luaL_tolstring(lua, 1, nullptr);
    LuaStateContext::of(lua).runs().setErrorCallStack(getLuaCallStack(lua));
    return 1;
}

struct LuaRuntime::Impl {
    explicit Impl(Scene &scene) : context(lua, scene) {}

    sol::state lua;
    LuaStateContext context;
};

LuaRuntime::LuaRuntime(Scene &scene, std::optional<std::chrono::duration<double>> timeLimit) : m_impl(std::make_unique<Impl>(scene))
{
    sol::state &lua = m_impl->lua;

    lua.open_libraries(sol::lib::base, sol::lib::coroutine, sol::lib::math, sol::lib::string, sol::lib::table, sol::lib::utf8);

    if (timeLimit.has_value()) {
        m_impl->context.runs().timeLimit().enable(lua, *timeLimit);
    }
    sol::main_protected_function::set_default_handler(sol::object(lua, sol::in_place, &s_onLuaError));

    lua["load"] = sol::lua_nil;
    lua["loadfile"] = sol::lua_nil;
    lua["dofile"] = sol::lua_nil;

    lua["log"] = [](sol::this_state state, sol::variadic_args args) {
        MessageLog::info(s_concatenate(args), LuaStateContext::of(state.L).currentLocation(state));
    };
    lua["warn"] = [](sol::this_state state, sol::variadic_args args) {
        MessageLog::warning(s_concatenate(args), LuaStateContext::of(state.L).currentLocation(state));
    };

    registerMathBindings(lua);
    registerEventSignalBindings(lua);
    registerInstanceBindings(lua);
    registerNode3DBindings(lua);
    registerShape3DBindings(lua);
    registerLight3DBindings(lua);
    registerControllerBindings(lua);
    registerSceneComponentBindings(lua);
}

LuaRuntime::~LuaRuntime() = default;

lua_State *LuaRuntime::state() const
{
    return m_impl->lua.lua_state();
}

void LuaRuntime::runScript(ScriptComponent &component)
{
    LuaScriptRunManager &runs = m_impl->context.runs();
    std::string_view source = component.source();
    if (source.empty() || runs.hasRun(component)) {
        return;
    }

    sol::state &lua = m_impl->lua;

    sol::environment environment(lua, sol::create, lua.globals());
    environment["script"] = LuaHandleBase::push(lua, &component);

    LuaScriptIdentity identity(component);
    sol::load_result body = lua.load(source, "=" + identity.sourceName, sol::load_mode::text);
    if (!body.valid()) {
        sol::error failure = body;
        reportScriptError(identity, failure.what(), {});
        return;
    }

    sol::main_protected_function function = body.get<sol::main_protected_function>();
    sol::set_environment(environment, function);

    LuaScriptRun &run = runs.beginRun(component, std::move(identity), std::move(environment));
    if (!runs.call(run, function)) {
        runs.endRun(component);
    }
}

void LuaRuntime::endScript(const ScriptComponent &component)
{
    m_impl->context.runs().endRun(component);
}

bool LuaRuntime::isRunningScript() const
{
    return m_impl->context.runs().currentRun() != nullptr;
}

} // namespace Rapture::scripting
