#include <rapture/assets/terrains/graph/TerrainNodeRegistry.h>

#include "assets/terrains/graph/TerrainNodeCallbacks.h"

#include <rapture/assets/terrains/Terrain.h>
#include <rapture/core/math/Noise.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Rapture {

/**
 * @brief The terrain node set and how each of its nodes runs
 */
struct TerrainNodeLibrary {
    NodeSet nodeSet{{"Input", "Noise", "Shape", "Filter", "Math", "Output"}};
    std::unordered_map<NodeTypeId, TerrainNodeCallbacks> callbacksOfType;

    TerrainNodeLibrary();

    void registerNode(NodeDefinition definition, const TerrainNodeCallbacks &callbacks = {});
    void registerInputNodes();
    void registerNoiseNodes();
    void registerShapeNodes();
    void registerFilterNodes();
    void registerMathNodes();
    void registerOutputNode();
};

static const TerrainNodeLibrary &s_getLibrary()
{
    static const TerrainNodeLibrary library;
    return library;
}

const NodeSet &TerrainNodeRegistry::getNodeSet()
{
    return s_getLibrary().nodeSet;
}

const TerrainNodeCallbacks *TerrainNodeCallbacks::find(NodeTypeId type)
{
    const auto &callbacksOfType = s_getLibrary().callbacksOfType;
    auto it = callbacksOfType.find(type);
    return it == callbacksOfType.end() ? nullptr : &it->second;
}

static uint32_t s_getSamplesAcross(float meters, float sampleSpacing)
{
    return static_cast<uint32_t>(std::ceil(meters / sampleSpacing));
}

static void s_evaluateSlope(const TerrainNodeInputs &inputs, std::span<TerrainField> outputs)
{
    const TerrainPinInput &height = inputs.pins[0];
    const float inverseDistance = 0.5f / inputs.sampleSpacing;
    outputs[0].fill([&](int32_t x, int32_t z) {
        const float riseX = (height.getAt(x + 1, z) - height.getAt(x - 1, z)) * inverseDistance;
        const float riseZ = (height.getAt(x, z + 1) - height.getAt(x, z - 1)) * inverseDistance;
        return std::atan(std::sqrt(riseX * riseX + riseZ * riseZ)) * (180.0f / std::numbers::pi_v<float>);
    });
}

static std::vector<PinDef> s_makeNoiseSettings()
{
    return {{.name = "Octaves", .type = PinType::INT, .defaultValue = 5, .min = PinValue(1), .max = PinValue(12)},
            {.name = "Persistence", .type = PinType::FLOAT, .defaultValue = 0.5f, .min = PinValue(0.0f), .max = PinValue(1.0f)},
            {.name = "Lacunarity", .type = PinType::FLOAT, .defaultValue = 2.0f, .min = PinValue(1.0f), .max = PinValue(4.0f)},
            {.name = "Feature Size", .type = PinType::FLOAT, .defaultValue = 200.0f, .min = PinValue(1.0f)},
            {.name = "Seed", .type = PinType::INT, .defaultValue = 42, .min = PinValue(0), .max = PinValue(65535)}};
}

static math::NoiseLayering s_getNoiseLayering(std::span<const PinValue> settings)
{
    return {.layerCount = settings[0].i, .persistence = settings[1].f, .lacunarity = settings[2].f};
}

/**
 * @brief Fills the output with a noise, read at each sample's position plus the offset wired into the node
 */
template <typename GetNoise>
static void s_fillWithNoise(const TerrainNodeInputs &inputs, std::span<TerrainField> outputs, const GetNoise &getNoise)
{
    const auto spacing = static_cast<double>(inputs.sampleSpacing);
    const auto featureSize = static_cast<double>(inputs.settings[3].f);
    const auto seed = static_cast<uint32_t>(inputs.settings[4].i);
    outputs[0].fill([&](int32_t x, int32_t z) {
        const double meterX = x * spacing + static_cast<double>(inputs.pins[0].getAt(x, z));
        const double meterZ = z * spacing + static_cast<double>(inputs.pins[1].getAt(x, z));
        return getNoise(meterX / featureSize, meterZ / featureSize, seed);
    });
}

static void s_evaluateRange(const TerrainNodeInputs &inputs, std::span<TerrainField> outputs)
{
    outputs[0].fill([pins = inputs.pins](int32_t x, int32_t z) {
        const float value = pins[0].getAt(x, z);
        const float low = pins[1].getAt(x, z);
        const float high = pins[2].getAt(x, z);
        const float softness = pins[3].getAt(x, z);
        const float distanceOutside = std::max(low - value, value - high);
        if (distanceOutside <= 0.0f) {
            return 1.0f;
        }
        return softness > 0.0f ? glm::smoothstep(0.0f, 1.0f, 1.0f - distanceOutside / softness) : 0.0f;
    });
}

