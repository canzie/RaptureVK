#include "scripting/lua/LuaScriptRunManager.h"

#include "scripting/lua/LuaStateContext.h"

#include <rapture/core/utils/rp_assert.h>

#include <algorithm>
#include <string>

namespace Rapture::scripting {

static constexpr size_t MAX_IDLE_COROUTINES = 64;

std::shared_ptr<EventConnection> LuaEventConnectionStore::keep(EventConnection connection)
{
    if (m_connections.size() >= m_nextPrune) {
        dropDisconnected();
        m_nextPrune = m_connections.size() * 2 + 64;
    }

    auto held = std::make_shared<EventConnection>(std::move(connection));
    m_connections.push_back(held);
    return held;
}

void LuaEventConnectionStore::disconnectAll()
{
    for (const std::shared_ptr<EventConnection> &connection : m_connections) {
        connection->disconnect();
    }
    m_connections.clear();
}

void LuaEventConnectionStore::dropDisconnected()
{
    std::erase_if(m_connections, [](const std::shared_ptr<EventConnection> &connection) { return !connection->connected(); });
}

LuaScriptRun &LuaScriptRunManager::beginRun(const ScriptComponent &script, LuaScriptIdentity identity, sol::environment environment)
{
    RP_ASSERT(!hasRun(script), "a script has one run at a time");

    std::unique_ptr<LuaScriptRun> &run = m_runs[&script];
    run = std::make_unique<LuaScriptRun>(std::move(identity), std::move(environment));
    return *run;
}

void LuaScriptRunManager::endRun(const ScriptComponent &script)
{
    endRun(m_runs.find(&script));
}

void LuaScriptRunManager::endRun(const LuaScriptRun &run)
{
    endRun(std::ranges::find_if(m_runs, [&run](const auto &entry) { return entry.second.get() == &run; }));
}

void LuaScriptRunManager::endRun(RunMap::iterator found)
{
    if (found == m_runs.end()) {
        return;
    }

    std::unique_ptr<LuaScriptRun> run = std::move(found->second);
    m_runs.erase(found);
    run->connections.disconnectAll();
    m_waitQueue.removeRun(*run);
    run->hasEnded = true;

    if (m_currentRun != nullptr) {
        m_endedRuns.push_back(std::move(run));
    }
}

LuaScriptRun *LuaScriptRunManager::enterRun(LuaScriptRun &run)
{
    LuaScriptRun *caller = m_currentRun;
    if (caller == nullptr) {
        m_timeLimit.restart();
    }
    m_currentRun = &run;
    return caller;
}

void LuaScriptRunManager::leaveRun(LuaScriptRun *caller)
{
    m_currentRun = caller;
    if (m_currentRun == nullptr) {
        m_endedRuns.clear();
    }
}

sol::thread LuaScriptRunManager::takeCoroutine(lua_State *lua)
{
    if (m_idleCoroutines.empty()) {
        return sol::thread::create(lua);
    }

    sol::thread coroutine = std::move(m_idleCoroutines.back());
    m_idleCoroutines.pop_back();
    return coroutine;
}

sol::thread LuaScriptRunManager::takeCoroutineFor(lua_State *lua, int functionIndex)
{
    sol::thread coroutine = takeCoroutine(sol::main_thread(lua, lua));
    lua_pushvalue(lua, functionIndex);
    lua_xmove(lua, coroutine.thread_state(), 1);
    return coroutine;
}

void LuaScriptRunManager::callBody(LuaScriptRun &run, const sol::main_protected_function &body)
{
    sol::thread coroutine = takeCoroutine(body.lua_state());
    body.push(coroutine.thread_state());
    run.bodyCoroutine = coroutine.thread_state();
    resume(run, std::move(coroutine), 0);
}

void LuaScriptRunManager::spawn(lua_State *lua, int index)
{
    RP_ASSERT(m_currentRun != nullptr, "Lua is only ever running on behalf of a script");
    resume(*m_currentRun, takeCoroutineFor(lua, index), 0);
}

void LuaScriptRunManager::delay(lua_State *lua, int index, double seconds)
{
    RP_ASSERT(m_currentRun != nullptr, "Lua is only ever running on behalf of a script");
    if (!m_currentRun->hasEnded) {
        m_waitQueue.add(takeCoroutineFor(lua, index), *m_currentRun, seconds);
    }
}

void LuaScriptRunManager::advancePlayTime(double dt)
{
    m_waitQueue.advance(dt);
    while (std::optional<LuaWaitingFunction> waiting = m_waitQueue.takeNextDue()) {
        lua_State *state = waiting->coroutine.thread_state();
        const bool hasStarted = lua_status(state) == LUA_YIELD;
        if (hasStarted) {
            lua_pushnumber(state, m_waitQueue.playTime() - waiting->startTime);
        }
        resume(*waiting->run, std::move(waiting->coroutine), hasStarted ? 1 : 0);
    }
}

static int s_pushErrorAsText(lua_State *lua)
{
    luaL_tolstring(lua, 1, nullptr);
    return 1;
}

/**
 * @brief Takes the error a coroutine stopped with, which may be any value
 */
static std::string s_takeErrorText(lua_State *main, lua_State *coroutine)
{
    // turning a value into text can itself raise an error
    lua_pushcfunction(main, &s_pushErrorAsText);
    lua_xmove(coroutine, main, 1);
    std::string text = "an error that cannot be shown as text";
    if (lua_pcall(main, 1, 1, 0) == LUA_OK) {
        size_t length = 0;
        const char *characters = lua_tolstring(main, -1, &length);
        text.assign(characters, length);
    }
    lua_pop(main, 1);
    return text;
}

void LuaScriptRunManager::resume(LuaScriptRun &run, sol::thread coroutine, int argCount)
{
    if (m_currentRun != nullptr && m_timeLimit.isExceeded()) {
        return;
    }

    lua_State *state = coroutine.thread_state();
    LuaScriptRun *caller = enterRun(run);
    lua_State *callerCoroutine = std::exchange(m_currentCoroutine, state);

    int resultCount = 0;
    const int status = lua_resume(state, callerCoroutine, argCount, &resultCount);
    const std::optional<double> requestedWait = std::exchange(m_requestedWait, std::nullopt);

    if (status == LUA_YIELD && requestedWait.has_value()) {
        if (!run.hasEnded) {
            m_waitQueue.add(std::move(coroutine), run, *requestedWait);
        }
    } else if (status == LUA_YIELD) {
        onCoroutineFailed(run, state, "coroutine.yield can only be used inside coroutine.create or coroutine.wrap");
    } else if (status == LUA_OK) {
        lua_settop(state, 0);
        if (run.bodyCoroutine == state) {
            run.bodyCoroutine = nullptr;
        }
        if (m_idleCoroutines.size() < MAX_IDLE_COROUTINES) {
            m_idleCoroutines.push_back(std::move(coroutine));
        }
    } else {
        onCoroutineFailed(run, state, s_takeErrorText(coroutine.lua_state(), state));
    }

    m_currentCoroutine = callerCoroutine;
    leaveRun(caller);
}

void LuaScriptRunManager::onCoroutineFailed(LuaScriptRun &run, lua_State *coroutine, std::string error)
{
    reportScriptError(run.identity, LuaStateContext::of(coroutine).modules(), std::move(error), getLuaCallStack(coroutine));
    lua_closethread(coroutine, nullptr);

    if (run.bodyCoroutine == coroutine || m_timeLimit.isExceeded()) {
        endRun(run);
    }
}

} // namespace Rapture::scripting
