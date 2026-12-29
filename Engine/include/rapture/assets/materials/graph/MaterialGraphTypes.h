#ifndef RAPTURE__MATERIAL_GRAPH_TYPES_H
#define RAPTURE__MATERIAL_GRAPH_TYPES_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <rapture/graph/NodeSet.h>
#include <rapture/graph/PinTypes.h>

namespace Rapture {

/**
 * @brief Identifies a compiled material graph
 */
using GraphId = uint32_t;

/**
 * @brief A graph id that names no compiled graph
 */
constexpr GraphId INVALID_GRAPH_ID = UINT32_MAX;

/**
 * @brief Identifies a set of compiled graphs that one pipeline switches between
 */
using GraphSetId = uint32_t;

/**
 * @brief A graph set id that names no graph set
 */
constexpr GraphSetId INVALID_GRAPH_SET_ID = UINT32_MAX;

/**
 * @brief The node types of the material node set
 */
enum MaterialNodeType {
    MNT_NONE,

    MNT_POSITION,
    MNT_NORMAL,
    MNT_TANGENT,
    MNT_BITANGENT,
    MNT_TEXCOORD,

    MNT_CONSTANT_FLOAT,
    MNT_CONSTANT_INT,
    MNT_CONSTANT_VEC2,
    MNT_CONSTANT_VEC3,
    MNT_CONSTANT_VEC4,

    MNT_PARAMETER_FLOAT,
    MNT_PARAMETER_INT,
    MNT_PARAMETER_VEC2,
    MNT_PARAMETER_VEC3,
    MNT_PARAMETER_VEC4,
    MNT_PARAMETER_TEXTURE,

    MNT_TEXTURE_SAMPLE,
    MNT_IMAGE,
    MNT_TEXTURE_WHITE_NOISE,
    MNT_TEXTURE_PERLIN,
    MNT_TEXTURE_SIMPLEX,
    MNT_TEXTURE_RIDGED,

    MNT_ADD_FLOAT,
    MNT_ADD_VEC3,
    MNT_ADD_INT,

    MNT_SUBTRACT_FLOAT,
    MNT_SUBTRACT_VEC3,
    MNT_SUBTRACT_INT,

    MNT_MULTIPLY_FLOAT,
    MNT_MULTIPLY_VEC3,
    MNT_MULTIPLY_INT,

    MNT_DIVIDE_FLOAT,
    MNT_DIVIDE_VEC3,
    MNT_DIVIDE_INT,

    MNT_ABS_FLOAT,
    MNT_ABS_VEC3,
    MNT_ABS_INT,

    MNT_MIN_FLOAT,
    MNT_MIN_VEC3,
    MNT_MIN_INT,

    MNT_MAX_FLOAT,
    MNT_MAX_VEC3,
    MNT_MAX_INT,

    MNT_CLAMP_FLOAT,
    MNT_CLAMP_VEC3,
    MNT_CLAMP_INT,

    MNT_SATURATE_FLOAT,
    MNT_SATURATE_VEC3,

    MNT_MIX_FLOAT,
    MNT_MIX_VEC3,

    MNT_STEP_FLOAT,
    MNT_STEP_VEC3,

    MNT_SMOOTHSTEP_FLOAT,
    MNT_SMOOTHSTEP_VEC3,

    MNT_FRACT_FLOAT,
    MNT_FRACT_VEC3,

    MNT_POWER_FLOAT,
    MNT_POWER_VEC3,

    MNT_SQRT_FLOAT,
    MNT_SQRT_VEC3,

    MNT_SIN_FLOAT,
    MNT_SIN_VEC3,

    MNT_COS_FLOAT,
    MNT_COS_VEC3,

    MNT_DOT_VEC3,
    MNT_CROSS_VEC3,
    MNT_NORMALIZE_VEC3,
    MNT_LENGTH_VEC3,
    MNT_DISTANCE_VEC3,

    MNT_COMBINE_VEC2,
    MNT_COMBINE_VEC3,
    MNT_COMBINE_VEC4,

    MNT_SPLIT_VEC2,
    MNT_SPLIT_VEC3,
    MNT_SPLIT_VEC4,

    MNT_NORMAL_MAP,
    MNT_NORMAL_MAP_RG,
    MNT_LUMINANCE,
    MNT_REMAP_FLOAT,

    MNT_SLOPE,
    MNT_FACING_ANGLE,
    MNT_TRIPLANAR_SAMPLE,
    MNT_TRIPLANAR_NORMAL,
    MNT_HEIGHT_BLEND_WEIGHT,

    MNT_SURFACE_OUTPUT,
    MNT_COUNT
};

/**
 * @brief The families the material node set groups its nodes in
 */
enum MaterialNodeCategory {
    MNC_INPUT,
    MNC_TEXTURE,
    MNC_MATH,
    MNC_VECTOR,
    MNC_COLOR,
    MNC_OUTPUT,
    MNC_COUNT
};

/**
 * @brief Collect the {$name} domain input references in a template
 * @param templateStr The GLSL template to scan
 * @param out Appended with each referenced name, skipping ones already present
 */
void Graph_scanRequiredInputs(std::string_view templateStr, std::vector<std::string> &out);

/**
 * @brief GLSL scalar/vector type name for a pin type
 * @param type The pin type
 * @return The matching GLSL type keyword ("float", "vec2", "vec3", "vec4")
 */
const char *Graph_pinTypeGlsl(PinType type);

/**
 * @brief The node type that reads a parameter of a pin type
 * @param type The parameter's pin type
 * @return The parameter node type for it
 */
MaterialNodeType MaterialNode_parameterType(PinType type);

} // namespace Rapture

#endif // RAPTURE__MATERIAL_GRAPH_TYPES_H