static void s_evaluateRemap(const TerrainNodeInputs &inputs, std::span<TerrainField> outputs)
{
    outputs[0].fill([pins = inputs.pins](int32_t x, int32_t z) {
        const float fromMin = pins[1].getAt(x, z);
        const float fromSize = pins[2].getAt(x, z) - fromMin;
        const float toMin = pins[3].getAt(x, z);
        const float toMax = pins[4].getAt(x, z);
        const float t = fromSize != 0.0f ? std::clamp((pins[0].getAt(x, z) - fromMin) / fromSize, 0.0f, 1.0f) : 0.0f;
        return toMin + (toMax - toMin) * t;
    });
}

static uint32_t s_getBlurReach(std::span<const PinValue> settings, float sampleSpacing)
{
    return s_getSamplesAcross(settings[0].f, sampleSpacing);
}

/**
 * @brief The share each sample has in a blur, from the furthest on one side to the furthest on the other
 */
static std::vector<float> s_makeBlurWeights(float radius, float sampleSpacing, int32_t reach)
{
    std::vector<float> weights;
    weights.reserve(static_cast<size_t>(reach) * 2 + 1);
    const float sigma = radius * 0.5f;
    float sum = 0.0f;
    for (int32_t offset = -reach; offset <= reach; ++offset) {
        const float distance = static_cast<float>(offset) * sampleSpacing;
        weights.push_back(sigma > 0.0f ? std::exp(-0.5f * distance * distance / (sigma * sigma)) : 1.0f);
        sum += weights.back();
    }
    for (float &weight : weights) {
        weight /= sum;
    }
    return weights;
}

static void s_evaluateBlur(const TerrainNodeInputs &inputs, std::span<TerrainField> outputs)
{
    const TerrainPinInput &value = inputs.pins[0];
    TerrainField &output = outputs[0];
    const auto reach = static_cast<int32_t>(s_getBlurReach(inputs.settings, inputs.sampleSpacing));
    const std::vector<float> weights = s_makeBlurWeights(inputs.settings[0].f, inputs.sampleSpacing, reach);

    TerrainRegion rowsRegion = output.region;
    rowsRegion.z -= reach;
    rowsRegion.depth += 2 * static_cast<uint32_t>(reach);
    TerrainField blurredRows(rowsRegion);
    blurredRows.fill([&](int32_t x, int32_t z) {
        float sum = 0.0f;
        for (int32_t offset = -reach; offset <= reach; ++offset) {
            sum += weights[static_cast<size_t>(offset + reach)] * value.getAt(x + offset, z);
        }
        return sum;
    });
    output.fill([&](int32_t x, int32_t z) {
        float sum = 0.0f;
        for (int32_t offset = -reach; offset <= reach; ++offset) {
            sum += weights[static_cast<size_t>(offset + reach)] * blurredRows.getAt(x, z + offset);
        }
        return sum;
    });
}

static uint32_t s_getWarpReach(std::span<const PinValue> settings, float sampleSpacing)
{
    return s_getSamplesAcross(settings[0].f, sampleSpacing) + 1;
}

static void s_evaluateWarp(const TerrainNodeInputs &inputs, std::span<TerrainField> outputs)
{
    const TerrainPinInput &value = inputs.pins[0];
    const float strengthInSamples = inputs.settings[0].f / inputs.sampleSpacing;
    outputs[0].fill([&](int32_t x, int32_t z) {
        const float offsetX = std::clamp(inputs.pins[1].getAt(x, z), -1.0f, 1.0f) * strengthInSamples;
        const float offsetZ = std::clamp(inputs.pins[2].getAt(x, z), -1.0f, 1.0f) * strengthInSamples;
        const float floorX = std::floor(offsetX);
        const float floorZ = std::floor(offsetZ);
        const int32_t readX = x + static_cast<int32_t>(floorX);
        const int32_t readZ = z + static_cast<int32_t>(floorZ);
        const float near = std::lerp(value.getAt(readX, readZ), value.getAt(readX + 1, readZ), offsetX - floorX);
        const float far = std::lerp(value.getAt(readX, readZ + 1), value.getAt(readX + 1, readZ + 1), offsetX - floorX);
        return std::lerp(near, far, offsetZ - floorZ);
    });
}

