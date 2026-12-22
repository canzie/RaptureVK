#include <rapture/assets/materials/graph/NodeRegistry.h>

#include <algorithm>
#include <deque>
#include <unordered_map>
#include <unordered_set>

#include <rapture/core/utils/rp_assert.h>

namespace Rapture {

static std::deque<NodeDefinition> s_definitions;
static std::unordered_map<GraphNodeType, size_t> s_definitionIndices;
static bool s_builtinsRegistered = false;

/**
 * @brief Assert a node definition uses no duplicate pin names
 *
 * Pin names become {name} template placeholders, so they must be unique within a direction.
 */
static void s_validateDefinition(const NodeDefinition &def)
{
    auto checkPins = [&](const std::vector<PinDef> &pins, const char *direction) {
        std::unordered_set<std::string> names;
        for (const auto &pin : pins) {
            [[maybe_unused]] bool unique = names.insert(pin.name).second;
            RP_ASSERT(unique, "node type '{}' has a duplicate {} pin name '{}'", Graph_nodeTypeName(def.type), direction, pin.name);
        }
    };
    checkPins(def.inputs, "input");
    checkPins(def.outputs, "output");
}

void Graph_scanRequiredInputs(std::string_view templateStr, std::vector<std::string> &out)
{
    size_t pos = 0;
    while ((pos = templateStr.find("{$", pos)) != std::string_view::npos) {
        size_t end = templateStr.find('}', pos);
        if (end == std::string_view::npos) {
            break;
        }

        std::string_view name = templateStr.substr(pos + 2, end - pos - 2);
        if (std::find(out.begin(), out.end(), name) == out.end()) {
            out.emplace_back(name);
        }
        pos = end + 1;
    }
}

const char *Graph_pinTypeGlsl(PinType type)
{
    switch (type) {
    case PinType::FLOAT:
        return "float";
    case PinType::INT:
        return "int";
    case PinType::VEC2:
        return "vec2";
    case PinType::VEC3:
        return "vec3";
    case PinType::VEC4:
        return "vec4";
    case PinType::TEXTURE:
        return "uint";
    }
    return "vec4";
}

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

PinValue Graph_clampPinValue(const PinValue &value, PinType type, const std::optional<PinValue> &min, const std::optional<PinValue> &max)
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

GraphNodeType Graph_parameterNodeType(PinType type)
{
    switch (type) {
    case PinType::FLOAT:
        return GraphNodeType::PARAMETER_FLOAT;
    case PinType::INT:
        return GraphNodeType::PARAMETER_INT;
    case PinType::VEC2:
        return GraphNodeType::PARAMETER_VEC2;
    case PinType::VEC3:
        return GraphNodeType::PARAMETER_VEC3;
    case PinType::VEC4:
        return GraphNodeType::PARAMETER_VEC4;
    case PinType::TEXTURE:
        return GraphNodeType::PARAMETER_TEXTURE;
    }
    return GraphNodeType::PARAMETER_FLOAT;
}

const char *Graph_nodeTypeName(GraphNodeType type)
{
    switch (type) {
#define X(name)               \
    case GraphNodeType::name: \
        return #name;
        RP_GRAPH_NODE_TYPES(X)
#undef X
    }
    return "NONE";
}

GraphNodeType Graph_nodeTypeFromName(std::string_view name)
{
    static const std::unordered_map<std::string_view, GraphNodeType> names = {
#define X(name) {#name, GraphNodeType::name},
        RP_GRAPH_NODE_TYPES(X)
#undef X
    };
    auto it = names.find(name);
    return it == names.end() ? GraphNodeType::NONE : it->second;
}

const NodeDefinition *NodeRegistry::get(GraphNodeType type)
{
    auto it = s_definitionIndices.find(type);
    if (it == s_definitionIndices.end()) {
        return nullptr;
    }
    return &s_definitions[it->second];
}

const std::deque<NodeDefinition> &NodeRegistry::all()
{
    return s_definitions;
}

void NodeRegistry::registerNode(NodeDefinition def)
{
    s_validateDefinition(def);

    def.requiredInputs.clear();
    Graph_scanRequiredInputs(def.glslTemplate, def.requiredInputs);
    for (const auto &output : def.outputs) {
        Graph_scanRequiredInputs(output.glslTemplate, def.requiredInputs);
    }

    auto [it, added] = s_definitionIndices.try_emplace(def.type, s_definitions.size());
    if (added) {
        s_definitions.push_back(std::move(def));
    } else {
        s_definitions[it->second] = std::move(def);
    }
}

/**
 * @brief An input of a math node, holding the type of whichever variant it is on
 */
struct MathOperand {
    std::string name;
    float defaultValue = 0.0f;
};

/**
 * @brief The node type a math operation has for one value type
 */
struct MathVariant {
    GraphNodeType type;
    PinType pinType;
};

static std::string s_getVariantLabel(PinType type)
{
    switch (type) {
    case PinType::FLOAT:
        return "Float";
    case PinType::INT:
        return "Integer";
    case PinType::VEC2:
        return "Vector 2";
    case PinType::VEC3:
        return "Vector";
    case PinType::VEC4:
        return "Vector 4";
    case PinType::TEXTURE:
        return "Texture";
    }
    return "Float";
}

static void s_registerMathNode(const std::string &name, const std::string &description, const std::string &glslTemplate,
                               const std::vector<MathOperand> &operands, const std::vector<MathVariant> &variants)
{
    std::vector<GraphNodeType> variantTypes;
    if (variants.size() > 1) {
        for (const MathVariant &variant : variants) {
            variantTypes.push_back(variant.type);
        }
    }

    for (const MathVariant &variant : variants) {
        NodeDefinition def{.type = variant.type,
                           .name = name,
                           .category = GRAPH_CATEGORY_MATH,
                           .description = description,
                           .outputs = {{"out", variant.pinType}},
                           .glslTemplate = glslTemplate,
                           .variantLabel = s_getVariantLabel(variant.pinType),
                           .variants = variantTypes};
        for (const MathOperand &operand : operands) {
            const PinValue defaultValue =
                variant.pinType == PinType::INT ? PinValue(static_cast<int>(operand.defaultValue)) : PinValue(operand.defaultValue);
            def.inputs.push_back({.name = operand.name, .type = variant.pinType, .defaultValue = defaultValue});
        }
        NodeRegistry::registerNode(std::move(def));
    }
}

static void s_registerConstantNode(GraphNodeType type, PinType pinType, const std::string &name, const std::string &description)
{
    NodeRegistry::registerNode({.type = type,
                                .name = name,
                                .category = GRAPH_CATEGORY_INPUT,
                                .description = description,
                                .inputs = {{"value", pinType}},
                                .outputs = {{"out", pinType}},
                                .glslTemplate = "{value}",
                                .constant = true});
}

static void s_registerParameterNode(GraphNodeType type, PinType pinType, const std::string &name)
{
    NodeRegistry::registerNode({.type = type,
                                .name = name,
                                .category = GRAPH_CATEGORY_INPUT,
                                .description = "The value of one of the graph's parameters",
                                .outputs = {{"out", pinType}},
                                .parameter = true});
}

static void s_registerInputNodes()
{
    s_registerConstantNode(GraphNodeType::CONSTANT_FLOAT, PinType::FLOAT, "Float", "A single number");
    s_registerConstantNode(GraphNodeType::CONSTANT_INT, PinType::INT, "Integer", "A single whole number");
    s_registerConstantNode(GraphNodeType::CONSTANT_VEC2, PinType::VEC2, "Vector 2", "Two numbers");
    s_registerConstantNode(GraphNodeType::CONSTANT_VEC3, PinType::VEC3, "Vector 3", "Three numbers");
    s_registerConstantNode(GraphNodeType::CONSTANT_VEC4, PinType::VEC4, "Vector 4", "Four numbers");

    s_registerParameterNode(GraphNodeType::PARAMETER_FLOAT, PinType::FLOAT, "Float Parameter");
    s_registerParameterNode(GraphNodeType::PARAMETER_INT, PinType::INT, "Integer Parameter");
    s_registerParameterNode(GraphNodeType::PARAMETER_VEC2, PinType::VEC2, "Vector 2 Parameter");
    s_registerParameterNode(GraphNodeType::PARAMETER_VEC3, PinType::VEC3, "Vector 3 Parameter");
    s_registerParameterNode(GraphNodeType::PARAMETER_VEC4, PinType::VEC4, "Vector 4 Parameter");
    s_registerParameterNode(GraphNodeType::PARAMETER_TEXTURE, PinType::TEXTURE, "Texture Parameter");

    NodeRegistry::registerNode({.type = GraphNodeType::POSITION,
                                .name = "Position",
                                .category = GRAPH_CATEGORY_INPUT,
                                .description = "The position of the shaded point",
                                .outputs = {{"out", PinType::VEC3}},
                                .glslTemplate = "{$worldPos}"});
    NodeRegistry::registerNode({.type = GraphNodeType::NORMAL,
                                .name = "Normal",
                                .category = GRAPH_CATEGORY_INPUT,
                                .description = "The surface normal at the shaded point",
                                .outputs = {{"out", PinType::VEC3}},
                                .glslTemplate = "{$worldNormal}"});
    NodeRegistry::registerNode({.type = GraphNodeType::TANGENT,
                                .name = "Tangent",
                                .category = GRAPH_CATEGORY_INPUT,
                                .description = "The surface tangent at the shaded point",
                                .outputs = {{"out", PinType::VEC3}},
                                .glslTemplate = "{$tangent}"});
    NodeRegistry::registerNode({.type = GraphNodeType::BITANGENT,
                                .name = "Bitangent",
                                .category = GRAPH_CATEGORY_INPUT,
                                .description = "The surface bitangent at the shaded point",
                                .outputs = {{"out", PinType::VEC3}},
                                .glslTemplate = "{$bitangent}"});
    NodeRegistry::registerNode({.type = GraphNodeType::TEXCOORD,
                                .name = "Texture Coordinate",
                                .category = GRAPH_CATEGORY_INPUT,
                                .description = "The mesh's texture coordinate at the shaded point",
                                .outputs = {{"UV", PinType::VEC2}},
                                .glslTemplate = "{$uv}"});

    // Steepness and heading, pure functions of the normal, so any domain providing one supports them
    NodeRegistry::registerNode({.type = GraphNodeType::SLOPE,
                                .name = "Slope",
                                .category = GRAPH_CATEGORY_INPUT,
                                .description = "Zero where the surface faces up, one where it is vertical",
                                .outputs = {{"out", PinType::FLOAT}},
                                .glslTemplate = "(1.0 - normalize({$worldNormal}).y)"});
    NodeRegistry::registerNode({.type = GraphNodeType::FACING_ANGLE,
                                .name = "Facing Angle",
                                .category = GRAPH_CATEGORY_INPUT,
                                .description = "The compass direction the surface faces, zero to one around",
                                .outputs = {{"out", PinType::FLOAT}},
                                .glslTemplate = "horizontalFacingAngle({$worldNormal})"});
}

static void s_registerTextureNodes()
{
    NodeRegistry::registerNode({.type = GraphNodeType::TEXTURE_SAMPLE,
                                .name = "Texture Sample",
                                .category = GRAPH_CATEGORY_TEXTURE,
                                .description = "Reads a texture at a coordinate",
                                .inputs = {{"tex", PinType::TEXTURE}, {"uv", PinType::VEC2}},
                                .outputs = {{"out", PinType::VEC4}},
                                .glslTemplate = "texture(u_textures[nonuniformEXT({tex})], {uv})"});

    // Triplanar projection, reads world position instead of a uv and needs no tangent frame
    NodeRegistry::registerNode(
        {.type = GraphNodeType::TRIPLANAR_SAMPLE,
         .name = "Triplanar Sample",
         .category = GRAPH_CATEGORY_TEXTURE,
         .description = "Projects a texture along the three world axes",
         .inputs = {{"tex", PinType::TEXTURE}, {"scale", PinType::FLOAT, 1.0f}, {"sharpness", PinType::FLOAT, 4.0f}},
         .outputs = {{"out", PinType::VEC4}},
         .glslTemplate = "triplanarSample(u_textures[nonuniformEXT({tex})], {$worldPos}, {$worldNormal}, {scale}, "
                         "{sharpness})"});
    NodeRegistry::registerNode(
        {.type = GraphNodeType::TRIPLANAR_NORMAL,
         .name = "Triplanar Normal",
         .category = GRAPH_CATEGORY_TEXTURE,
         .description = "Projects a normal map along the three world axes",
         .inputs = {{"tex", PinType::TEXTURE}, {"scale", PinType::FLOAT, 1.0f}, {"sharpness", PinType::FLOAT, 4.0f}},
         .outputs = {{"out", PinType::VEC3}},
         .glslTemplate = "triplanarNormal(u_textures[nonuniformEXT({tex})], {$worldPos}, {$worldNormal}, {scale}, "
                         "{sharpness})"});
}

static void s_registerMathNodes()
{
    s_registerMathNode("Add", "Adds two values", "{a} + {b}", {{"a"}, {"b"}},
                       {{GraphNodeType::ADD_FLOAT, PinType::FLOAT}, {GraphNodeType::ADD_INT, PinType::INT}, {GraphNodeType::ADD_VEC3, PinType::VEC3}});
    s_registerMathNode("Subtract", "Subtracts the second value from the first", "{a} - {b}", {{"a"}, {"b"}},
                       {{GraphNodeType::SUBTRACT_FLOAT, PinType::FLOAT},
                        {GraphNodeType::SUBTRACT_INT, PinType::INT},
                        {GraphNodeType::SUBTRACT_VEC3, PinType::VEC3}});
    s_registerMathNode("Multiply", "Multiplies two values", "{a} * {b}", {{"a", 1.0f}, {"b", 1.0f}},
                       {{GraphNodeType::MULTIPLY_FLOAT, PinType::FLOAT},
                        {GraphNodeType::MULTIPLY_INT, PinType::INT},
                        {GraphNodeType::MULTIPLY_VEC3, PinType::VEC3}});
    s_registerMathNode("Divide", "Divides the first value by the second", "{a} / {b}", {{"a", 1.0f}, {"b", 1.0f}},
                       {{GraphNodeType::DIVIDE_FLOAT, PinType::FLOAT},
                        {GraphNodeType::DIVIDE_INT, PinType::INT},
                        {GraphNodeType::DIVIDE_VEC3, PinType::VEC3}});
    s_registerMathNode("Absolute", "A value without its sign", "abs({a})", {{"a"}},
                       {{GraphNodeType::ABS_FLOAT, PinType::FLOAT}, {GraphNodeType::ABS_INT, PinType::INT}, {GraphNodeType::ABS_VEC3, PinType::VEC3}});
    s_registerMathNode("Minimum", "The smaller of two values", "min({a}, {b})", {{"a"}, {"b"}},
                       {{GraphNodeType::MIN_FLOAT, PinType::FLOAT}, {GraphNodeType::MIN_INT, PinType::INT}, {GraphNodeType::MIN_VEC3, PinType::VEC3}});
    s_registerMathNode("Maximum", "The larger of two values", "max({a}, {b})", {{"a"}, {"b"}},
                       {{GraphNodeType::MAX_FLOAT, PinType::FLOAT}, {GraphNodeType::MAX_INT, PinType::INT}, {GraphNodeType::MAX_VEC3, PinType::VEC3}});
    s_registerMathNode("Clamp", "Keeps a value between two bounds", "clamp({x}, {min}, {max})", {{"x"}, {"min"}, {"max", 1.0f}},
                       {{GraphNodeType::CLAMP_FLOAT, PinType::FLOAT},
                        {GraphNodeType::CLAMP_INT, PinType::INT},
                        {GraphNodeType::CLAMP_VEC3, PinType::VEC3}});

    // Saturate, clamp to 0..1 with bounds built at the pin type
    const std::vector<GraphNodeType> saturateVariants = {GraphNodeType::SATURATE_FLOAT, GraphNodeType::SATURATE_VEC3};
    NodeRegistry::registerNode({.type = GraphNodeType::SATURATE_FLOAT,
                                .name = "Saturate",
                                .category = GRAPH_CATEGORY_MATH,
                                .description = "Keeps a value between zero and one",
                                .inputs = {{"a", PinType::FLOAT}},
                                .outputs = {{"out", PinType::FLOAT}},
                                .glslTemplate = "clamp({a}, float(0.0), float(1.0))",
                                .variantLabel = s_getVariantLabel(PinType::FLOAT),
                                .variants = saturateVariants});
    NodeRegistry::registerNode({.type = GraphNodeType::SATURATE_VEC3,
                                .name = "Saturate",
                                .category = GRAPH_CATEGORY_MATH,
                                .description = "Keeps a value between zero and one",
                                .inputs = {{"a", PinType::VEC3}},
                                .outputs = {{"out", PinType::VEC3}},
                                .glslTemplate = "clamp({a}, vec3(0.0), vec3(1.0))",
                                .variantLabel = s_getVariantLabel(PinType::VEC3),
                                .variants = saturateVariants});

    // Mix, t is always scalar
    const std::vector<GraphNodeType> mixVariants = {GraphNodeType::MIX_FLOAT, GraphNodeType::MIX_VEC3};
    NodeRegistry::registerNode({.type = GraphNodeType::MIX_FLOAT,
                                .name = "Mix",
                                .category = GRAPH_CATEGORY_MATH,
                                .description = "Blends between two values by a factor",
                                .inputs = {{"a", PinType::FLOAT}, {"b", PinType::FLOAT, 1.0f}, {"t", PinType::FLOAT, 0.5f}},
                                .outputs = {{"out", PinType::FLOAT}},
                                .glslTemplate = "mix({a}, {b}, {t})",
                                .variantLabel = s_getVariantLabel(PinType::FLOAT),
                                .variants = mixVariants});
    NodeRegistry::registerNode({.type = GraphNodeType::MIX_VEC3,
                                .name = "Mix",
                                .category = GRAPH_CATEGORY_MATH,
                                .description = "Blends between two values by a factor",
                                .inputs = {{"a", PinType::VEC3}, {"b", PinType::VEC3, 1.0f}, {"t", PinType::FLOAT, 0.5f}},
                                .outputs = {{"out", PinType::VEC3}},
                                .glslTemplate = "mix({a}, {b}, {t})",
                                .variantLabel = s_getVariantLabel(PinType::VEC3),
                                .variants = mixVariants});

    s_registerMathNode("Step", "Zero below an edge, one from it on", "step({edge}, {x})", {{"edge", 0.5f}, {"x"}},
                       {{GraphNodeType::STEP_FLOAT, PinType::FLOAT}, {GraphNodeType::STEP_VEC3, PinType::VEC3}});
    s_registerMathNode("Smoothstep", "Eases from zero to one between two edges", "smoothstep({edge0}, {edge1}, {x})",
                       {{"edge0"}, {"edge1", 1.0f}, {"x"}},
                       {{GraphNodeType::SMOOTHSTEP_FLOAT, PinType::FLOAT}, {GraphNodeType::SMOOTHSTEP_VEC3, PinType::VEC3}});
    s_registerMathNode("Fract", "The part of a value after the decimal point", "fract({a})", {{"a"}},
                       {{GraphNodeType::FRACT_FLOAT, PinType::FLOAT}, {GraphNodeType::FRACT_VEC3, PinType::VEC3}});
    s_registerMathNode("Power", "Raises a value to a power", "pow({a}, {b})", {{"a", 1.0f}, {"b", 1.0f}},
                       {{GraphNodeType::POWER_FLOAT, PinType::FLOAT}, {GraphNodeType::POWER_VEC3, PinType::VEC3}});
    s_registerMathNode("Square Root", "The square root of a value", "sqrt({a})", {{"a", 1.0f}},
                       {{GraphNodeType::SQRT_FLOAT, PinType::FLOAT}, {GraphNodeType::SQRT_VEC3, PinType::VEC3}});
    s_registerMathNode("Sine", "The sine of an angle in radians", "sin({a})", {{"a"}},
                       {{GraphNodeType::SIN_FLOAT, PinType::FLOAT}, {GraphNodeType::SIN_VEC3, PinType::VEC3}});
    s_registerMathNode("Cosine", "The cosine of an angle in radians", "cos({a})", {{"a"}},
                       {{GraphNodeType::COS_FLOAT, PinType::FLOAT}, {GraphNodeType::COS_VEC3, PinType::VEC3}});

    NodeRegistry::registerNode(
        {.type = GraphNodeType::REMAP_FLOAT,
         .name = "Remap",
         .category = GRAPH_CATEGORY_MATH,
         .description = "Maps a value from one range onto another",
         .inputs = {{"x", PinType::FLOAT},
                    {"inMin", PinType::FLOAT},
                    {"inMax", PinType::FLOAT, 1.0f},
                    {"outMin", PinType::FLOAT},
                    {"outMax", PinType::FLOAT, 1.0f}},
         .outputs = {{"out", PinType::FLOAT}},
         .glslTemplate = "({outMin} + ({outMax} - {outMin}) * (({x} - {inMin}) / ({inMax} - {inMin})))"});
    NodeRegistry::registerNode({.type = GraphNodeType::DOT_VEC3,
                                .name = "Dot Product",
                                .category = GRAPH_CATEGORY_MATH,
                                .description = "How far two vectors point the same way",
                                .inputs = {{"a", PinType::VEC3}, {"b", PinType::VEC3}},
                                .outputs = {{"out", PinType::FLOAT}},
                                .glslTemplate = "dot({a}, {b})"});
    NodeRegistry::registerNode({.type = GraphNodeType::CROSS_VEC3,
                                .name = "Cross Product",
                                .category = GRAPH_CATEGORY_MATH,
                                .description = "The vector at right angles to two vectors",
                                .inputs = {{"a", PinType::VEC3}, {"b", PinType::VEC3}},
                                .outputs = {{"out", PinType::VEC3}},
                                .glslTemplate = "cross({a}, {b})"});
    NodeRegistry::registerNode({.type = GraphNodeType::NORMALIZE_VEC3,
                                .name = "Normalize",
                                .category = GRAPH_CATEGORY_MATH,
                                .description = "Scales a vector to length one",
                                .inputs = {{"a", PinType::VEC3, glm::vec3(0.0f, 0.0f, 1.0f)}},
                                .outputs = {{"out", PinType::VEC3}},
                                .glslTemplate = "normalize({a})"});
    NodeRegistry::registerNode({.type = GraphNodeType::LENGTH_VEC3,
                                .name = "Length",
                                .category = GRAPH_CATEGORY_MATH,
                                .description = "The length of a vector",
                                .inputs = {{"a", PinType::VEC3}},
                                .outputs = {{"out", PinType::FLOAT}},
                                .glslTemplate = "length({a})"});
    NodeRegistry::registerNode({.type = GraphNodeType::DISTANCE_VEC3,
                                .name = "Distance",
                                .category = GRAPH_CATEGORY_MATH,
                                .description = "The distance between two points",
                                .inputs = {{"a", PinType::VEC3}, {"b", PinType::VEC3}},
                                .outputs = {{"out", PinType::FLOAT}},
                                .glslTemplate = "distance({a}, {b})"});

    // Weight for mixing two layers by their own height maps, drives a MIX rather than blending itself
    NodeRegistry::registerNode({.type = GraphNodeType::HEIGHT_BLEND_WEIGHT,
                                .name = "Height Blend Weight",
                                .category = GRAPH_CATEGORY_MATH,
                                .description = "A mix factor that lets the higher of two surfaces show through",
                                .inputs = {{"heightA", PinType::FLOAT, 0.5f},
                                           {"heightB", PinType::FLOAT, 0.5f},
                                           {"t", PinType::FLOAT, 0.5f},
                                           {"sharpness", PinType::FLOAT, 0.1f}},
                                .outputs = {{"out", PinType::FLOAT}},
                                .glslTemplate = "heightBlendWeight({heightA}, {heightB}, {t}, {sharpness})"});
}

static void s_registerVectorNodes()
{
    // Combine, scalars packed into a vector
    NodeRegistry::registerNode({.type = GraphNodeType::COMBINE_VEC2,
                                .name = "Combine 2",
                                .category = GRAPH_CATEGORY_VECTOR,
                                .description = "Builds a vector from two numbers",
                                .inputs = {{"x", PinType::FLOAT}, {"y", PinType::FLOAT}},
                                .outputs = {{"out", PinType::VEC2}},
                                .glslTemplate = "vec2({x}, {y})"});
    NodeRegistry::registerNode({.type = GraphNodeType::COMBINE_VEC3,
                                .name = "Combine 3",
                                .category = GRAPH_CATEGORY_VECTOR,
                                .description = "Builds a vector from three numbers",
                                .inputs = {{"x", PinType::FLOAT}, {"y", PinType::FLOAT}, {"z", PinType::FLOAT}},
                                .outputs = {{"out", PinType::VEC3}},
                                .glslTemplate = "vec3({x}, {y}, {z})"});
    NodeRegistry::registerNode({.type = GraphNodeType::COMBINE_VEC4,
                                .name = "Combine 4",
                                .category = GRAPH_CATEGORY_VECTOR,
                                .description = "Builds a vector from four numbers",
                                .inputs = {{"x", PinType::FLOAT}, {"y", PinType::FLOAT}, {"z", PinType::FLOAT}, {"w", PinType::FLOAT}},
                                .outputs = {{"out", PinType::VEC4}},
                                .glslTemplate = "vec4({x}, {y}, {z}, {w})"});

    // Split, one output per component, each carries its own expression
    NodeRegistry::registerNode({.type = GraphNodeType::SPLIT_VEC2,
                                .name = "Split 2",
                                .category = GRAPH_CATEGORY_VECTOR,
                                .description = "Breaks a vector into its two numbers",
                                .inputs = {{"in", PinType::VEC2}},
                                .outputs = {{.name = "x", .type = PinType::FLOAT, .glslTemplate = "({in}).x"},
                                            {.name = "y", .type = PinType::FLOAT, .glslTemplate = "({in}).y"}}});
    NodeRegistry::registerNode({.type = GraphNodeType::SPLIT_VEC3,
                                .name = "Split 3",
                                .category = GRAPH_CATEGORY_VECTOR,
                                .description = "Breaks a vector into its three numbers",
                                .inputs = {{"in", PinType::VEC3}},
                                .outputs = {{.name = "x", .type = PinType::FLOAT, .glslTemplate = "({in}).x"},
                                            {.name = "y", .type = PinType::FLOAT, .glslTemplate = "({in}).y"},
                                            {.name = "z", .type = PinType::FLOAT, .glslTemplate = "({in}).z"}}});
    NodeRegistry::registerNode({.type = GraphNodeType::SPLIT_VEC4,
                                .name = "Split 4",
                                .category = GRAPH_CATEGORY_VECTOR,
                                .description = "Breaks a vector into its four numbers",
                                .inputs = {{"in", PinType::VEC4}},
                                .outputs = {{.name = "x", .type = PinType::FLOAT, .glslTemplate = "({in}).x"},
                                            {.name = "y", .type = PinType::FLOAT, .glslTemplate = "({in}).y"},
                                            {.name = "z", .type = PinType::FLOAT, .glslTemplate = "({in}).z"},
                                            {.name = "w", .type = PinType::FLOAT, .glslTemplate = "({in}).w"}}});

    // Normal map, unpacks a tangent space sample and rotates it into world space
    NodeRegistry::registerNode(
        {.type = GraphNodeType::NORMAL_MAP,
         .name = "Normal Map",
         .category = GRAPH_CATEGORY_VECTOR,
         .description = "Turns a sampled normal map into a normal",
         .inputs = {{"sample", PinType::VEC3, glm::vec3(0.5f, 0.5f, 1.0f)}},
         .outputs = {{"out", PinType::VEC3}},
         .glslTemplate = "normalize(mat3(normalize({$tangent}), normalize({$bitangent}), normalize({$worldNormal})) * "
                         "({sample} * 2.0 - 1.0))"});

    // Normal map reading only RG and reconstructing Z, valid for BC5 and plain tangent normal maps
    NodeRegistry::registerNode(
        {.type = GraphNodeType::NORMAL_MAP_RG,
         .name = "Normal Map (RG)",
         .category = GRAPH_CATEGORY_VECTOR,
         .description = "Turns the red and green of a sampled normal map into a normal",
         .inputs = {{"sample", PinType::VEC3, glm::vec3(0.5f, 0.5f, 1.0f)}},
         .outputs = {{"out", PinType::VEC3}},
         .glslTemplate = "normalize(mat3(normalize({$tangent}), normalize({$bitangent}), normalize({$worldNormal})) * "
                         "reconstructNormalZ(({sample}).xy))"});
}

static void s_registerColorNodes()
{
    NodeRegistry::registerNode({.type = GraphNodeType::LUMINANCE,
                                .name = "Luminance",
                                .category = GRAPH_CATEGORY_COLOR,
                                .description = "The perceived brightness of a color",
                                .inputs = {{"color", PinType::VEC3, 1.0f}},
                                .outputs = {{"out", PinType::FLOAT}},
                                .glslTemplate = "dot({color}, vec3(0.2126, 0.7152, 0.0722))"});
}

static void s_registerOutputNodes()
{
    NodeRegistry::registerNode(
        {.type = GraphNodeType::SURFACE_OUTPUT,
         .name = "PBR Surface",
         .category = GRAPH_CATEGORY_OUTPUT,
         .description = "The surface the material renders",
         .inputs = {{.name = "albedo",
                     .type = PinType::VEC3,
                     .defaultValue = PinValue(glm::vec3(1.0f)),
                     .min = PinValue(glm::vec3(0.0f)),
                     .max = PinValue(glm::vec3(1.0f))},
                    {.name = "normal", .type = PinType::VEC3},
                    {.name = "roughness", .type = PinType::FLOAT, .defaultValue = PinValue(0.5f), .min = PinValue(0.0f), .max = PinValue(1.0f)},
                    {.name = "metallic", .type = PinType::FLOAT, .defaultValue = PinValue(0.0f), .min = PinValue(0.0f), .max = PinValue(1.0f)},
                    {.name = "ao", .type = PinType::FLOAT, .defaultValue = PinValue(1.0f), .min = PinValue(0.0f), .max = PinValue(1.0f)},
                    {.name = "emission", .type = PinType::VEC4, .defaultValue = PinValue(glm::vec4(1.0f)), .min = PinValue(glm::vec4(0.0f))},
                    {.name = "emissiveStrength", .type = PinType::FLOAT, .defaultValue = PinValue(0.0f), .min = PinValue(0.0f)},
                    // Graph connections address pins by index, so a new channel is appended, never inserted
                    // Dielectric F0, already folded from OpenPBR's specular_weight and specular_ior. 0.04 is ior 1.5
                    {.name = "specular", .type = PinType::FLOAT, .defaultValue = PinValue(0.04f), .min = PinValue(0.0f), .max = PinValue(1.0f)},
                    // Surface height in 0..1, what layers blending into each other compare
                    {.name = "height", .type = PinType::FLOAT, .defaultValue = PinValue(0.5f), .min = PinValue(0.0f), .max = PinValue(1.0f)}}});
}

void NodeRegistry::registerBuiltins()
{
    if (s_builtinsRegistered) {
        return;
    }
    s_builtinsRegistered = true;

    s_registerInputNodes();
    s_registerTextureNodes();
    s_registerMathNodes();
    s_registerVectorNodes();
    s_registerColorNodes();
    s_registerOutputNodes();
}

} // namespace Rapture
