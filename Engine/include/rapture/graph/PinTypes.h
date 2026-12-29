#ifndef RAPTURE__PIN_TYPES_H
#define RAPTURE__PIN_TYPES_H

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

#include <glm/glm.hpp>

#include <rapture/assets/asset_manager/AssetCommon.h>

namespace Rapture {

/**
 * @brief The type of value a pin carries
 */
enum class PinType {
    FLOAT,
    INT,
    VEC2,
    VEC3,
    VEC4,
    TEXTURE, // a bindless texture index
};

/**
 * @brief A pin value stored as the type the pin uses
 *
 * The widest member overlaps the narrower ones, so a scalar default splats across the
 * vector components and the type read back matches the pin type.
 */
union PinValue {
    float f;
    int32_t i;
    glm::vec2 v2;
    glm::vec3 v3;
    glm::vec4 v4;
    AssetHandle texture;

    constexpr PinValue() : v4(0.0f) {}
    constexpr PinValue(float value) : v4(value) {}
    constexpr PinValue(int value) : i(value) {}
    constexpr PinValue(glm::vec2 value) : v2(value) {}
    constexpr PinValue(glm::vec3 value) : v3(value) {}
    constexpr PinValue(glm::vec4 value) : v4(value) {}
    constexpr explicit PinValue(AssetHandle value) : v4(0.0f) { texture = value; }
};

/**
 * @brief The pin type a C++ value type is stored as
 * @return The pin type of T
 */
template <typename T>
constexpr PinType Graph_pinTypeOf()
{
    if constexpr (std::is_same_v<T, float>) {
        return PinType::FLOAT;
    } else if constexpr (std::is_same_v<T, int32_t>) {
        return PinType::INT;
    } else if constexpr (std::is_same_v<T, glm::vec2>) {
        return PinType::VEC2;
    } else if constexpr (std::is_same_v<T, glm::vec3>) {
        return PinType::VEC3;
    } else if constexpr (std::is_same_v<T, glm::vec4>) {
        return PinType::VEC4;
    } else {
        static_assert(std::is_same_v<T, AssetHandle>, "no pin type stores this type");
        return PinType::TEXTURE;
    }
}

struct PinDef {
    std::string name; // unique among the node's inputs or outputs
    PinType type;
    PinValue defaultValue{};                    // the value of an input pin nothing is wired into or authored on
    std::optional<PinValue> min = std::nullopt; // lowest value an authored input takes, component by component
    std::optional<PinValue> max = std::nullopt; // highest value an authored input takes, component by component
    bool suppliedByNode = false;                // the node has a value of its own for it, so it is wired or left alone
};

/**
 * @brief Number of components in a pin type
 * @param type The pin type
 * @return The component count, 1 to 4
 */
uint32_t Graph_pinTypeComponents(PinType type);

/**
 * @brief Stable serialization name of a pin type
 * @param type The pin type
 * @return The enum spelling of the type
 */
const char *Graph_pinTypeName(PinType type);

/**
 * @brief Resolve a pin type from its serialization name
 * @param name The enum spelling to look up
 * @return The matching type, or empty when the name is unknown
 */
std::optional<PinType> Graph_pinTypeFromName(std::string_view name);

/**
 * @brief Whether two values hold the same thing for a pin type, reading only the components that type has
 * @param a The first value
 * @param b The second value
 * @param type The type of value both hold
 * @return True if every component the type has is equal
 */
bool Graph_pinValuesEqual(const PinValue &a, const PinValue &b, PinType type);

/**
 * @brief Hold every component of a value between the matching components of two bounds, one that is not finite counts as zero
 * @param value The value to clamp
 * @param type The type of value it and the bounds hold
 * @param min The lowest value, empty for no lower bound
 * @param max The highest value, empty for no upper bound
 * @return The clamped value, unchanged for a texture
 */
PinValue Graph_clampPinValue(const PinValue &value, PinType type, const std::optional<PinValue> &min,
                             const std::optional<PinValue> &max);

/**
 * @brief The value a node has for one of its pins or settings, held between its bounds
 * @param authoredValues The values authored on the node, by pin or by setting
 * @param index Which pin or setting
 * @param definition What the node type says about it
 * @return The authored value, or the default when there is none
 */
PinValue Graph_getAuthoredValue(std::span<const std::optional<PinValue>> authoredValues, size_t index, const PinDef &definition);

} // namespace Rapture

#endif // RAPTURE__PIN_TYPES_H
