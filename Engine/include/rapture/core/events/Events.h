#ifndef RAPTURE__EVENTS_H
#define RAPTURE__EVENTS_H

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace Rapture {

class Scene;
class World;
class SwapChain;

/**
 * @brief When and on which thread the listeners of an event are called
 */
enum EventDelivery {
    EVENT_DELIVERY_IMMEDIATE, ///< during publish, on the publishing thread
    EVENT_DELIVERY_QUEUED,    ///< at the start of the next frame, on the main thread
    EVENT_DELIVERY_COUNT
};

/**
 * @brief Queued events waiting for the start of the next frame, in the order they were published
 */
class EventQueue {
  public:
    /**
     * @brief The queue all queued events share
     * @return The queue
     */
    static EventQueue &getInstance();

    /**
     * @brief Add a call to the queue, from any thread
     * @param deliverEvent Calls the event's listeners
     */
    void push(std::function<void()> deliverEvent);

    /**
     * @brief Deliver every event published before this call, ones published meanwhile wait for the next call
     */
    void deliverPending();

    /**
     * @brief Drop every waiting event without delivering it
     */
    void clear();

  private:
    EventQueue() = default;

    std::mutex m_mutex;
    std::vector<std::function<void()>> m_pending;
};

class EventListenerListBase {
  public:
    virtual ~EventListenerListBase() = default;

    /**
     * @brief Remove a listener, waiting for a call to it on another thread to finish
     * @param id The listener's id
     */
    virtual void removeListener(uint64_t id) = 0;
};

/**
 * @brief Keeps a listener subscribed to an event for as long as this object lives
 */
class [[nodiscard]] EventSubscription {
  public:
    EventSubscription() = default;
    EventSubscription(std::weak_ptr<EventListenerListBase> listeners, uint64_t listenerId)
        : m_listeners(std::move(listeners)), m_listenerId(listenerId)
    {
    }

    ~EventSubscription() { unsubscribe(); }

    EventSubscription(EventSubscription &&other) noexcept
        : m_listeners(std::exchange(other.m_listeners, {})), m_listenerId(other.m_listenerId)
    {
    }

    EventSubscription &operator=(EventSubscription &&other) noexcept
    {
        if (this != &other) {
            unsubscribe();
            m_listeners = std::exchange(other.m_listeners, {});
            m_listenerId = other.m_listenerId;
        }
        return *this;
    }

    EventSubscription(const EventSubscription &) = delete;
    EventSubscription &operator=(const EventSubscription &) = delete;

    /**
     * @brief Stop listening, waiting for a call to the listener on another thread to finish
     *
     * The listener is never called again once this returns. Does nothing when already unsubscribed.
     */
    void unsubscribe()
    {
        std::shared_ptr<EventListenerListBase> listeners = std::exchange(m_listeners, {}).lock();
        if (listeners != nullptr) {
            listeners->removeListener(m_listenerId);
        }
    }

  private:
    std::weak_ptr<EventListenerListBase> m_listeners;
    uint64_t m_listenerId = 0;
};

/**
 * @brief An event anyone can publish and anyone can listen to
 *
 * Listeners can be added and removed and the event published from any thread, and from inside a listener. One listener
 * never runs on two threads at once.
 */
template <EventDelivery Delivery, typename... Args>
class EventBus {
  public:
    using EventCallback = std::function<void(Args...)>;

    static_assert(Delivery == EVENT_DELIVERY_IMMEDIATE ||
                      ((!std::is_reference_v<Args> && !std::is_pointer_v<Args> && !std::is_same_v<Args, std::string_view>) && ...),
                  "A queued event outlives what a reference, pointer or string_view points at, pass a value or a handle");

    EventBus() = default;
    EventBus(const EventBus &) = delete;
    EventBus &operator=(const EventBus &) = delete;

    /**
     * @brief Add a listener
     * @param callback Called with the event's arguments each time it is delivered
     * @return The subscription, the listener is removed when it is destroyed
     */
    [[nodiscard]] EventSubscription addListener(EventCallback callback)
    {
        return EventSubscription(m_listeners, m_listeners->addListener(std::move(callback)));
    }

    /**
     * @brief Call every listener in the order they were added, now or at the start of the next frame
     * @param args The event's arguments
     */
    void publish(Args... args) const
    {
        if constexpr (Delivery == EVENT_DELIVERY_QUEUED) {
            EventQueue::getInstance().push([listeners = m_listeners, arguments = std::make_tuple(std::move(args)...)]() {
                std::apply([&listeners](const Args &...values) { listeners->callListeners(values...); }, arguments);
            });
        } else {
            m_listeners->callListeners(args...);
        }
    }

  private:
    struct Listener {
        uint64_t id = 0;
        EventCallback callback;
        std::recursive_mutex callMutex; // held during a call, recursive so a listener can remove itself
        bool removed = false;           // guarded by callMutex
    };

    class ListenerList : public EventListenerListBase {
      public:
        uint64_t addListener(EventCallback callback)
        {
            auto listener = std::make_shared<Listener>();
            listener->callback = std::move(callback);

            std::lock_guard lock(m_mutex);
            listener->id = m_nextListenerId++;
            m_listeners.push_back(listener);
            return listener->id;
        }

        void removeListener(uint64_t id) override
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
            std::lock_guard lock(listener->callMutex);
            listener->removed = true;
        }

        void callListeners(Args... args) const
        {
            // called outside the list's lock, so a listener can use the event itself
            for (const std::shared_ptr<Listener> &listener : copyListeners()) {
                std::lock_guard lock(listener->callMutex);
                if (!listener->removed) {
                    listener->callback(args...);
                }
            }
        }

      private:
        std::vector<std::shared_ptr<Listener>> copyListeners() const
        {
            std::lock_guard lock(m_mutex);
            return m_listeners;
        }

      private:
        mutable std::mutex m_mutex;
        std::vector<std::shared_ptr<Listener>> m_listeners;
        uint64_t m_nextListenerId = 0;
    };

    std::shared_ptr<ListenerList> m_listeners = std::make_shared<ListenerList>();
};

} // namespace Rapture

#endif // RAPTURE__EVENTS_H
