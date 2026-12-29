#ifndef RAPTURE__LUAEVENTSIGNAL_H
#define RAPTURE__LUAEVENTSIGNAL_H

#include "scripting/lua/LuaHandle.h"
#include "scripting/lua/LuaScriptRunManager.h"
#include <rapture/core/events/EventSignal.h>

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

namespace Rapture::scripting {

/**
 * @brief What a script disconnects a callback through
 */
class LuaEventConnection {
  public:
    LuaEventConnection() = default;
    explicit LuaEventConnection(std::shared_ptr<EventConnection> connection) : m_connection(std::move(connection)) {}

    void disconnect();
    bool connected() const;

  private:
    std::shared_ptr<EventConnection> m_connection;
};

/**
 * @brief What a script connects a callback to, standing in for a signal of any signature
 */
class LuaEventSignal {
  public:
    /**
     * @brief Subscribes a callback on behalf of a run
     */
    using Connector = std::function<EventConnection(LuaScriptRunManager &runs, LuaScriptRun &run,
                                                    const sol::main_protected_function &callback, bool once)>;

    LuaEventSignal() = default;
    LuaEventSignal(Instance *owner, Connector connect) : m_owner(owner), m_connect(std::move(connect)) {}

    /**
     * @brief Subscribes a callback
     * @param callback The function to call on every fire
     * @param state The state the call came from
     * @return The connection, held by the calling script's run until it is disconnected
     */
    LuaEventConnection connect(const sol::main_protected_function &callback, sol::this_state state);

    /**
     * @brief Subscribes a callback that is dropped after one fire
     * @param callback The function to call on the next fire
     * @param state The state the call came from
     * @return The connection, held by the calling script's run until it is disconnected
     */
    LuaEventConnection once(const sol::main_protected_function &callback, sol::this_state state);

  private:
    LuaEventConnection subscribe(const sol::main_protected_function &callback, sol::this_state state, bool once);

    LuaHandle<Instance> m_owner;
    Connector m_connect;
};

/**
 * @brief Converts one fired argument into what a script receives for it
 * @param lua The state the callback runs in
 * @param value The argument as the signal declares it
 * @return A handle if the argument names an instance, the value itself otherwise
 */
template <typename T>
decltype(auto) toLuaArgument(sol::state_view lua, T &&value)
{
    using Bare = std::remove_cvref_t<T>;
    if constexpr (std::is_pointer_v<Bare> && std::is_base_of_v<Instance, std::remove_pointer_t<Bare>>) {
        return LuaHandleBase::push(lua, value);
    } else {
        return std::forward<T>(value);
    }
}

/**
 * @brief Makes what subscribes a script's callbacks to a signal
 * @param signal The signal to subscribe to, which has to outlive the connector
 * @return The connector
 */
template <typename... Args>
LuaEventSignal::Connector makeLuaEventConnector(EventSignal<void(Args...)> &signal)
{
    return [&signal](LuaScriptRunManager &runs, LuaScriptRun &run, const sol::main_protected_function &callback, bool once) {
        auto handler = [&runs, &run, callback](Args... args) {
            sol::state_view lua(callback.lua_state());
            runs.call(run, callback, toLuaArgument(lua, args)...);
        };

        return once ? signal.once(handler) : signal.connect(handler);
    };
}

/**
 * @brief Wraps one of an instance's signals so a script can connect to it
 * @param owner The instance the signal belongs to, which the wrapper outlives
 * @param signal The signal to wrap
 * @return The wrapper, which does nothing once the owner is destroyed
 */
template <typename... Args>
LuaEventSignal makeLuaEventSignal(Instance *owner, EventSignal<void(Args...)> &signal)
{
    return LuaEventSignal(owner, makeLuaEventConnector(signal));
}

} // namespace Rapture::scripting

#endif // RAPTURE__LUAEVENTSIGNAL_H
