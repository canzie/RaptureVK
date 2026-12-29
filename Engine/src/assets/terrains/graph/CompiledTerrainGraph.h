#ifndef RAPTURE__COMPILED_TERRAIN_GRAPH_H
#define RAPTURE__COMPILED_TERRAIN_GRAPH_H

#include "assets/terrains/graph/TerrainField.h"
#include "assets/terrains/graph/TerrainNodeCallbacks.h"

#include <rapture/assets/terrains/graph/TerrainNodeRegistry.h>
#include <rapture/graph/GraphDiagnostic.h>
#include <rapture/graph/NodeGraph.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Rapture {

/**
 * @brief How many samples past a region a terrain graph may read
 */
constexpr uint32_t MAX_TERRAIN_GRAPH_REACH = 1024;

/**
 * @brief What a terrain graph made for a region, a channel is empty when the graph does not make it
 */
struct TerrainGraphResult {
    std::optional<TerrainField> height;   ///< meters
    std::optional<TerrainField> coverage; ///< zero to one
};

/**
 * @brief A terrain graph ready to run on any region of a terrain
 *
 * A sample has the same result in every region that holds it.
 */
class CompiledTerrainGraph {
  public:
    /**
     * @brief Checks a graph and prepares it to run, nodes that do not lead to the output are ignored
     * @param graph The graph, its nodes from the terrain node set
     * @param sampleSpacing Meters between neighbouring samples of the terrain
     * @param diagnostics Receives why the graph can not run
     * @return The compiled graph, or empty if there were errors
     */
    static std::optional<CompiledTerrainGraph> compile(const NodeGraph &graph, float sampleSpacing,
                                                       std::vector<GraphDiagnostic> &diagnostics);

    /**
     * @brief Runs the graph, safe to call from several threads at once
     * @param region The samples to make
     * @param source The terrain the graph reads
     * @return What the graph made
     */
    TerrainGraphResult evaluate(const TerrainRegion &region, const TerrainGraphSource &source) const;

    /**
     * @brief How far a change to the terrain below can be felt
     * @return The distance in samples
     */
    uint32_t getReach() const { return m_reach; }

  private:
    enum class InputKind {
        NUMBER,
        STEP_OUTPUT,
        TERRAIN_HEIGHT,
    };

    struct StepInput {
        InputKind kind = InputKind::NUMBER;
        float number = 0.0f;
        uint32_t stepIndex = 0;
        uint32_t outputPin = 0;
    };

    struct Step {
        const TerrainNodeCallbacks *callbacks = nullptr;
        std::vector<StepInput> inputs;
        std::vector<PinValue> settings;
        uint32_t outputCount = 0;
        uint32_t reach = 0;                  ///< samples it reads past what it fills
        uint32_t border = 0;                 ///< samples it fills past the evaluated region
        std::vector<uint32_t> finishedSteps; ///< steps nothing reads after this one
    };

    class Compiler;

    explicit CompiledTerrainGraph(float sampleSpacing) : m_sampleSpacing(sampleSpacing) {}

    void runStep(const Step &step, const TerrainRegion &region, const TerrainGraphSource &source,
                 std::vector<std::vector<TerrainField>> &fieldsOfStep, std::vector<TerrainField> &outputs) const;

  private:
    float m_sampleSpacing;
    uint32_t m_reach = 0;
    std::vector<Step> m_steps; ///< every step comes after the ones it reads
    std::array<std::optional<StepInput>, TERRAIN_OUTPUT_PIN_COUNT> m_outputs;
};

} // namespace Rapture

#endif // RAPTURE__COMPILED_TERRAIN_GRAPH_H
