#ifndef RAPTURE__LUASCRIPTRUNMANAGER_H
#define RAPTURE__LUASCRIPTRUNMANAGER_H

#include "scripting/lua/LuaErrorReport.h"
#include "scripting/lua/LuaTimeLimit.h"
#include <rapture/core/events/EventSignal.h>

#include <sol/sol.hpp>

#include <memory>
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
     * @brief Ends a script's run, after which nothing it connected is called again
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
     * @brief Calls a function on behalf of a run, reporting the error if it raises one and ending the run if it hits
     * the time limit
     * @param run The run that whatever the function starts belongs to
     * @param function The function to call
     * @param args What to pass to it
     * @return True if the function returned without an error
     */
    template <typename... Args>
    bool call(LuaScriptRun &run, const sol::main_protected_function &function, Args &&...args)
    {
        if (m_currentRun != nullptr && m_timeLimit.isExceeded()) {
            return false;
        }

        LuaScriptRun *caller = enterRun(run);

        bool succeeded = true;
        {
            sol::protected_function_result result = function(std::forward<Args>(args)...);
            if (!result.valid()) {
                sol::error failure = result;
                reportScriptError(run.identity, failure.what(), std::exchange(m_errorCallStack, {}));
                succeeded = false;
            }
        }
        if (!succeeded && m_timeLimit.isExceeded()) {
            endRun(run);
        }

        leaveRun(caller);
        return succeeded;
    }

    LuaTimeLimit &timeLimit() { return m_timeLimit; }

    /**
     * @brief Remembers the functions an error was raised in, before they are left
     * @param callStack The functions, innermost first
     */
    void setErrorCallStack(std::vector<LuaCallFrame> callStack) { m_errorCallStack = std::move(callStack); }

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

  private:
    RunMap m_runs;

    // a script can end its own run, which has to outlive the call it does that in
    std::vector<std::unique_ptr<LuaScriptRun>> m_endedRuns;
    LuaScriptRun *m_currentRun = nullptr;
    LuaTimeLimit m_timeLimit;
    std::vector<LuaCallFrame> m_errorCallStack;
};

} // namespace Rapture::scripting

#endif // RAPTURE__LUASCRIPTRUNMANAGER_H
