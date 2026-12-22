#include <rapture/graph/PinTypes.h>

#include <algorithm>

namespace Rapture {

uint32_t Graph_pinTypeComponents(PinType type)
{
    switch (type) {
    case PinType::FLOAT:
    case PinType::INT:
    case PinType::TEXTURE:
        return 1;
    case PinType::VEC2:
        return 2;
    case PinType::VEC3:
        return 3;
    case PinType::VEC4:
        return 4;
    }
    return 4;
}

bool Graph_pinValuesEqual(const PinValue &a, const PinValue &b, PinType type)
{
    switch (type) {
    case PinType::INT:
        return a.i == b.i;
    case PinType::TEXTURE:
        return a.texture == b.texture;
    case PinType::FLOAT:
    case PinType::VEC2:
    case PinType::VEC3:
    case PinType::VEC4:
        break;
    }
    for (uint32_t component = 0; component < Graph_pinTypeComponents(type); ++component) {
        const auto index = static_cast<glm::length_t>(component);
        if (a.v4[index] != b.v4[index]) {
            return false;
        }
    }
    return true;
}

PinValue Graph_clampPinValue(const PinValue &value, PinType type, const std::optional<PinValue> &min,
                             const std::optional<PinValue> &max)
{
    PinValue clamped = value;
    if (type == PinType::TEXTURE) {
        return clamped;
    }
    if (type == PinType::INT) {
        if (min.has_value()) {
            clamped.i = std::max(clamped.i, min->i);
        }
        if (max.has_value()) {
            clamped.i = std::min(clamped.i, max->i);
        }
        return clamped;
    }
    for (uint32_t component = 0; component < Graph_pinTypeComponents(type); ++component) {
        const auto index = static_cast<glm::length_t>(component);
        if (min.has_value()) {
            clamped.v4[index] = std::max(clamped.v4[index], min->v4[index]);
        }
        if (max.has_value()) {
            clamped.v4[index] = std::min(clamped.v4[index], max->v4[index]);
        }
    }
    return clamped;
}

} // namespace Rapture
