#include "assets/terrains/graph/CompiledTerrainGraph.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

using namespace Rapture;

static constexpr uint32_t OUTPUT_ID = 1;

static NodeGraph s_makeGraph(std::vector<GraphNode> nodes, std::vector<GraphConnection> connections)
{
    NodeGraph graph;
    graph.nodes = std::move(nodes);
    graph.nodes.push_back({.id = OUTPUT_ID, .type = TNT_OUTPUT});
    graph.connections = std::move(connections);
    graph.outputNodeId = OUTPUT_ID;
    return graph;
}

// bumpy enough that reading the wrong sample changes the result
static float s_getTestHeight(int32_t x, int32_t z)
{
    return 40.0f * std::sin(static_cast<float>(x) * 0.13f) +
           25.0f * std::cos(static_cast<float>(z) * 0.21f + static_cast<float>(x) * 0.05f);
}

static TerrainGraphSource s_makeSource()
{
    return {.readHeight = [](TerrainField &field) { field.fill(s_getTestHeight); },
            .readSurfaceLayerWeight =
                [](uint32_t layerId, TerrainField &field) {
                    field.fill([layerId](int32_t x, int32_t) { return layerId == 3 && x >= 0 ? 1.0f : 0.0f; });
                }};
}

static TerrainGraphResult s_run(const NodeGraph &graph, const TerrainRegion &region, float sampleSpacing = 1.0f)
{
    std::vector<GraphDiagnostic> errors;
    std::optional<CompiledTerrainGraph> compiled = CompiledTerrainGraph::compile(graph, sampleSpacing, errors);
    for (const GraphDiagnostic &error : errors) {
        ADD_FAILURE() << "node " << error.nodeId << ": " << error.message;
    }
    return compiled.has_value() ? compiled->evaluate(region, s_makeSource()) : TerrainGraphResult{};
}

static std::vector<GraphDiagnostic> s_getErrors(const NodeGraph &graph)
{
    std::vector<GraphDiagnostic> errors;
    EXPECT_FALSE(CompiledTerrainGraph::compile(graph, 1.0f, errors).has_value());
    return errors;
}

// warped ridges as height, a blurred slope of them broken up by noise as coverage
static NodeGraph s_makeMountainGraph()
{
    return s_makeGraph(
        {{.id = 2, .type = TNT_RIDGED_NOISE},
         {.id = 3, .type = TNT_PERLIN_NOISE},
         {.id = 4, .type = TNT_WARP},
         {.id = 5, .type = TNT_MULTIPLY, .inputValues = {std::nullopt, PinValue(300.0f)}},
         {.id = 6, .type = TNT_HEIGHT},
         {.id = 7, .type = TNT_ADD},
         {.id = 8, .type = TNT_SLOPE},
         {.id = 9, .type = TNT_BLUR, .settingValues = {PinValue(6.0f)}},
         {.id = 10, .type = TNT_RANGE, .inputValues = {std::nullopt, PinValue(30.0f), PinValue(90.0f), PinValue(20.0f)}},
         {.id = 11, .type = TNT_MULTIPLY}},
        {{2, 0, 4, 0},
         {3, 0, 4, 1},
         {3, 0, 4, 2},
         {4, 0, 5, 0},
         {5, 0, 7, 0},
         {6, 0, 7, 1},
         {7, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_HEIGHT},
         {7, 0, 8, 0},
         {8, 0, 9, 0},
         {9, 0, 10, 0},
         {10, 0, 11, 0},
         {3, 0, 11, 1},
         {11, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_COVERAGE}});
}

