#ifndef RAPTURE__LUATIMELIMIT_H
#define RAPTURE__LUATIMELIMIT_H

#include <sol/sol.hpp>

#include <chrono>

namespace Rapture::scripting {

/**
 * @brief Raises an error in scripts that keep the engine waiting for too long, once it is enabled
 */
class LuaTimeLimit {
  public:
    using Seconds = std::chrono::duration<double>;

    /**
     * @brief Applies the limit to everything a state runs from now on
     * @param lua The state, which must have its LuaStateContext installed
     * @param limit How long one call from the engine may take, including the scripts it sets off
     */
    void enable(lua_State *lua, Seconds limit);

    /**
     * @brief Starts counting again, as the engine calls into Lua
     */
    void restart();

    /**
     * @brief Whether the limit was hit since the last restart
     */
    bool isExceeded() const { return m_isExceeded; }

  private:
    static void onInstructionsRun(lua_State *lua, lua_Debug *info);

  private:
    Seconds m_limit{0.0};
    std::chrono::steady_clock::time_point m_start;
    bool m_isExceeded = false;
};

} // namespace Rapture::scripting

#endif // RAPTURE__LUATIMELIMIT_H
