#ifndef RAPTURE__ASSET_EVENTS_H
#define RAPTURE__ASSET_EVENTS_H

#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/core/events/Events.h>
#include <rapture/scene/EntityCommon.h>

#include <cstdint>

namespace Rapture {
namespace AssetEvents {

using AssetLoadedEvent = EventBus<EVENT_DELIVERY_QUEUED, AssetHandle /*handle*/>;
using MaterialChangedEvent = EventBus<EVENT_DELIVERY_QUEUED, AssetHandle /*handle*/>;

using MaterialInstanceChangedEvent = EventBus<EVENT_DELIVERY_QUEUED, uint32_t /*bindlessIndex*/>;

inline AssetLoadedEvent &onAssetLoaded()
{
    static AssetLoadedEvent event;
    return event;
}

inline MaterialChangedEvent &onMaterialChanged()
{
    static MaterialChangedEvent event;
    return event;
}

inline MaterialInstanceChangedEvent &onMaterialInstanceChanged()
{
    static MaterialInstanceChangedEvent event;
    return event;
}

} // namespace AssetEvents
} // namespace Rapture

#endif // RAPTURE__ASSET_EVENTS_H