TEST(TerrainGraph, NeighbouringTilesMakeTheSameSharedBorder)
{
    static constexpr uint32_t QUADS = 64;
    const NodeGraph graph = s_makeMountainGraph();
    const TerrainGraphResult left = s_run(graph, {0, 0, QUADS + 1, QUADS + 1}, 0.75f);
    const TerrainGraphResult right = s_run(graph, {QUADS, 0, QUADS + 1, QUADS + 1}, 0.75f);
    const TerrainGraphResult below = s_run(graph, {0, QUADS, QUADS + 1, QUADS + 1}, 0.75f);
    ASSERT_TRUE(left.height.has_value() && right.height.has_value() && below.height.has_value());
    ASSERT_TRUE(left.coverage.has_value() && right.coverage.has_value() && below.coverage.has_value());

    const auto edge = static_cast<int32_t>(QUADS);
    float highestCoverage = 0.0f;
    for (int32_t i = 0; i <= edge; ++i) {
        EXPECT_EQ(left.height->getAt(edge, i), right.height->getAt(edge, i));
        EXPECT_EQ(left.coverage->getAt(edge, i), right.coverage->getAt(edge, i));
        EXPECT_EQ(left.height->getAt(i, edge), below.height->getAt(i, edge));
        EXPECT_EQ(left.coverage->getAt(i, edge), below.coverage->getAt(i, edge));
        highestCoverage = std::max(highestCoverage, left.coverage->getAt(edge, i));
    }
    EXPECT_GT(highestCoverage, 0.0f);
}

TEST(TerrainGraph, ASampleDoesNotDependOnTheRegionItIsMadeIn)
{
    const NodeGraph graph = s_makeMountainGraph();
    const TerrainGraphResult large = s_run(graph, {-20, -20, 90, 70});
    const TerrainGraphResult small = s_run(graph, {3, 5, 13, 7});
    ASSERT_TRUE(large.coverage.has_value() && small.coverage.has_value());
    for (int32_t z = 5; z < 12; ++z) {
        for (int32_t x = 3; x < 16; ++x) {
            EXPECT_EQ(large.height->getAt(x, z), small.height->getAt(x, z));
            EXPECT_EQ(large.coverage->getAt(x, z), small.coverage->getAt(x, z));
        }
    }
}

TEST(TerrainGraph, MakesOnlyTheChannelsThatAreWired)
{
    const NodeGraph graph = s_makeGraph({{.id = 2, .type = TNT_HEIGHT}}, {{2, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_HEIGHT}});
    const TerrainGraphResult result = s_run(graph, {0, 0, 4, 4});
    ASSERT_TRUE(result.height.has_value());
    EXPECT_FALSE(result.coverage.has_value());
    EXPECT_EQ(result.height->getAt(2, 3), s_getTestHeight(2, 3));
}

TEST(TerrainGraph, SlopeIsInDegreesWhateverTheSampleSpacing)
{
    // a height of one meter per meter along X
    const NodeGraph graph = s_makeGraph({{.id = 2, .type = TNT_POSITION}, {.id = 3, .type = TNT_SLOPE}},
                                        {{2, 0, 3, 0}, {3, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_HEIGHT}});
    for (float spacing : {0.5f, 1.0f, 4.0f}) {
        const TerrainGraphResult result = s_run(graph, {10, 10, 3, 3}, spacing);
        ASSERT_TRUE(result.height.has_value());
        EXPECT_NEAR(result.height->getAt(11, 11), 45.0f, 0.001f);
    }
}

TEST(TerrainGraph, RangeFadesOutsideItsBounds)
{
    const NodeGraph graph =
        s_makeGraph({{.id = 2, .type = TNT_POSITION},
                     {.id = 3, .type = TNT_RANGE, .inputValues = {std::nullopt, PinValue(10.0f), PinValue(20.0f), PinValue(4.0f)}}},
                    {{2, 0, 3, 0}, {3, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_COVERAGE}});
    const TerrainGraphResult result = s_run(graph, {0, 0, 30, 1});
    ASSERT_TRUE(result.coverage.has_value());
    EXPECT_FLOAT_EQ(result.coverage->getAt(5, 0), 0.0f);
    EXPECT_FLOAT_EQ(result.coverage->getAt(8, 0), 0.5f);
    EXPECT_FLOAT_EQ(result.coverage->getAt(10, 0), 1.0f);
    EXPECT_FLOAT_EQ(result.coverage->getAt(20, 0), 1.0f);
    EXPECT_FLOAT_EQ(result.coverage->getAt(22, 0), 0.5f);
    EXPECT_FLOAT_EQ(result.coverage->getAt(25, 0), 0.0f);
}

