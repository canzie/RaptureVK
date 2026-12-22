#ifndef RAPTURE__INPUT_EVENTS_H
#define RAPTURE__INPUT_EVENTS_H

#include <rapture/core/events/Events.h>

namespace Rapture {
namespace InputEvents {

// Input: Keyboard Events
using KeyPressedEvent = EventBus<EventDelivery::IMMEDIATE, int /*keyCode*/, int /*repeatCount*/>;
using KeyReleasedEvent = EventBus<EventDelivery::IMMEDIATE, int /*keyCode*/>;
using KeyTypedEvent = EventBus<EventDelivery::IMMEDIATE, unsigned int /*characterCode*/>; // Or char, depending on needs

// Input: Mouse Events
using MouseButtonPressedEvent = EventBus<EventDelivery::IMMEDIATE, int /*button*/>;
using MouseButtonReleasedEvent = EventBus<EventDelivery::IMMEDIATE, int /*button*/>;
using MouseMovedEvent = EventBus<EventDelivery::IMMEDIATE, float /*xPos*/, float /*yPos*/>;

// Accessors for Input: Keyboard Events
inline KeyPressedEvent &onKeyPressed()
{
    static KeyPressedEvent event;
    return event;
}
inline KeyReleasedEvent &onKeyReleased()
{
    static KeyReleasedEvent event;
    return event;
}
inline KeyTypedEvent &onKeyTyped()
{
    static KeyTypedEvent event;
    return event;
}

// Accessors for Input: Mouse Events
inline MouseButtonPressedEvent &onMouseButtonPressed()
{
    static MouseButtonPressedEvent event;
    return event;
}
inline MouseButtonReleasedEvent &onMouseButtonReleased()
{
    static MouseButtonReleasedEvent event;
    return event;
}
inline MouseMovedEvent &onMouseMoved()
{
    static MouseMovedEvent event;
    return event;
}

} // namespace InputEvents
} // namespace Rapture

#endif // RAPTURE__INPUT_EVENTS_H
