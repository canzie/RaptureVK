#ifndef RAPTURE__SHADER_EVENTS_H
#define RAPTURE__SHADER_EVENTS_H

#include <rapture/core/events/Events.h>

#include <string_view>

namespace Rapture {
namespace ShaderEvents {

using ShaderSourceChangedEvent = EventBus<EventDelivery::IMMEDIATE, std::string_view /*fileName*/>;

/**
 * @brief Fired with the file name of a shader source that was regenerated, so shaders that include
 *        it can recompile
 * @return The event bus
 */
inline ShaderSourceChangedEvent &onShaderSourceChanged()
{
    static ShaderSourceChangedEvent event;
    return event;
}

} // namespace ShaderEvents
} // namespace Rapture

#endif // RAPTURE__SHADER_EVENTS_H
