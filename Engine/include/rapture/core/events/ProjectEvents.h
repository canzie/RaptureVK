#ifndef RAPTURE__PROJECT_EVENTS_H
#define RAPTURE__PROJECT_EVENTS_H

#include <rapture/core/events/Events.h>
#include <rapture/core/serialization/SerialDocument.h>

namespace Rapture {
namespace ProjectEvents {

using ProjectSerializeEvent = EventBus<EVENT_DELIVERY_IMMEDIATE, WriteNode & /*root*/>;
using ProjectRegisterEvent = EventBus<EVENT_DELIVERY_IMMEDIATE, ReadNode & /*root*/>;
using ProjectRegisterCompleteEvent = EventBus<EVENT_DELIVERY_IMMEDIATE>;

inline ProjectSerializeEvent &onProjectSerialize()
{
    static ProjectSerializeEvent event;
    return event;
}

inline ProjectRegisterEvent &onProjectRegister()
{
    static ProjectRegisterEvent event;
    return event;
}

inline ProjectRegisterCompleteEvent &onProjectRegisterComplete()
{
    static ProjectRegisterCompleteEvent event;
    return event;
}

} // namespace ProjectEvents
} // namespace Rapture

#endif // RAPTURE__PROJECT_EVENTS_H
