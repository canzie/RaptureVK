#ifndef RAPTURE__GAME_EVENTS_H
#define RAPTURE__GAME_EVENTS_H

#include <rapture/core/events/Events.h>

namespace Rapture {
namespace GameEvents {
// Scene events
using SceneLoadRequestedEvent = EventBus<EVENT_DELIVERY_IMMEDIATE, std::string>;
using SceneActivatedEvent = EventBus<EVENT_DELIVERY_IMMEDIATE, Scene &>;
using SceneDeactivatedEvent = EventBus<EVENT_DELIVERY_IMMEDIATE, Scene &>;

// World events
using WorldTransitionRequestedEvent = EventBus<EVENT_DELIVERY_IMMEDIATE, std::string>;
using WorldActivatedEvent = EventBus<EVENT_DELIVERY_IMMEDIATE, World *>;

// Layer communication events
using LayerCommunicationEvent = EventBus<EVENT_DELIVERY_IMMEDIATE, std::string, std::string>;

// Project events
using ProjectLoadRequestedEvent = EventBus<EVENT_DELIVERY_IMMEDIATE, std::string>;
using ProjectLoadedEvent = EventBus<EVENT_DELIVERY_IMMEDIATE, std::string>;

// Global event accessors
inline SceneLoadRequestedEvent &onSceneLoadRequested()
{
    static SceneLoadRequestedEvent event;
    return event;
}

inline SceneActivatedEvent &onSceneActivated()
{
    static SceneActivatedEvent event;
    return event;
}

inline SceneDeactivatedEvent &onSceneDeactivated()
{
    static SceneDeactivatedEvent event;
    return event;
}

inline WorldTransitionRequestedEvent &onWorldTransitionRequested()
{
    static WorldTransitionRequestedEvent event;
    return event;
}

inline WorldActivatedEvent &onWorldActivated()
{
    static WorldActivatedEvent event;
    return event;
}

inline LayerCommunicationEvent &onLayerCommunication()
{
    static LayerCommunicationEvent event;
    return event;
}

inline ProjectLoadRequestedEvent &onProjectLoadRequested()
{
    static ProjectLoadRequestedEvent event;
    return event;
}

inline ProjectLoadedEvent &onProjectLoaded()
{
    static ProjectLoadedEvent event;
    return event;
}
} // namespace GameEvents
} // namespace Rapture

#endif // RAPTURE__GAME_EVENTS_H
