#ifndef RAPTURE__EVENTS_H
#define RAPTURE__EVENTS_H

#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Rapture {

class Scene;
class World;
class SwapChain;

using EventListenerId = size_t;

/**
 * @brief Calls every listener of an event when it is published
 *
 * Listeners can be added and removed and the event published from any thread, and from inside a listener. One listener
 * never runs on two threads at once.
 */
template <typename... Args>
class EventBus {
  public:
    using EventCallback = std::function<void(Args...)>;

    /**
     * @brief Add a listener
     * @param callback Called with the event's arguments each time it is published
     * @return The id to remove the listener with
     */
    EventListenerId addListener(EventCallback callback)
    {
        auto listener = std::make_shared<Listener>();
        listener->callback = std::move(callback);

        std::lock_guard lock(m_mutex);
        listener->id = m_nextListenerID++;
        m_listeners.push_back(listener);
        return listener->id;
    }

    /**
     * @brief Remove a listener, waiting for a call to it on another thread to finish
     *
     * The listener is never called again once this returns.
     * @param id The id addListener returned
     */
    void removeListener(EventListenerId id)
    {
        std::shared_ptr<Listener> listener;
        {
            std::lock_guard lock(m_mutex);
            auto it = std::find_if(m_listeners.begin(), m_listeners.end(),
                                   [id](const std::shared_ptr<Listener> &candidate) { return candidate->id == id; });
            if (it == m_listeners.end()) {
                return;
            }
            listener = std::move(*it);
            m_listeners.erase(it);
        }
        retire(*listener);
    }

    /**
     * @brief Call every listener, in the order they were added
     * @param args The event's arguments
     */
    void publish(Args... args) const
    {
        // called outside the bus lock, so a listener can use the bus itself
        for (const std::shared_ptr<Listener> &listener : copyListeners()) {
            std::lock_guard lock(listener->callMutex);
            if (!listener->removed) {
                listener->callback(args...);
            }
        }
    }

    /**
     * @brief Remove every listener, waiting for calls to them on other threads to finish
     */
    void clearListeners()
    {
        std::vector<std::shared_ptr<Listener>> listeners;
        {
            std::lock_guard lock(m_mutex);
            listeners.swap(m_listeners);
        }
        for (const std::shared_ptr<Listener> &listener : listeners) {
            retire(*listener);
        }
    }

  private:
    struct Listener {
        EventListenerId id = 0;
        EventCallback callback;
        std::recursive_mutex callMutex; // held during a call, recursive so a listener can remove itself
        bool removed = false;           // guarded by callMutex
    };

    static void retire(Listener &listener)
    {
        std::lock_guard lock(listener.callMutex);
        listener.removed = true;
    }

    std::vector<std::shared_ptr<Listener>> copyListeners() const
    {
        std::lock_guard lock(m_mutex);
        return m_listeners;
    }

  private:
    mutable std::mutex m_mutex;
    std::vector<std::shared_ptr<Listener>> m_listeners;
    EventListenerId m_nextListenerID = 0;
};

// Type-erased event handler base class for the event registry
class BaseEventHandler {
  public:
    virtual ~BaseEventHandler() = default;
    virtual void clearAllListeners() = 0; // Pure virtual function
};

// Concrete event handler for specific event types
template <typename... Args>
class EventHandler : public BaseEventHandler {
  public:
    EventHandler() = default;

    EventBus<Args...> &getEventBus() { return m_eventBus; }

    void clearAllListeners() override { m_eventBus.clearListeners(); }

  private:
    EventBus<Args...> m_eventBus;
};

/**
 * EventRegistry - Global registry for event buses
 * Allows accessing event buses by name rather than by type
 */
class EventRegistry {
  public:
    static EventRegistry &getInstance()
    {
        static EventRegistry instance;
        return instance;
    }

    // Get or create an event bus for the given name and types
    template <typename... Args>
    EventBus<Args...> &getEventBus(const std::string &name)
    {
        std::lock_guard lock(m_mutex);

        // std::type_index typeIdx = std::type_index(typeid(EventBus<Args...>));
        std::string typeId = typeid(EventBus<Args...>).name();

        // Create the type-event pair if it doesn't exist

        // Check if bus exists with correct type
        auto busIt = m_eventBuses.find(name);
        if (busIt == m_eventBuses.end() || m_eventTypeNames[name] != typeId) {

            // Create new bus
            m_eventBuses[name] = std::make_shared<EventHandler<Args...>>();
            m_eventTypeNames[name] = typeId;
        }

        // Return the event bus
        return static_cast<EventHandler<Args...> *>(m_eventBuses[name].get())->getEventBus();
    }

    /**
     * @brief Remove the listeners of every event, the buses themselves stay valid
     */
    void shutdown()
    {
        std::lock_guard lock(m_mutex);
        for (auto &[name, eventHandler] : m_eventBuses) {
            if (eventHandler) {
                eventHandler->clearAllListeners();
            }
        }
    }

  private:
    EventRegistry() = default;

    std::mutex m_mutex;
    std::unordered_map<std::string, std::shared_ptr<BaseEventHandler>> m_eventBuses;
    std::unordered_map<std::string, std::string> m_eventTypeNames;
};

} // namespace Rapture

#endif // RAPTURE__EVENTS_H