TerrainNodeLibrary::TerrainNodeLibrary()
{
    registerInputNodes();
    registerNoiseNodes();
    registerShapeNodes();
    registerFilterNodes();
    registerMathNodes();
    registerOutputNode();
}

void TerrainNodeLibrary::registerNode(NodeDefinition definition, const TerrainNodeCallbacks &callbacks)
{
    if (callbacks.evaluate != nullptr) {
        callbacksOfType[definition.type] = callbacks;
    }
    nodeSet.registerNode(std::move(definition));
}

void TerrainNodeLibrary::registerInputNodes()
{
    registerNode({.type = TNT_CONSTANT,
                  .typeName = "CONSTANT",
                  .name = "Number",
                  .category = TNC_INPUT,
                  .description = "The same number everywhere",
                  .inputs = {{"value", PinType::FLOAT}},
                  .outputs = {{"out", PinType::FLOAT}},
                  .constant = true});
    registerNode({.type = TNT_PARAMETER,
                  .typeName = "PARAMETER",
                  .name = "Parameter",
                  .category = TNC_INPUT,
                  .description = "The value of one of the graph's parameters",
                  .outputs = {{"out", PinType::FLOAT}},
                  .parameter = true});
    registerNode({.type = TNT_HEIGHT,
                  .typeName = "HEIGHT",
                  .name = "Height",
                  .category = TNC_INPUT,
                  .description = "The height of the terrain below this layer, in meters",
                  .outputs = {{"out", PinType::FLOAT}}},
                 {.evaluate = [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                     inputs.source.readHeight(outputs[0]);
                 }});
    registerNode({.type = TNT_SLOPE,
                  .typeName = "SLOPE",
                  .name = "Slope",
                  .category = TNC_INPUT,
                  .description = "How steep a height is in degrees, the terrain below this layer unless one is wired",
                  .inputs = {{.name = "Height", .type = PinType::FLOAT, .suppliedByNode = true}},
                  .outputs = {{"out", PinType::FLOAT}}},
                 {.evaluate = s_evaluateSlope, .getReach = [](std::span<const PinValue>, float) { return 1u; }});
    registerNode({.type = TNT_POSITION,
                  .typeName = "POSITION",
                  .name = "Position",
                  .category = TNC_INPUT,
                  .description = "The distance from the terrain's origin, in meters",
                  .outputs = {{"X", PinType::FLOAT}, {"Z", PinType::FLOAT}}},
                 {.evaluate = [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                     const float spacing = inputs.sampleSpacing;
                     outputs[0].fill([spacing](int32_t x, int32_t) { return static_cast<float>(x) * spacing; });
                     outputs[1].fill([spacing](int32_t, int32_t z) { return static_cast<float>(z) * spacing; });
                 }});
    registerNode({.type = TNT_SURFACE_LAYER_WEIGHT,
                  .typeName = "SURFACE_LAYER_WEIGHT",
                  .name = "Material Weight",
                  .category = TNC_INPUT,
                  .description = "How much one of the terrain's materials covers the terrain below this layer, zero to one",
                  .outputs = {{"out", PinType::FLOAT}},
                  .settings = {{.name = "Material",
                                .type = PinType::INT,
                                .defaultValue = 0,
                                .min = PinValue(0),
                                .max = PinValue(static_cast<int>(TERRAIN_MAX_SURFACE_LAYERS) - 1)}}},
                 {.evaluate = [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                     inputs.source.readSurfaceLayerWeight(static_cast<uint32_t>(inputs.settings[0].i), outputs[0]);
                 }});
}