TEST(TerrainGraph, BlurSpreadsAMaterialPastItsEdge)
{
    const NodeGraph graph = s_makeGraph({{.id = 2, .type = TNT_SURFACE_LAYER_WEIGHT, .settingValues = {PinValue(3)}},
                                         {.id = 3, .type = TNT_BLUR, .settingValues = {PinValue(8.0f)}}},
                                        {{2, 0, 3, 0}, {3, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_COVERAGE}});
    const TerrainGraphResult result = s_run(graph, {-20, 0, 41, 1});
    ASSERT_TRUE(result.coverage.has_value());
    EXPECT_FLOAT_EQ(result.coverage->getAt(-9, 0), 0.0f);
    EXPECT_GT(result.coverage->getAt(-3, 0), 0.0f);
    EXPECT_LT(result.coverage->getAt(-3, 0), 0.5f);
    EXPECT_NEAR(result.coverage->getAt(9, 0), 1.0f, 0.0001f);
}

TEST(TerrainGraph, NoiseStaysBetweenZeroAndOneAndVaries)
{
    for (TerrainNodeType type : {TNT_PERLIN_NOISE, TNT_RIDGED_NOISE}) {
        const NodeGraph graph =
            s_makeGraph({{.id = 2, .type = type, .settingValues = {std::nullopt, std::nullopt, std::nullopt, PinValue(20.0f)}}},
                        {{2, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_HEIGHT}});
        const TerrainGraphResult result = s_run(graph, {-100, -100, 200, 200});
        ASSERT_TRUE(result.height.has_value());
        const auto [lowest, highest] = std::minmax_element(result.height->samples.begin(), result.height->samples.end());
        EXPECT_GE(*lowest, 0.0f);
        EXPECT_LE(*highest, 1.0f);
        EXPECT_GT(*highest - *lowest, 0.4f);
    }
}

TEST(TerrainGraph, ReachAddsUpAlongTheWires)
{
    NodeGraph graph = s_makeGraph({{.id = 2, .type = TNT_SLOPE},
                                   {.id = 3, .type = TNT_BLUR, .settingValues = {PinValue(8.0f)}},
                                   {.id = 4, .type = TNT_BLUR, .settingValues = {PinValue(5.0f)}}},
                                  {{2, 0, 3, 0}, {3, 0, 4, 0}, {4, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_COVERAGE}});
    std::vector<GraphDiagnostic> errors;
    EXPECT_EQ(CompiledTerrainGraph::compile(graph, 1.0f, errors)->getReach(), 14u);
    EXPECT_EQ(CompiledTerrainGraph::compile(graph, 2.0f, errors)->getReach(), 8u);
}

TEST(TerrainGraph, ParametersAreReadAndDeadNodesIgnored)
{
    NodeGraph graph = s_makeGraph({{.id = 2, .type = TNT_PARAMETER, .parameterId = 7}, {.id = 3, .type = INVALID_NODE_TYPE}},
                                  {{2, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_HEIGHT}});
    graph.parameters.push_back({.id = 7, .name = "Sea level", .defaultValue = PinValue(12.5f)});
    const TerrainGraphResult result = s_run(graph, {0, 0, 2, 2});
    ASSERT_TRUE(result.height.has_value());
    EXPECT_EQ(result.height->getAt(1, 1), 12.5f);
}

