#ifndef RAPTURE__LUASTATECONTEXT_H
#define RAPTURE__LUASTATECONTEXT_H

#include "scripting/lua/LuaModuleManager.h"
#include "scripting/lua/LuaScriptRunManager.h"

#include <rapture/messages/MessageLocation.h>

#include <sol/sol.hpp>

#include <cstdint>
#include <unordered_set>

namespace Rapture {
class Scene;
struct TypeInfo;
} // namespace Rapture

namespace Rapture::scripting {

/**
 * @brief The engine side of one Lua state, reachable from any function a script calls
 */
class LuaStateContext {
  public:
    /**
     * @brief Installs itself into a state
     * @param lua The state, which must not be run once this is destroyed
     * @param scene The scene the state's scripts reach, which has to outlive this
     */
    LuaStateContext(sol::state_view lua, Scene &scene);

    LuaStateContext(const LuaStateContext &) = delete;
    LuaStateContext &operator=(const LuaStateContext &) = delete;

    /**
     * @brief The context installed into a state
     * @param lua The state to read from
     * @return The context
     */
    static LuaStateContext &of(sol::state_view lua);

    Scene &scene() const { return m_scene; }
    LuaScriptRunManager &runs() { return m_runs; }
    LuaModuleManager &modules() { return m_modules; }

    /**
     * @brief The line being run, in a script or in a module it uses
     * @param lua The state the call came from
     * @return The line, or no location while no script is being run
     */
    MessageLocation currentLocation(lua_State *lua) const;

    /**
     * @brief Warns that scripts cannot use a class, once for each class
     * @param lua The state the call came from
     * @param type The class without a Lua side
     */
    void warnClassHasNoLuaSide(lua_State *lua, const TypeInfo &type);

  private:
    Scene &m_scene;
    LuaScriptRunManager m_runs;
    LuaModuleManager m_modules;
    std::unordered_set<uint16_t> m_warnedTypeIds;
};

} // namespace Rapture::scripting

#endif // RAPTURE__LUASTATECONTEXT_H
