#ifndef RAPTURE__LUASCRIPTRUNMANAGER_H
#define RAPTURE__LUASCRIPTRUNMANAGER_H

#include "scripting/lua/LuaErrorReport.h"
#include "scripting/lua/LuaTimeLimit.h"
#include "scripting/lua/LuaWaitQueue.h"
#include <rapture/core/events/EventSignal.h>

#include <sol/sol.hpp>

#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Rapture {
class ScriptComponent;
}

namespace Rapture::scripting {

/**
 * @brief Holds connections until they are disconnected or this is destroyed
 */
class LuaEventConnectionStore {
  public:
    LuaEventConnectionStore() = default;
    ~LuaEventConnectionStore() { disconnectAll(); }

    LuaEventConnectionStore(const LuaEventConnectionStore &) = delete;
    LuaEventConnectionStore &operator=(const LuaEventConnectionStore &) = delete;

    /**
     * @brief Takes ownership of a connection
     * @param connection The connection to hold
     * @return The connection, shared with whatever the script keeps
     */
    std::shared_ptr<EventConnection> keep(EventConnection connection);

    /**
     * @brief Disconnects every connection held, including those a script kept a reference to
     */
    void disconnectAll();

  private:
    void dropDisconnected();

    std::vector<std::shared_ptr<EventConnection>> m_connections;
    size_t m_nextPrune = 64;
};

/**
 * @brief Everything one script has going, which starts with its body and ends all at once
 */
struct LuaScriptRun {
    LuaScriptIdentity identity;
    sol::environment environment;
    LuaEventConnectionStore connections;
    /// The coroutine of the script's body until the body is done
    lua_State *bodyCoroutine = nullptr;
    bool hasEnded = false;
};

/**
 * @brief Owns the runs of a state's scripts and knows which of them is being called into
 */
class LuaScriptRunManager {
  public:
    /**
     * @brief Starts a script's run
     * @param script The script, which must not have a run already
     * @param identity What its errors are reported as
     * @param environment The globals of the script
     * @return The run, valid until it is ended
     */
    LuaScriptRun &beginRun(const ScriptComponent &script, LuaScriptIdentity identity, sol::environment environment);

    /**
     * @brief Ends a script's run, after which nothing it connected or left waiting is called again
     * @param script The script, ignored if it has no run
     */
    void endRun(const ScriptComponent &script);

    bool hasRun(const ScriptComponent &script) const { return m_runs.contains(&script); }

    /**
     * @brief The run being called into
     * @return The innermost run, or nullptr outside of any call
     */
    LuaScriptRun *currentRun() const { return m_currentRun; }

    /**
     * @brief The coroutine being run
     * @return The innermost coroutine this started, or nullptr outside of any call
     */
    lua_State *currentCoroutine() const { return m_currentCoroutine; }

    /**
     * @brief Calls a function on behalf of a run, reporting the error if it raises one and ending the run if it hits
     * the time limit
     * @param run The run that whatever the function starts belongs to
     * @param function The function to call, which may wait
     * @param args What to pass to it
     */
    template <typename... Args>
    void call(LuaScriptRun &run, const sol::main_protected_function &function, Args &&...args)
    {
        sol::thread coroutine = takeCoroutine(function.lua_state());
        lua_State *state = coroutine.thread_state();
        function.push(state);
        const int argCount = sol::stack::multi_push_reference(state, std::forward<Args>(args)...);
        resume(run, std::move(coroutine), argCount);
    }

    /**
     * @brief Calls a script's body, whose run ends if it raises an error
     * @param run The run of the script
     * @param body The body
     */
    void callBody(LuaScriptRun &run, const sol::main_protected_function &body);

    /**
     * @brief Calls a function for the current run, returning once it is done or waits
     * @param lua The state holding the function
     * @param index Where the function is on the stack
     */
    void spawn(lua_State *lua, int index);

    /**
     * @brief Calls a function for the current run later
     * @param lua The state holding the function
     * @param index Where the function is on the stack
     * @param seconds The play time until then
     */
    void delay(lua_State *lua, int index, double seconds);

    /**
     * @brief Makes the yield that follows a wait
     * @param seconds The play time until the current coroutine continues
     */
    void requestWait(double seconds) { m_requestedWait = seconds; }

    /**
     * @brief Moves the play time on and continues what is done waiting
     * @param dt The seconds that passed
     */
    void advancePlayTime(double dt);

    LuaTimeLimit &timeLimit() { return m_timeLimit; }

  private:
    using RunMap = std::unordered_map<const ScriptComponent *, std::unique_ptr<LuaScriptRun>>;

    void endRun(const LuaScriptRun &run);
    void endRun(RunMap::iterator found);

    /**
     * @brief Makes a run the current one
     * @param run The run about to be called into
     * @return The run that was current before
     */
    LuaScriptRun *enterRun(LuaScriptRun &run);

    /**
     * @brief Returns to the run that was current before the matching enterRun
     * @param caller What enterRun returned
     */
    void leaveRun(LuaScriptRun *caller);

    sol::thread takeCoroutine(lua_State *lua);
    sol::thread takeCoroutineFor(lua_State *lua, int functionIndex);

    /**
     * @brief Starts or continues a coroutine and deals with how it stopped
     * @param run The run it belongs to
     * @param coroutine The coroutine
     * @param argCount How many values on its stack are handed to it
     */
    void resume(LuaScriptRun &run, sol::thread coroutine, int argCount);
    void onCoroutineFailed(LuaScriptRun &run, lua_State *coroutine, std::string error);

  private:
    RunMap m_runs;

    // a script can end its own run, which has to outlive the call it does that in
    std::vector<std::unique_ptr<LuaScriptRun>> m_endedRuns;
    LuaScriptRun *m_currentRun = nullptr;
    lua_State *m_currentCoroutine = nullptr;
    LuaTimeLimit m_timeLimit;
    LuaWaitQueue m_waitQueue;
    std::optional<double> m_requestedWait;
    std::vector<sol::thread> m_idleCoroutines;
};

} // namespace Rapture::scripting

#endif // RAPTURE__LUASCRIPTRUNMANAGER_H