void TerrainNodeLibrary::registerNoiseNodes()
{
    const std::vector<PinDef> offsetInputs = {{"Offset X", PinType::FLOAT}, {"Offset Z", PinType::FLOAT}};
    registerNode({.type = TNT_PERLIN_NOISE,
                  .typeName = "PERLIN_NOISE",
                  .name = "Perlin Noise",
                  .category = TNC_NOISE,
                  .description = "Smooth hills from zero to one, the offsets move it in meters",
                  .inputs = offsetInputs,
                  .outputs = {{"out", PinType::FLOAT}},
                  .settings = s_makeNoiseSettings()},
                 {.evaluate = [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                     const math::NoiseLayering layering = s_getNoiseLayering(inputs.settings);
                     s_fillWithNoise(inputs, outputs, [&layering](double x, double z, uint32_t seed) {
                         return math::layeredPerlinNoise2D(x, z, layering, seed) * 0.5f + 0.5f;
                     });
                 }});

    std::vector<PinDef> ridgedSettings = s_makeNoiseSettings();
    ridgedSettings.push_back(
        {.name = "Ridge Sharpness", .type = PinType::FLOAT, .defaultValue = 2.0f, .min = PinValue(0.1f), .max = PinValue(8.0f)});
    registerNode({.type = TNT_RIDGED_NOISE,
                  .typeName = "RIDGED_NOISE",
                  .name = "Ridged Noise",
                  .category = TNC_NOISE,
                  .description = "Sharp mountain ridges from zero to one, the offsets move it in meters",
                  .inputs = offsetInputs,
                  .outputs = {{"out", PinType::FLOAT}},
                  .settings = std::move(ridgedSettings)},
                 {.evaluate = [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                     const math::NoiseLayering layering = s_getNoiseLayering(inputs.settings);
                     const float sharpness = inputs.settings[5].f;
                     s_fillWithNoise(inputs, outputs, [&layering, sharpness](double x, double z, uint32_t seed) {
                         return math::layeredRidgedNoise2D(x, z, sharpness, layering, seed);
                     });
                 }});
}

void TerrainNodeLibrary::registerShapeNodes()
{
    registerNode({.type = TNT_RANGE,
                  .typeName = "RANGE",
                  .name = "Range",
                  .category = TNC_SHAPE,
                  .description = "One between two bounds, fading to zero over the softness outside them",
                  .inputs = {{"Value", PinType::FLOAT},
                             {"Min", PinType::FLOAT, 0.0f},
                             {"Max", PinType::FLOAT, 1.0f},
                             {"Softness", PinType::FLOAT, 0.0f}},
                  .outputs = {{"out", PinType::FLOAT}}},
                 {.evaluate = s_evaluateRange});
    registerNode({.type = TNT_REMAP,
                  .typeName = "REMAP",
                  .name = "Remap",
                  .category = TNC_SHAPE,
                  .description = "Moves a value from one range to another, values outside the range stop at its ends",
                  .inputs = {{"Value", PinType::FLOAT},
                             {"From Min", PinType::FLOAT, 0.0f},
                             {"From Max", PinType::FLOAT, 1.0f},
                             {"To Min", PinType::FLOAT, 0.0f},
                             {"To Max", PinType::FLOAT, 1.0f}},
                  .outputs = {{"out", PinType::FLOAT}}},
                 {.evaluate = s_evaluateRemap});
}

void TerrainNodeLibrary::registerFilterNodes()
{
    registerNode(
        {.type = TNT_BLUR,
         .typeName = "BLUR",
         .name = "Blur",
         .category = TNC_FILTER,
         .description = "Averages a value with what is around it, the radius is in meters",
         .inputs = {{"Value", PinType::FLOAT}},
         .outputs = {{"out", PinType::FLOAT}},
         .settings =
             {{.name = "Radius", .type = PinType::FLOAT, .defaultValue = 8.0f, .min = PinValue(0.0f), .max = PinValue(256.0f)}}},
        {.evaluate = s_evaluateBlur, .getReach = s_getBlurReach});
    registerNode(
        {.type = TNT_WARP,
         .typeName = "WARP",
         .name = "Warp",
         .category = TNC_FILTER,
         .description = "Bends a value by reading it elsewhere, offsets of minus one to one move it by the strength in meters",
         .inputs = {{"Value", PinType::FLOAT}, {"Offset X", PinType::FLOAT}, {"Offset Z", PinType::FLOAT}},
         .outputs = {{"out", PinType::FLOAT}},
         .settings =
             {{.name = "Strength", .type = PinType::FLOAT, .defaultValue = 20.0f, .min = PinValue(0.0f), .max = PinValue(256.0f)}}},
        {.evaluate = s_evaluateWarp, .getReach = s_getWarpReach});
}

/**
 * @brief Runs a node whose result at a sample is an operation on its two inputs there
 */
template <typename Operation>
static void s_evaluateBinary(const TerrainNodeInputs &inputs, std::span<TerrainField> outputs, const Operation &operation)
{
    outputs[0].fill([&](int32_t x, int32_t z) { return operation(inputs.pins[0].getAt(x, z), inputs.pins[1].getAt(x, z)); });
}