TEST(TerrainGraph, BrokenGraphsSayWhichNodeIsAtFault)
{
    NodeGraph noOutput;
    ASSERT_EQ(s_getErrors(noOutput).size(), 1u);

    const NodeGraph loop = s_makeGraph({{.id = 2, .type = TNT_ADD}, {.id = 3, .type = TNT_ADD}},
                                       {{2, 0, 3, 0}, {3, 0, 2, 0}, {3, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_HEIGHT}});
    EXPECT_FALSE(s_getErrors(loop).empty());

    const NodeGraph unknown = s_makeGraph({{.id = 2, .type = INVALID_NODE_TYPE}}, {{2, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_HEIGHT}});
    ASSERT_EQ(s_getErrors(unknown).size(), 1u);
    EXPECT_EQ(s_getErrors(unknown)[0].nodeId, 2u);

    const NodeGraph missingParameter =
        s_makeGraph({{.id = 2, .type = TNT_PARAMETER, .parameterId = 7}}, {{2, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_HEIGHT}});
    ASSERT_EQ(s_getErrors(missingParameter).size(), 1u);
    EXPECT_EQ(s_getErrors(missingParameter)[0].nodeId, 2u);
}

TEST(TerrainGraph, InvalidNumbersBecomeZeroBeforeTheNextNodeReadsThem)
{
    // infinity minus infinity is not a number
    const NodeGraph fromNodes = s_makeGraph(
        {{.id = 2, .type = TNT_POWER, .inputValues = {PinValue(1000.0f), PinValue(1000.0f)}},
         {.id = 3, .type = TNT_SUBTRACT},
         {.id = 4, .type = TNT_HEIGHT},
         {.id = 5, .type = TNT_WARP}},
        {{2, 0, 3, 0}, {2, 0, 3, 1}, {4, 0, 5, 0}, {3, 0, 5, 1}, {2, 0, 5, 2}, {5, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_HEIGHT}});
    const TerrainGraphResult warpedByNodes = s_run(fromNodes, {0, 0, 4, 4});
    ASSERT_TRUE(warpedByNodes.height.has_value());
    EXPECT_EQ(warpedByNodes.height->getAt(2, 3), s_getTestHeight(2, 3));

    const PinValue notANumber(std::numeric_limits<float>::quiet_NaN());
    const NodeGraph fromAuthoredValues = s_makeGraph(
        {{.id = 4, .type = TNT_HEIGHT},
         {.id = 5, .type = TNT_WARP, .inputValues = {std::nullopt, notANumber, notANumber}, .settingValues = {notANumber}}},
        {{4, 0, 5, 0}, {5, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_HEIGHT}});
    const TerrainGraphResult warpedByAuthoredValues = s_run(fromAuthoredValues, {0, 0, 4, 4});
    ASSERT_TRUE(warpedByAuthoredValues.height.has_value());
    EXPECT_EQ(warpedByAuthoredValues.height->getAt(2, 3), s_getTestHeight(2, 3));
}

TEST(TerrainGraph, RefusesToReadTooFar)
{
    std::vector<GraphNode> nodes = {{.id = 2, .type = TNT_HEIGHT}};
    std::vector<GraphConnection> connections;
    for (uint32_t id = 3; id < 9; ++id) {
        nodes.push_back({.id = id, .type = TNT_BLUR, .settingValues = {PinValue(256.0f)}});
        connections.push_back({id - 1, 0, id, 0});
    }
    connections.push_back({8, 0, OUTPUT_ID, TERRAIN_OUTPUT_PIN_HEIGHT});
    EXPECT_EQ(s_getErrors(s_makeGraph(nodes, connections)).size(), 1u);
}

TEST(TerrainGraph, SurvivesSavingAndLoading)
{
    const NodeSet &nodeSet = TerrainNodeRegistry::getNodeSet();
    const NodeGraph graph = s_makeMountainGraph();
    const std::optional<NodeGraph> loaded = NodeGraph::deserialize(graph.serialize(nodeSet), nodeSet);
    ASSERT_TRUE(loaded.has_value());
    const TerrainRegion region{0, 0, 9, 9};
    EXPECT_EQ(s_run(graph, region).height->samples, s_run(*loaded, region).height->samples);
}
