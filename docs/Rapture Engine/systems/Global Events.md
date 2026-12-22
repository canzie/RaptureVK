# Global Events

Events for listeners that care that something happened, whoever did it. A listener that cares about one specific object connects to that object's `EventSignal` instead.

Each event is an `EventBus` behind an accessor such as `AssetEvents::onAssetLoaded()`. The accessors are grouped by subject into `AssetEvents`, `GameEvents`, `ProjectEvents`, `InputEvents` and `ShaderEvents`.

## Delivery

The event's type says when its listeners are called.

- `EVENT_DELIVERY_IMMEDIATE` calls them during `publish`, on the publishing thread. For events that pass a reference, such as the document a project is saved into.
- `EVENT_DELIVERY_QUEUED` calls them at the start of the next frame, on the main thread. It can be published from any thread. References, pointers and `string_view` do not compile as arguments, because what they point at may be gone by then. Pass a value or a handle.

Queued events arrive in the order they were published, across all events. One published during delivery arrives the frame after.

## Listening

`addListener` returns an `EventSubscription`. The listener is removed when the subscription is destroyed, so it is kept as a member of whatever listens. Unsubscribing waits for a call already running on another thread, so the owner is safe to destroy afterwards. A class whose destructor frees things its listener uses calls `unsubscribe()` first.

## Names from content

An event the engine knows about is an `EventBus`. A name typed in by whoever made the content, such as a footstep in an animation, is a value inside an event and not an event of its own.
