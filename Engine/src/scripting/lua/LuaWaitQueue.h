#ifndef RAPTURE__LUAWAITQUEUE_H
#define RAPTURE__LUAWAITQUEUE_H

#include <sol/sol.hpp>

#include <cstdint>
#include <optional>
#include <vector>

namespace Rapture::scripting {

struct LuaScriptRun;

/**
 * @brief A paused function and when it continues, in seconds of play time
 */
struct LuaWaitingFunction {
    sol::thread coroutine;
    LuaScriptRun *run = nullptr;
    double startTime = 0.0;
    double wakeTime = 0.0;
    uint64_t order = 0;
};

/**
 * @brief Holds functions until the play time they wait for has passed
 */
class LuaWaitQueue {
  public:
    /**
     * @brief Adds a function
     * @param coroutine The coroutine the function is paused in, or has yet to start in
     * @param run The run it belongs to
     * @param seconds How long it waits, at least until the next time advance is called
     */
    void add(sol::thread coroutine, LuaScriptRun &run, double seconds);

    /**
     * @brief Drops every function of a run
     * @param run The run
     */
    void removeRun(const LuaScriptRun &run);

    /**
     * @brief Moves the play time on
     * @param dt The seconds that passed
     */
    void advance(double dt);

    /**
     * @brief Takes out the next function that is done waiting, leaving those added since the last advance
     * @return The function, or empty if there are none left
     */
    std::optional<LuaWaitingFunction> takeNextDue();

    double playTime() const { return m_playTime; }

  private:
    std::vector<LuaWaitingFunction> m_heap;
    double m_playTime = 0.0;
    uint64_t m_nextOrder = 0;
    uint64_t m_firstOrderSinceAdvance = 0;
};

} // namespace Rapture::scripting

#endif // RAPTURE__LUAWAITQUEUE_H
