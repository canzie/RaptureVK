#include "scripting/lua/LuaRuntime.h"

#include "scene/instances/scene_components/ScriptComponent.h"
#include "scripting/lua/LuaHandle.h"
#include "scripting/lua/LuaStateContext.h"
#include "scripting/lua/bindings/LuaBindings.h"
#include <rapture/core/utils/Log.h>
#include <rapture/scene/instances/SceneObject.h>

#include <sol/sol.hpp>

namespace Rapture::scripting {

static std::string s_concatenate(const sol::variadic_args &args)
{
    std::string line;
    for (auto argument : args) {
        if (!line.empty()) {
            line += ' ';
        }
        line += argument.as<std::string>();
    }

    return line;
}

struct LuaRuntime::Impl {
    explicit Impl(Scene &scene) : context(lua, scene) {}

    sol::state lua;
    LuaStateContext context;
};

LuaRuntime::LuaRuntime(Scene &scene) : m_impl(std::make_unique<Impl>(scene))
{
    sol::state &lua = m_impl->lua;

    lua.open_libraries(sol::lib::base, sol::lib::coroutine, sol::lib::math, sol::lib::string, sol::lib::table, sol::lib::utf8);

    lua["load"] = sol::lua_nil;
    lua["loadfile"] = sol::lua_nil;
    lua["dofile"] = sol::lua_nil;

    lua["log"] = [](sol::variadic_args args) { RP_CORE_INFO("{}", s_concatenate(args)); };
    lua["warn"] = [](sol::variadic_args args) { RP_CORE_WARN("{}", s_concatenate(args)); };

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

    SceneObject *owner = component.owner();
    std::string chunkName = "@" + std::string(owner != nullptr ? owner->name() : component.name());

    sol::load_result body = lua.load(source, chunkName, sol::load_mode::text);
    if (!body.valid()) {
        sol::error failure = body;
        RP_CORE_ERROR("{}", failure.what());
        return;
    }

    sol::main_protected_function function = body.get<sol::main_protected_function>();
    sol::set_environment(environment, function);

    LuaScriptRun &run = runs.beginRun(component, std::move(environment));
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
