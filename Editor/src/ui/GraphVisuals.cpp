#include "GraphVisuals.h"

#include "Icons.h"

#include <array>

static constexpr float HEADER_FILL_START_STRENGTH = 0.55f;
static constexpr float HEADER_FILL_END_STRENGTH = 0.22f;
static constexpr float HEADER_FILL_ANGLE = 0.0f;

// the header is drawn over this, so the faded category color is blended onto it up front
static const Amethyst::Color3 HEADER_BASE = Amethyst::Color3::fromHex(0x252525);

static Amethyst::Color3 s_blendOverHeaderBase(Amethyst::Color3 color, float strength)
{
    return Amethyst::Color3(HEADER_BASE.r + (color.r - HEADER_BASE.r) * strength, HEADER_BASE.g + (color.g - HEADER_BASE.g) * strength,
                            HEADER_BASE.b + (color.b - HEADER_BASE.b) * strength);
}

NodeCategoryVisual::NodeCategoryVisual(const char *icon, const Amethyst::Color3 &categoryColor)
    : iconSvg(icon), color(categoryColor),
      headerFill(Amethyst::Color3::fromGradient(
          Amethyst::Gradient::linear(HEADER_FILL_ANGLE, {{0.0f, s_blendOverHeaderBase(categoryColor, HEADER_FILL_START_STRENGTH)},
                                                         {1.0f, s_blendOverHeaderBase(categoryColor, HEADER_FILL_END_STRENGTH)}})))
{
}

std::span<const NodeCategoryVisual> MaterialNodeCategory_getVisuals()
{
    static const std::array<NodeCategoryVisual, Rapture::MNC_COUNT> visuals = {{
        {Icons::SVG_GRID, Amethyst::Color3::fromRgb(192, 121, 74)},
        {Icons::SVG_LAYERS, Amethyst::Color3::fromRgb(78, 125, 191)},
        {Icons::SVG_X, Amethyst::Color3::fromRgb(122, 122, 122)},
        {Icons::SVG_TRANSFORM, Amethyst::Color3::fromRgb(96, 140, 170)},
        {Icons::SVG_LIGHT, Amethyst::Color3::fromRgb(176, 150, 72)},
        {Icons::SVG_MATERIAL, Amethyst::Color3::fromRgb(94, 158, 90)},
    }};
    return visuals;
}

Amethyst::Color3 PinType_color(Rapture::PinType type)
{
    switch (type) {
    case Rapture::PinType::FLOAT:
        return Amethyst::Color3::fromHex(0x9A9A9A);
    case Rapture::PinType::INT:
        return Amethyst::Color3::fromHex(0x4F9D55);
    case Rapture::PinType::VEC2:
        return Amethyst::Color3::fromHex(0x5BB8D0);
    case Rapture::PinType::VEC3:
        return Amethyst::Color3::fromHex(0x8178E0);
    case Rapture::PinType::VEC4:
        return Amethyst::Color3::fromHex(0xD8B13A);
    case Rapture::PinType::TEXTURE:
        return Amethyst::Color3::fromHex(0xC85BA8);
    }
    return Amethyst::Color3::fromHex(0x9A9A9A);
}

std::string_view PinType_name(Rapture::PinType type)
{
    switch (type) {
    case Rapture::PinType::FLOAT:
        return "Float";
    case Rapture::PinType::INT:
        return "Integer";
    case Rapture::PinType::VEC2:
        return "Vector 2";
    case Rapture::PinType::VEC3:
        return "Vector 3";
    case Rapture::PinType::VEC4:
        return "Vector 4";
    case Rapture::PinType::TEXTURE:
        return "Texture";
    }
    return "Float";
}

static glm::vec4 s_boundComponents(Rapture::PinType type, const Rapture::PinValue &bound)
{
    return type == Rapture::PinType::INT ? glm::vec4(static_cast<float>(bound.i)) : bound.v4;
}

FieldBounds PinType_fieldBounds(Rapture::PinType type, const std::optional<Rapture::PinValue> &min,
                                const std::optional<Rapture::PinValue> &max)
{
    FieldBounds bounds;
    if (min.has_value()) {
        bounds.min = s_boundComponents(type, *min);
    }
    if (max.has_value()) {
        bounds.max = s_boundComponents(type, *max);
    }
    return bounds;
}
