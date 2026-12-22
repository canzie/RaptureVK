#include <rapture/core/events/Events.h>

namespace Rapture {

EventQueue &EventQueue::getInstance()
{
    static EventQueue instance;
    return instance;
}

void EventQueue::push(std::function<void()> deliverEvent)
{
    std::lock_guard lock(m_mutex);
    m_pending.push_back(std::move(deliverEvent));
}

void EventQueue::deliverPending()
{
    std::vector<std::function<void()>> delivering;
    {
        std::lock_guard lock(m_mutex);
        delivering.swap(m_pending);
    }
    for (const std::function<void()> &deliverEvent : delivering) {
        deliverEvent();
    }
}

void EventQueue::clear()
{
    std::vector<std::function<void()>> dropped;
    std::lock_guard lock(m_mutex);
    dropped.swap(m_pending);
}

} // namespace Rapture