void TerrainNodeLibrary::registerMathNodes()
{
    auto registerMathNode = [this](TerrainNodeType type, const std::string &typeName, const std::string &name,
                                   const std::string &description, std::vector<PinDef> inputs,
                                   void (*evaluate)(const TerrainNodeInputs &, std::span<TerrainField>)) {
        registerNode({.type = type,
                      .typeName = typeName,
                      .name = name,
                      .category = TNC_MATH,
                      .description = description,
                      .inputs = std::move(inputs),
                      .outputs = {{"out", PinType::FLOAT}}},
                     {.evaluate = evaluate});
    };
    const std::vector<PinDef> sumInputs = {{"a", PinType::FLOAT}, {"b", PinType::FLOAT}};
    const std::vector<PinDef> productInputs = {{"a", PinType::FLOAT, 1.0f}, {"b", PinType::FLOAT, 1.0f}};

    registerMathNode(TNT_ADD, "ADD", "Add", "Adds two values", sumInputs,
                     [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                         s_evaluateBinary(inputs, outputs, [](float a, float b) { return a + b; });
                     });
    registerMathNode(TNT_SUBTRACT, "SUBTRACT", "Subtract", "Subtracts the second value from the first", sumInputs,
                     [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                         s_evaluateBinary(inputs, outputs, [](float a, float b) { return a - b; });
                     });
    registerMathNode(TNT_MULTIPLY, "MULTIPLY", "Multiply", "Multiplies two values", productInputs,
                     [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                         s_evaluateBinary(inputs, outputs, [](float a, float b) { return a * b; });
                     });
    registerMathNode(TNT_DIVIDE, "DIVIDE", "Divide", "Divides the first value by the second, zero where the second is zero",
                     productInputs, [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                         s_evaluateBinary(inputs, outputs, [](float a, float b) { return b != 0.0f ? a / b : 0.0f; });
                     });
    registerMathNode(TNT_MINIMUM, "MINIMUM", "Minimum", "The smaller of two values", sumInputs,
                     [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                         s_evaluateBinary(inputs, outputs, [](float a, float b) { return std::min(a, b); });
                     });
    registerMathNode(TNT_MAXIMUM, "MAXIMUM", "Maximum", "The larger of two values", sumInputs,
                     [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                         s_evaluateBinary(inputs, outputs, [](float a, float b) { return std::max(a, b); });
                     });
    registerMathNode(TNT_POWER, "POWER", "Power", "Raises a value to an exponent, values below zero count as zero",
                     {{"a", PinType::FLOAT}, {"Exponent", PinType::FLOAT, 2.0f}},
                     [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                         s_evaluateBinary(inputs, outputs,
                                          [](float a, float exponent) { return std::pow(std::max(a, 0.0f), exponent); });
                     });
    registerMathNode(TNT_MIX, "MIX", "Mix", "Blends between two values by a factor",
                     {{"a", PinType::FLOAT}, {"b", PinType::FLOAT, 1.0f}, {"t", PinType::FLOAT, 0.5f}},
                     [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                         outputs[0].fill([pins = inputs.pins](int32_t x, int32_t z) {
                             return std::lerp(pins[0].getAt(x, z), pins[1].getAt(x, z), pins[2].getAt(x, z));
                         });
                     });
    registerMathNode(TNT_INVERT, "INVERT", "Invert", "One minus a value", {{"a", PinType::FLOAT}},
                     [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                         outputs[0].fill([&value = inputs.pins[0]](int32_t x, int32_t z) { return 1.0f - value.getAt(x, z); });
                     });
    registerMathNode(TNT_ABSOLUTE, "ABSOLUTE", "Absolute", "A value without its sign", {{"a", PinType::FLOAT}},
                     [](const TerrainNodeInputs &inputs, std::span<TerrainField> outputs) {
                         outputs[0].fill([&value = inputs.pins[0]](int32_t x, int32_t z) { return std::abs(value.getAt(x, z)); });
                     });
}

void TerrainNodeLibrary::registerOutputNode()
{
    std::vector<PinDef> inputs(TERRAIN_OUTPUT_PIN_COUNT);
    inputs[TERRAIN_OUTPUT_PIN_HEIGHT] = {.name = "Height", .type = PinType::FLOAT, .suppliedByNode = true};
    inputs[TERRAIN_OUTPUT_PIN_COVERAGE] = {.name = "Coverage", .type = PinType::FLOAT, .suppliedByNode = true};
    registerNode(
        {.type = TNT_OUTPUT,
         .typeName = "OUTPUT",
         .name = "Terrain Output",
         .category = TNC_OUTPUT,
         .description = "The height in meters and the coverage from zero to one the graph makes, a pin left alone makes nothing",
         .inputs = std::move(inputs)});
}

} // namespace Rapture
