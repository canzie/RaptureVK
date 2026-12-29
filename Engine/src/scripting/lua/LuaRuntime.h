#ifndef RAPTURE__LUARUNTIME_H
#define RAPTURE__LUARUNTIME_H

#include <chrono>
#include <memory>
#include <optional>

struct lua_State;

namespace Rapture {
class Scene;
class ScriptComponent;
} // namespace Rapture

namespace Rapture::scripting {

class LuaRuntime {
  public:
    /**
     * @brief Opens a state whose scripts reach one scene
     * @param scene The scene, which has to outlive this runtime
     * @param timeLimit How long a script may keep the engine waiting before it is stopped, empty for no limit
     */
    LuaRuntime(Scene &scene, std::optional<std::chrono::duration<double>> timeLimit);
    ~LuaRuntime();

    LuaRuntime(const LuaRuntime &) = delete;
    LuaRuntime &operator=(const LuaRuntime &) = delete;

    lua_State *state() const;

    /**
     * @brief Runs a script's body, which is where it connects to what it wants to hear
     * @param component The script to run, ignored if it is already running
     */
    void runScript(ScriptComponent &component);

    /**
     * @brief Ends everything a script has going, after which none of it is called again
     * @param component The script to end, ignored if it is not running
     */
    void endScript(const ScriptComponent &component);

    /**
     * @brief Moves the play time on, which continues the functions that are done waiting
     * @param dt The seconds that passed
     */
    void advancePlayTime(float dt);

    /**
     * @brief Whether a script is being called into right now
     */
    bool isRunningScript() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace Rapture::scripting

#endif // RAPTURE__LUARUNTIME_H
