#include <rapture/assets/materials/graph/MaterialNodeRegistry.h>

#include <algorithm>
#include <unordered_map>
#include <utility>

#include <rapture/core/utils/rp_assert.h>

namespace Rapture {

static NodeSet s_nodeSet({"Input", "Texture", "Math", "Vector", "Color", "Output"});
static std::unordered_map<NodeTypeId, MaterialNodeGlsl> s_glslByType;
static bool s_builtinsRegistered = false;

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

MaterialNodeType MaterialNode_parameterType(PinType type)
{
    switch (type) {
    case PinType::FLOAT:
        return MNT_PARAMETER_FLOAT;
    case PinType::INT:
        return MNT_PARAMETER_INT;
    case PinType::VEC2:
        return MNT_PARAMETER_VEC2;
    case PinType::VEC3:
        return MNT_PARAMETER_VEC3;
    case PinType::VEC4:
        return MNT_PARAMETER_VEC4;
    case PinType::TEXTURE:
        return MNT_PARAMETER_TEXTURE;
    }
    return MNT_PARAMETER_FLOAT;
}

const NodeSet &MaterialNodeRegistry::getNodeSet()
{
    return s_nodeSet;
}

const MaterialNodeGlsl *MaterialNodeRegistry::findGlsl(NodeTypeId type)
{
    auto it = s_glslByType.find(type);
    return it == s_glslByType.end() ? nullptr : &it->second;
}

void MaterialNodeRegistry::registerNode(NodeDefinition definition, std::vector<std::string> outputExpressions,
                                        std::vector<std::string> suppliedInputs)
{
    RP_ASSERT(definition.parameter || outputExpressions.size() == definition.outputs.size(),
              "material node '{}' needs one GLSL expression per output", definition.name);

    for (size_t i = 0; i < definition.inputs.size(); ++i) {
        [[maybe_unused]] const bool hasExpression = i < suppliedInputs.size() && !suppliedInputs[i].empty();
        RP_ASSERT(definition.inputs[i].suppliedByNode == hasExpression,
                  "material node '{}' needs a GLSL expression for exactly the inputs it supplies", definition.name);
    }

    MaterialNodeGlsl glsl;
    for (const std::string &expression : outputExpressions) {
        Graph_scanRequiredInputs(expression, glsl.requiredInputs);
    }
    for (const std::string &expression : suppliedInputs) {
        Graph_scanRequiredInputs(expression, glsl.requiredInputs);
    }
    glsl.outputExpressions = std::move(outputExpressions);
    glsl.suppliedInputs = std::move(suppliedInputs);

    s_glslByType[definition.type] = std::move(glsl);
    s_nodeSet.registerNode(std::move(definition));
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
    MaterialNodeType type;
    std::string typeName;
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

static void s_registerMathNode(const std::string &name, const std::string &description, const std::string &glslExpression,
                               const std::vector<MathOperand> &operands, const std::vector<MathVariant> &variants)
{
    std::vector<NodeTypeId> variantTypes;
    if (variants.size() > 1) {
        for (const MathVariant &variant : variants) {
            variantTypes.push_back(variant.type);
        }
    }

    for (const MathVariant &variant : variants) {
        NodeDefinition def{.type = variant.type,
                           .typeName = variant.typeName,
                           .name = name,
                           .category = MNC_MATH,
                           .description = description,
                           .outputs = {{"out", variant.pinType}},
                           .variantLabel = s_getVariantLabel(variant.pinType),
                           .variants = variantTypes};
        for (const MathOperand &operand : operands) {
            const PinValue defaultValue =
                variant.pinType == PinType::INT ? PinValue(static_cast<int>(operand.defaultValue)) : PinValue(operand.defaultValue);
            def.inputs.push_back({.name = operand.name, .type = variant.pinType, .defaultValue = defaultValue});
        }
        MaterialNodeRegistry::registerNode(std::move(def), {glslExpression});
    }
}

static void s_registerConstantNode(MaterialNodeType type, const std::string &typeName, PinType pinType, const std::string &name,
                                   const std::string &description)
{
    MaterialNodeRegistry::registerNode({.type = type,
                                        .typeName = typeName,
                                        .name = name,
                                        .category = MNC_INPUT,
                                        .description = description,
                                        .inputs = {{"value", pinType}},
                                        .outputs = {{"out", pinType}},
                                        .constant = true},
                                       {"{value}"});
}

static void s_registerParameterNode(MaterialNodeType type, const std::string &typeName, PinType pinType, const std::string &name)
{
    MaterialNodeRegistry::registerNode({.type = type,
                                        .typeName = typeName,
                                        .name = name,
                                        .category = MNC_INPUT,
                                        .description = "The value of one of the graph's parameters",
                                        .outputs = {{"out", pinType}},
                                        .parameter = true});
}

static void s_registerInputNodes()
{
    s_registerConstantNode(MNT_CONSTANT_FLOAT, "CONSTANT_FLOAT", PinType::FLOAT, "Float", "A single number");
    s_registerConstantNode(MNT_CONSTANT_INT, "CONSTANT_INT", PinType::INT, "Integer", "A single whole number");
    s_registerConstantNode(MNT_CONSTANT_VEC2, "CONSTANT_VEC2", PinType::VEC2, "Vector 2", "Two numbers");
    s_registerConstantNode(MNT_CONSTANT_VEC3, "CONSTANT_VEC3", PinType::VEC3, "Vector 3", "Three numbers");
    s_registerConstantNode(MNT_CONSTANT_VEC4, "CONSTANT_VEC4", PinType::VEC4, "Vector 4", "Four numbers");

    s_registerParameterNode(MNT_PARAMETER_FLOAT, "PARAMETER_FLOAT", PinType::FLOAT, "Float Parameter");
    s_registerParameterNode(MNT_PARAMETER_INT, "PARAMETER_INT", PinType::INT, "Integer Parameter");
    s_registerParameterNode(MNT_PARAMETER_VEC2, "PARAMETER_VEC2", PinType::VEC2, "Vector 2 Parameter");
    s_registerParameterNode(MNT_PARAMETER_VEC3, "PARAMETER_VEC3", PinType::VEC3, "Vector 3 Parameter");
    s_registerParameterNode(MNT_PARAMETER_VEC4, "PARAMETER_VEC4", PinType::VEC4, "Vector 4 Parameter");
    s_registerParameterNode(MNT_PARAMETER_TEXTURE, "PARAMETER_TEXTURE", PinType::TEXTURE, "Texture Parameter");

    MaterialNodeRegistry::registerNode({.type = MNT_POSITION,
                                        .typeName = "POSITION",
                                        .name = "Position",
                                        .category = MNC_INPUT,
                                        .description = "The position of the shaded point",
                                        .outputs = {{"out", PinType::VEC3}}},
                                       {"{$worldPos}"});
    MaterialNodeRegistry::registerNode({.type = MNT_NORMAL,
                                        .typeName = "NORMAL",
                                        .name = "Normal",
                                        .category = MNC_INPUT,
                                        .description = "The surface normal at the shaded point",
                                        .outputs = {{"out", PinType::VEC3}}},
                                       {"{$worldNormal}"});
    MaterialNodeRegistry::registerNode({.type = MNT_TANGENT,
                                        .typeName = "TANGENT",
                                        .name = "Tangent",
                                        .category = MNC_INPUT,
                                        .description = "The surface tangent at the shaded point",
                                        .outputs = {{"out", PinType::VEC3}}},
                                       {"{$tangent}"});
    MaterialNodeRegistry::registerNode({.type = MNT_BITANGENT,
                                        .typeName = "BITANGENT",
                                        .name = "Bitangent",
                                        .category = MNC_INPUT,
                                        .description = "The surface bitangent at the shaded point",
                                        .outputs = {{"out", PinType::VEC3}}},
                                       {"{$bitangent}"});
    MaterialNodeRegistry::registerNode({.type = MNT_TEXCOORD,
                                        .typeName = "TEXCOORD",
                                        .name = "Texture Coordinate",
                                        .category = MNC_INPUT,
                                        .description = "The mesh's texture coordinate at the shaded point",
                                        .outputs = {{"UV", PinType::VEC2}}},
                                       {"{$uv}"});

    // Steepness and heading, pure functions of the normal, so any domain providing one supports them
    MaterialNodeRegistry::registerNode({.type = MNT_SLOPE,
                                        .typeName = "SLOPE",
                                        .name = "Slope",
                                        .category = MNC_INPUT,
                                        .description = "Zero where the surface faces up, one where it is vertical",
                                        .outputs = {{"out", PinType::FLOAT}}},
                                       {"(1.0 - normalize({$worldNormal}).y)"});
    MaterialNodeRegistry::registerNode({.type = MNT_FACING_ANGLE,
                                        .typeName = "FACING_ANGLE",
                                        .name = "Facing Angle",
                                        .category = MNC_INPUT,
                                        .description = "The compass direction the surface faces, zero to one around",
                                        .outputs = {{"out", PinType::FLOAT}}},
                                       {"horizontalFacingAngle({$worldNormal})"});
}

/**
 * @brief Register a node sampling the texture its settings pick or describe, at the mesh's texture coordinate unless wired
 */
static void s_registerOwnTextureNode(MaterialNodeType type, const std::string &typeName, const std::string &name,
                                     const std::string &description, std::vector<PinDef> settings)
{
    MaterialNodeRegistry::registerNode(
        {.type = type,
         .typeName = typeName,
         .name = name,
         .category = MNC_TEXTURE,
         .description = description,
         .inputs = {{.name = "UV", .type = PinType::VEC2, .suppliedByNode = true}},
         .outputs = {{"Color", PinType::VEC3}, {"Alpha", PinType::FLOAT}},
         .settings = std::move(settings)},
        {"texture(u_textures[nonuniformEXT({texture})], {UV}).rgb", "texture(u_textures[nonuniformEXT({texture})], {UV}).a"},
        {"{$uv}"});
}

static PinDef s_makeFloatSetting(const std::string &name, float defaultValue, float min, float max)
{
    return {.name = name, .type = PinType::FLOAT, .defaultValue = defaultValue, .min = PinValue(min), .max = PinValue(max)};
}

static PinDef s_makeIntSetting(const std::string &name, int defaultValue, int min, int max)
{
    return {.name = name, .type = PinType::INT, .defaultValue = defaultValue, .min = PinValue(min), .max = PinValue(max)};
}

/**
 * @brief The settings of layered noise, in the order its generators take them
 * @param shapeSettings The settings of one noise's own, placed before the seed
 */
static std::vector<PinDef> s_makeLayeredNoiseSettings(const std::vector<PinDef> &shapeSettings)
{
    std::vector<PinDef> settings = {s_makeIntSetting("Octaves", 4, 1, 8), s_makeFloatSetting("Persistence", 0.5f, 0.1f, 1.0f),
                                    s_makeFloatSetting("Lacunarity", 2.0f, 1.0f, 4.0f),
                                    s_makeFloatSetting("Scale", 4.0f, 0.5f, 32.0f)};
    settings.insert(settings.end(), shapeSettings.begin(), shapeSettings.end());
    settings.push_back(s_makeIntSetting("Seed", 42, 0, 65535));
    return settings;
}

static void s_registerTextureNodes()
{
    s_registerOwnTextureNode(MNT_IMAGE, "IMAGE", "Image", "A texture asset, read at a coordinate", {{"Texture", PinType::TEXTURE}});
    s_registerOwnTextureNode(MNT_TEXTURE_WHITE_NOISE, "TEXTURE_WHITE_NOISE", "White Noise", "A random value per texel",
                             {s_makeIntSetting("Seed", 42, 0, 65535)});
    s_registerOwnTextureNode(MNT_TEXTURE_PERLIN, "TEXTURE_PERLIN", "Perlin Noise", "Smooth gradient noise",
                             s_makeLayeredNoiseSettings({}));
    s_registerOwnTextureNode(MNT_TEXTURE_SIMPLEX, "TEXTURE_SIMPLEX", "Simplex Noise", "Smooth noise without a grid's direction",
                             s_makeLayeredNoiseSettings({}));
    s_registerOwnTextureNode(MNT_TEXTURE_RIDGED, "TEXTURE_RIDGED", "Ridged Noise", "Noise folded into sharp ridges",
                             s_makeLayeredNoiseSettings({s_makeFloatSetting("Ridge Sharpness", 2.0f, 0.1f, 4.0f),
                                                         s_makeFloatSetting("Amplitude", 1.0f, 0.1f, 5.0f)}));

    MaterialNodeRegistry::registerNode({.type = MNT_TEXTURE_SAMPLE,
                                        .typeName = "TEXTURE_SAMPLE",
                                        .name = "Texture Sample",
                                        .category = MNC_TEXTURE,
                                        .description = "Reads a texture at a coordinate",
                                        .inputs = {{"tex", PinType::TEXTURE}, {"uv", PinType::VEC2}},
                                        .outputs = {{"out", PinType::VEC4}}},
                                       {"texture(u_textures[nonuniformEXT({tex})], {uv})"});

    // Triplanar projection, reads world position instead of a uv and needs no tangent frame
    MaterialNodeRegistry::registerNode(
        {.type = MNT_TRIPLANAR_SAMPLE,
         .typeName = "TRIPLANAR_SAMPLE",
         .name = "Triplanar Sample",
         .category = MNC_TEXTURE,
         .description = "Projects a texture along the three world axes",
         .inputs = {{"tex", PinType::TEXTURE}, {"scale", PinType::FLOAT, 1.0f}, {"sharpness", PinType::FLOAT, 4.0f}},
         .outputs = {{"out", PinType::VEC4}}},
        {"triplanarSample(u_textures[nonuniformEXT({tex})], {$worldPos}, {$worldNormal}, {scale}, "
         "{sharpness})"});
    MaterialNodeRegistry::registerNode(
        {.type = MNT_TRIPLANAR_NORMAL,
         .typeName = "TRIPLANAR_NORMAL",
         .name = "Triplanar Normal",
         .category = MNC_TEXTURE,
         .description = "Projects a normal map along the three world axes",
         .inputs = {{"tex", PinType::TEXTURE}, {"scale", PinType::FLOAT, 1.0f}, {"sharpness", PinType::FLOAT, 4.0f}},
         .outputs = {{"out", PinType::VEC3}}},
        {"triplanarNormal(u_textures[nonuniformEXT({tex})], {$worldPos}, {$worldNormal}, {scale}, "
         "{sharpness})"});
}

static void s_registerMathNodes()
{
    s_registerMathNode("Add", "Adds two values", "{a} + {b}", {{"a"}, {"b"}},
                       {{MNT_ADD_FLOAT, "ADD_FLOAT", PinType::FLOAT},
                        {MNT_ADD_INT, "ADD_INT", PinType::INT},
                        {MNT_ADD_VEC3, "ADD_VEC3", PinType::VEC3}});
    s_registerMathNode("Subtract", "Subtracts the second value from the first", "{a} - {b}", {{"a"}, {"b"}},
                       {{MNT_SUBTRACT_FLOAT, "SUBTRACT_FLOAT", PinType::FLOAT},
                        {MNT_SUBTRACT_INT, "SUBTRACT_INT", PinType::INT},
                        {MNT_SUBTRACT_VEC3, "SUBTRACT_VEC3", PinType::VEC3}});
    s_registerMathNode("Multiply", "Multiplies two values", "{a} * {b}", {{"a", 1.0f}, {"b", 1.0f}},
                       {{MNT_MULTIPLY_FLOAT, "MULTIPLY_FLOAT", PinType::FLOAT},
                        {MNT_MULTIPLY_INT, "MULTIPLY_INT", PinType::INT},
                        {MNT_MULTIPLY_VEC3, "MULTIPLY_VEC3", PinType::VEC3}});
    s_registerMathNode("Divide", "Divides the first value by the second", "{a} / {b}", {{"a", 1.0f}, {"b", 1.0f}},
                       {{MNT_DIVIDE_FLOAT, "DIVIDE_FLOAT", PinType::FLOAT},
                        {MNT_DIVIDE_INT, "DIVIDE_INT", PinType::INT},
                        {MNT_DIVIDE_VEC3, "DIVIDE_VEC3", PinType::VEC3}});
    s_registerMathNode("Absolute", "A value without its sign", "abs({a})", {{"a"}},
                       {{MNT_ABS_FLOAT, "ABS_FLOAT", PinType::FLOAT},
                        {MNT_ABS_INT, "ABS_INT", PinType::INT},
                        {MNT_ABS_VEC3, "ABS_VEC3", PinType::VEC3}});
    s_registerMathNode("Minimum", "The smaller of two values", "min({a}, {b})", {{"a"}, {"b"}},
                       {{MNT_MIN_FLOAT, "MIN_FLOAT", PinType::FLOAT},
                        {MNT_MIN_INT, "MIN_INT", PinType::INT},
                        {MNT_MIN_VEC3, "MIN_VEC3", PinType::VEC3}});
    s_registerMathNode("Maximum", "The larger of two values", "max({a}, {b})", {{"a"}, {"b"}},
                       {{MNT_MAX_FLOAT, "MAX_FLOAT", PinType::FLOAT},
                        {MNT_MAX_INT, "MAX_INT", PinType::INT},
                        {MNT_MAX_VEC3, "MAX_VEC3", PinType::VEC3}});
    s_registerMathNode("Clamp", "Keeps a value between two bounds", "clamp({x}, {min}, {max})", {{"x"}, {"min"}, {"max", 1.0f}},
                       {{MNT_CLAMP_FLOAT, "CLAMP_FLOAT", PinType::FLOAT},
                        {MNT_CLAMP_INT, "CLAMP_INT", PinType::INT},
                        {MNT_CLAMP_VEC3, "CLAMP_VEC3", PinType::VEC3}});

    // Saturate, clamp to 0..1 with bounds built at the pin type
    const std::vector<NodeTypeId> saturateVariants = {MNT_SATURATE_FLOAT, MNT_SATURATE_VEC3};
    MaterialNodeRegistry::registerNode({.type = MNT_SATURATE_FLOAT,
                                        .typeName = "SATURATE_FLOAT",
                                        .name = "Saturate",
                                        .category = MNC_MATH,
                                        .description = "Keeps a value between zero and one",
                                        .inputs = {{"a", PinType::FLOAT}},
                                        .outputs = {{"out", PinType::FLOAT}},
                                        .variantLabel = s_getVariantLabel(PinType::FLOAT),
                                        .variants = saturateVariants},
                                       {"clamp({a}, float(0.0), float(1.0))"});
    MaterialNodeRegistry::registerNode({.type = MNT_SATURATE_VEC3,
                                        .typeName = "SATURATE_VEC3",
                                        .name = "Saturate",
                                        .category = MNC_MATH,
                                        .description = "Keeps a value between zero and one",
                                        .inputs = {{"a", PinType::VEC3}},
                                        .outputs = {{"out", PinType::VEC3}},
                                        .variantLabel = s_getVariantLabel(PinType::VEC3),
                                        .variants = saturateVariants},
                                       {"clamp({a}, vec3(0.0), vec3(1.0))"});

    // Mix, t is always scalar
    const std::vector<NodeTypeId> mixVariants = {MNT_MIX_FLOAT, MNT_MIX_VEC3};
    MaterialNodeRegistry::registerNode({.type = MNT_MIX_FLOAT,
                                        .typeName = "MIX_FLOAT",
                                        .name = "Mix",
                                        .category = MNC_MATH,
                                        .description = "Blends between two values by a factor",
                                        .inputs = {{"a", PinType::FLOAT}, {"b", PinType::FLOAT, 1.0f}, {"t", PinType::FLOAT, 0.5f}},
                                        .outputs = {{"out", PinType::FLOAT}},
                                        .variantLabel = s_getVariantLabel(PinType::FLOAT),
                                        .variants = mixVariants},
                                       {"mix({a}, {b}, {t})"});
    MaterialNodeRegistry::registerNode({.type = MNT_MIX_VEC3,
                                        .typeName = "MIX_VEC3",
                                        .name = "Mix",
                                        .category = MNC_MATH,
                                        .description = "Blends between two values by a factor",
                                        .inputs = {{"a", PinType::VEC3}, {"b", PinType::VEC3, 1.0f}, {"t", PinType::FLOAT, 0.5f}},
                                        .outputs = {{"out", PinType::VEC3}},
                                        .variantLabel = s_getVariantLabel(PinType::VEC3),
                                        .variants = mixVariants},
                                       {"mix({a}, {b}, {t})"});

    s_registerMathNode("Step", "Zero below an edge, one from it on", "step({edge}, {x})", {{"edge", 0.5f}, {"x"}},
                       {{MNT_STEP_FLOAT, "STEP_FLOAT", PinType::FLOAT}, {MNT_STEP_VEC3, "STEP_VEC3", PinType::VEC3}});
    s_registerMathNode(
        "Smoothstep", "Eases from zero to one between two edges", "smoothstep({edge0}, {edge1}, {x})",
        {{"edge0"}, {"edge1", 1.0f}, {"x"}},
        {{MNT_SMOOTHSTEP_FLOAT, "SMOOTHSTEP_FLOAT", PinType::FLOAT}, {MNT_SMOOTHSTEP_VEC3, "SMOOTHSTEP_VEC3", PinType::VEC3}});
    s_registerMathNode("Fract", "The part of a value after the decimal point", "fract({a})", {{"a"}},
                       {{MNT_FRACT_FLOAT, "FRACT_FLOAT", PinType::FLOAT}, {MNT_FRACT_VEC3, "FRACT_VEC3", PinType::VEC3}});
    s_registerMathNode("Power", "Raises a value to a power", "pow({a}, {b})", {{"a", 1.0f}, {"b", 1.0f}},
                       {{MNT_POWER_FLOAT, "POWER_FLOAT", PinType::FLOAT}, {MNT_POWER_VEC3, "POWER_VEC3", PinType::VEC3}});
    s_registerMathNode("Square Root", "The square root of a value", "sqrt({a})", {{"a", 1.0f}},
                       {{MNT_SQRT_FLOAT, "SQRT_FLOAT", PinType::FLOAT}, {MNT_SQRT_VEC3, "SQRT_VEC3", PinType::VEC3}});
    s_registerMathNode("Sine", "The sine of an angle in radians", "sin({a})", {{"a"}},
                       {{MNT_SIN_FLOAT, "SIN_FLOAT", PinType::FLOAT}, {MNT_SIN_VEC3, "SIN_VEC3", PinType::VEC3}});
    s_registerMathNode("Cosine", "The cosine of an angle in radians", "cos({a})", {{"a"}},
                       {{MNT_COS_FLOAT, "COS_FLOAT", PinType::FLOAT}, {MNT_COS_VEC3, "COS_VEC3", PinType::VEC3}});

    MaterialNodeRegistry::registerNode({.type = MNT_REMAP_FLOAT,
                                        .typeName = "REMAP_FLOAT",
                                        .name = "Remap",
                                        .category = MNC_MATH,
                                        .description = "Maps a value from one range onto another",
                                        .inputs = {{"x", PinType::FLOAT},
                                                   {"inMin", PinType::FLOAT},
                                                   {"inMax", PinType::FLOAT, 1.0f},
                                                   {"outMin", PinType::FLOAT},
                                                   {"outMax", PinType::FLOAT, 1.0f}},
                                        .outputs = {{"out", PinType::FLOAT}}},
                                       {"({outMin} + ({outMax} - {outMin}) * (({x} - {inMin}) / ({inMax} - {inMin})))"});
    MaterialNodeRegistry::registerNode({.type = MNT_DOT_VEC3,
                                        .typeName = "DOT_VEC3",
                                        .name = "Dot Product",
                                        .category = MNC_MATH,
                                        .description = "How far two vectors point the same way",
                                        .inputs = {{"a", PinType::VEC3}, {"b", PinType::VEC3}},
                                        .outputs = {{"out", PinType::FLOAT}}},
                                       {"dot({a}, {b})"});
    MaterialNodeRegistry::registerNode({.type = MNT_CROSS_VEC3,
                                        .typeName = "CROSS_VEC3",
                                        .name = "Cross Product",
                                        .category = MNC_MATH,
                                        .description = "The vector at right angles to two vectors",
                                        .inputs = {{"a", PinType::VEC3}, {"b", PinType::VEC3}},
                                        .outputs = {{"out", PinType::VEC3}}},
                                       {"cross({a}, {b})"});
    MaterialNodeRegistry::registerNode({.type = MNT_NORMALIZE_VEC3,
                                        .typeName = "NORMALIZE_VEC3",
                                        .name = "Normalize",
                                        .category = MNC_MATH,
                                        .description = "Scales a vector to length one",
                                        .inputs = {{"a", PinType::VEC3, glm::vec3(0.0f, 0.0f, 1.0f)}},
                                        .outputs = {{"out", PinType::VEC3}}},
                                       {"normalize({a})"});
    MaterialNodeRegistry::registerNode({.type = MNT_LENGTH_VEC3,
                                        .typeName = "LENGTH_VEC3",
                                        .name = "Length",
                                        .category = MNC_MATH,
                                        .description = "The length of a vector",
                                        .inputs = {{"a", PinType::VEC3}},
                                        .outputs = {{"out", PinType::FLOAT}}},
                                       {"length({a})"});
    MaterialNodeRegistry::registerNode({.type = MNT_DISTANCE_VEC3,
                                        .typeName = "DISTANCE_VEC3",
                                        .name = "Distance",
                                        .category = MNC_MATH,
                                        .description = "The distance between two points",
                                        .inputs = {{"a", PinType::VEC3}, {"b", PinType::VEC3}},
                                        .outputs = {{"out", PinType::FLOAT}}},
                                       {"distance({a}, {b})"});

    // Weight for mixing two layers by their own height maps, drives a MIX rather than blending itself
    MaterialNodeRegistry::registerNode({.type = MNT_HEIGHT_BLEND_WEIGHT,
                                        .typeName = "HEIGHT_BLEND_WEIGHT",
                                        .name = "Height Blend Weight",
                                        .category = MNC_MATH,
                                        .description = "A mix factor that lets the higher of two surfaces show through",
                                        .inputs = {{"heightA", PinType::FLOAT, 0.5f},
                                                   {"heightB", PinType::FLOAT, 0.5f},
                                                   {"t", PinType::FLOAT, 0.5f},
                                                   {"sharpness", PinType::FLOAT, 0.1f}},
                                        .outputs = {{"out", PinType::FLOAT}}},
                                       {"heightBlendWeight({heightA}, {heightB}, {t}, {sharpness})"});
}

static void s_registerVectorNodes()
{
    // Combine, scalars packed into a vector
    MaterialNodeRegistry::registerNode({.type = MNT_COMBINE_VEC2,
                                        .typeName = "COMBINE_VEC2",
                                        .name = "Combine 2",
                                        .category = MNC_VECTOR,
                                        .description = "Builds a vector from two numbers",
                                        .inputs = {{"x", PinType::FLOAT}, {"y", PinType::FLOAT}},
                                        .outputs = {{"out", PinType::VEC2}}},
                                       {"vec2({x}, {y})"});
    MaterialNodeRegistry::registerNode({.type = MNT_COMBINE_VEC3,
                                        .typeName = "COMBINE_VEC3",
                                        .name = "Combine 3",
                                        .category = MNC_VECTOR,
                                        .description = "Builds a vector from three numbers",
                                        .inputs = {{"x", PinType::FLOAT}, {"y", PinType::FLOAT}, {"z", PinType::FLOAT}},
                                        .outputs = {{"out", PinType::VEC3}}},
                                       {"vec3({x}, {y}, {z})"});
    MaterialNodeRegistry::registerNode(
        {.type = MNT_COMBINE_VEC4,
         .typeName = "COMBINE_VEC4",
         .name = "Combine 4",
         .category = MNC_VECTOR,
         .description = "Builds a vector from four numbers",
         .inputs = {{"x", PinType::FLOAT}, {"y", PinType::FLOAT}, {"z", PinType::FLOAT}, {"w", PinType::FLOAT}},
         .outputs = {{"out", PinType::VEC4}}},
        {"vec4({x}, {y}, {z}, {w})"});

    // Split, one output per component, each carries its own expression
    MaterialNodeRegistry::registerNode({.type = MNT_SPLIT_VEC2,
                                        .typeName = "SPLIT_VEC2",
                                        .name = "Split 2",
                                        .category = MNC_VECTOR,
                                        .description = "Breaks a vector into its two numbers",
                                        .inputs = {{"in", PinType::VEC2}},
                                        .outputs = {{.name = "x", .type = PinType::FLOAT}, {.name = "y", .type = PinType::FLOAT}}},
                                       {"({in}).x", "({in}).y"});
    MaterialNodeRegistry::registerNode({.type = MNT_SPLIT_VEC3,
                                        .typeName = "SPLIT_VEC3",
                                        .name = "Split 3",
                                        .category = MNC_VECTOR,
                                        .description = "Breaks a vector into its three numbers",
                                        .inputs = {{"in", PinType::VEC3}},
                                        .outputs = {{.name = "x", .type = PinType::FLOAT},
                                                    {.name = "y", .type = PinType::FLOAT},
                                                    {.name = "z", .type = PinType::FLOAT}}},
                                       {"({in}).x", "({in}).y", "({in}).z"});
    MaterialNodeRegistry::registerNode({.type = MNT_SPLIT_VEC4,
                                        .typeName = "SPLIT_VEC4",
                                        .name = "Split 4",
                                        .category = MNC_VECTOR,
                                        .description = "Breaks a vector into its four numbers",
                                        .inputs = {{"in", PinType::VEC4}},
                                        .outputs = {{.name = "x", .type = PinType::FLOAT},
                                                    {.name = "y", .type = PinType::FLOAT},
                                                    {.name = "z", .type = PinType::FLOAT},
                                                    {.name = "w", .type = PinType::FLOAT}}},
                                       {"({in}).x", "({in}).y", "({in}).z", "({in}).w"});

    // Normal map, unpacks a tangent space sample and rotates it into world space
    MaterialNodeRegistry::registerNode(
        {.type = MNT_NORMAL_MAP,
         .typeName = "NORMAL_MAP",
         .name = "Normal Map",
         .category = MNC_VECTOR,
         .description = "Turns a sampled normal map into a normal",
         .inputs = {{"sample", PinType::VEC3, glm::vec3(0.5f, 0.5f, 1.0f)}},
         .outputs = {{"out", PinType::VEC3}}},
        {"normalize(mat3(normalize({$tangent}), normalize({$bitangent}), normalize({$worldNormal})) * "
         "({sample} * 2.0 - 1.0))"});

    // Normal map reading only RG and reconstructing Z, valid for BC5 and plain tangent normal maps
    MaterialNodeRegistry::registerNode(
        {.type = MNT_NORMAL_MAP_RG,
         .typeName = "NORMAL_MAP_RG",
         .name = "Normal Map (RG)",
         .category = MNC_VECTOR,
         .description = "Turns the red and green of a sampled normal map into a normal",
         .inputs = {{"sample", PinType::VEC3, glm::vec3(0.5f, 0.5f, 1.0f)}},
         .outputs = {{"out", PinType::VEC3}}},
        {"normalize(mat3(normalize({$tangent}), normalize({$bitangent}), normalize({$worldNormal})) * "
         "reconstructNormalZ(({sample}).xy))"});
}

static void s_registerColorNodes()
{
    MaterialNodeRegistry::registerNode({.type = MNT_LUMINANCE,
                                        .typeName = "LUMINANCE",
                                        .name = "Luminance",
                                        .category = MNC_COLOR,
                                        .description = "The perceived brightness of a color",
                                        .inputs = {{"color", PinType::VEC3, 1.0f}},
                                        .outputs = {{"out", PinType::FLOAT}}},
                                       {"dot({color}, vec3(0.2126, 0.7152, 0.0722))"});
}

static void s_registerOutputNodes()
{
    MaterialNodeRegistry::registerNode(
        {.type = MNT_SURFACE_OUTPUT,
         .typeName = "SURFACE_OUTPUT",
         .name = "PBR Surface",
         .category = MNC_OUTPUT,
         .description = "The surface the material renders",
         .inputs = {
             {.name = "albedo",
              .type = PinType::VEC3,
              .defaultValue = PinValue(glm::vec3(1.0f)),
              .min = PinValue(glm::vec3(0.0f)),
              .max = PinValue(glm::vec3(1.0f))},
             {.name = "normal", .type = PinType::VEC3},
             {.name = "roughness",
              .type = PinType::FLOAT,
              .defaultValue = PinValue(0.5f),
              .min = PinValue(0.0f),
              .max = PinValue(1.0f)},
             {.name = "metallic",
              .type = PinType::FLOAT,
              .defaultValue = PinValue(0.0f),
              .min = PinValue(0.0f),
              .max = PinValue(1.0f)},
             {.name = "ao", .type = PinType::FLOAT, .defaultValue = PinValue(1.0f), .min = PinValue(0.0f), .max = PinValue(1.0f)},
             {.name = "emission",
              .type = PinType::VEC4,
              .defaultValue = PinValue(glm::vec4(1.0f)),
              .min = PinValue(glm::vec4(0.0f))},
             {.name = "emissiveStrength", .type = PinType::FLOAT, .defaultValue = PinValue(0.0f), .min = PinValue(0.0f)},
             // Graph connections address pins by index, so a new channel is appended, never inserted
             // Dielectric F0, already folded from OpenPBR's specular_weight and specular_ior. 0.04 is ior 1.5
             {.name = "specular",
              .type = PinType::FLOAT,
              .defaultValue = PinValue(0.04f),
              .min = PinValue(0.0f),
              .max = PinValue(1.0f)},
             // Surface height in 0..1, what layers blending into each other compare
             {.name = "height",
              .type = PinType::FLOAT,
              .defaultValue = PinValue(0.5f),
              .min = PinValue(0.0f),
              .max = PinValue(1.0f)}}});
}

void MaterialNodeRegistry::registerBuiltins()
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
