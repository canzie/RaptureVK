#ifndef RAPTURE__GRAPH_VISUALS_H
#define RAPTURE__GRAPH_VISUALS_H

#include "inspector/FieldBounds.h"

#include <rapture/assets/materials/graph/MaterialGraphTypes.h>

#include <modules/color.h>

#include <array>
#include <string_view>

/**
 * @brief Icon shown in the header of a node of the given category
 * @param category One of the material node categories
 * @return SVG source of the icon
 */
const char *MaterialNodeCategory_icon(uint32_t category);

/**
 * @brief Accent color identifying a node category
 * @param category One of the material node categories
 * @return The category's color
 */
Amethyst::Color3 MaterialNodeCategory_color(uint32_t category);

/**
 * @brief Fill of the header of a node of the given category, the category's color fading out to the right
 * @param category One of the material node categories
 * @return The header fill
 */
Amethyst::Color3 MaterialNodeCategory_headerFill(uint32_t category);

/**
 * @brief Color of a pin and the wires leaving it, by the type of value it carries
 * @param type The pin type
 * @return The pin's color
 */
Amethyst::Color3 PinType_color(Rapture::PinType type);

/**
 * @brief Every pin type, in the order the editor lists them
 */
inline constexpr std::array<Rapture::PinType, 6> PIN_TYPES = {
    Rapture::PinType::FLOAT, Rapture::PinType::INT,  Rapture::PinType::VEC2,
    Rapture::PinType::VEC3,  Rapture::PinType::VEC4, Rapture::PinType::TEXTURE,
};

/**
 * @brief The bounds of a pin or parameter as the fields editing its value take them
 * @param type The type of value the bounds hold
 * @param min The lowest value, empty for no lower bound
 * @param max The highest value, empty for no upper bound
 * @return The bounds, one component per field
 */
FieldBounds PinType_fieldBounds(Rapture::PinType type, const std::optional<Rapture::PinValue> &min,
                                const std::optional<Rapture::PinValue> &max);

/**
 * @brief Name of a pin type as the editor shows it
 * @param type The pin type
 * @return The type's name
 */
std::string_view PinType_name(Rapture::PinType type);

#endif // RAPTURE__GRAPH_VISUALS_H
