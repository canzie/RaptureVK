#include "assets/terrains/graph/CompiledTerrainGraph.h"

#include "graph/NodeGraphIndex.h"

#include <rapture/core/utils/rp_assert.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <utility>

namespace Rapture {

static float s_getFiniteOrZero(float value)
{
    return std::isfinite(value) ? value : 0.0f;
}

class CompiledTerrainGraph::Compiler {
  public:
    Compiler(const NodeGraph &graph, CompiledTerrainGraph &compiled, std::vector<GraphDiagnostic> &diagnostics)
        : m_graph(graph), m_index(graph, TerrainNodeRegistry::getNodeSet()), m_compiled(compiled), m_diagnostics(diagnostics)
    {
    }

    bool run()
    {
        const GraphNode *output = m_index.findNode(m_graph.outputNodeId);
        if (output == nullptr || output->type != TNT_OUTPUT) {
            addError(INVALID_GRAPH_NODE_ID, "graph has no output node");
            return false;
        }
        const std::optional<std::vector<uint32_t>> order = m_index.orderNodesFeeding(std::span(&output->id, 1));
        if (!order.has_value()) {
            addError(INVALID_GRAPH_NODE_ID, "graph contains a cycle");
            return false;
        }
        m_index.checkNodes(*order, m_diagnostics);
        if (GraphDiagnostic::containsError(m_diagnostics)) {
            return false;
        }
        m_index.checkParameterNodes(*order, m_diagnostics);
        if (GraphDiagnostic::containsError(m_diagnostics)) {
            return false;
        }

        for (uint32_t nodeId : *order) {
            if (runsAsStep(*m_index.findDefinition(nodeId))) {
                m_stepOfNode[nodeId] = static_cast<uint32_t>(m_nodeOfStep.size());
                m_nodeOfStep.push_back(nodeId);
                m_compiled.m_steps.push_back(makeStep(nodeId));
            }
        }
        connectOutputs(output->id);
        findFinishedSteps();
        return findBorders();
    }

  private:
    void addError(uint32_t nodeId, std::string message)
    {
        m_diagnostics.push_back({GraphDiagnosticLevel::ERROR, std::move(message), nodeId});
    }

    static bool runsAsStep(const NodeDefinition &definition)
    {
        return !definition.constant && !definition.parameter && definition.type != TNT_OUTPUT;
    }

    StepInput makeWiredInput(const GraphConnection &wire) const
    {
        const GraphNode &source = *m_index.findNode(wire.srcNode);
        const NodeDefinition &definition = *m_index.findDefinition(wire.srcNode);
        if (definition.constant) {
            return {.number = Graph_getAuthoredValue(source.inputValues, 0, definition.inputs[0]).f};
        }
        if (definition.parameter) {
            const GraphParameter &parameter = *m_graph.findParameter(source.parameterId);
            return {.number = Graph_clampPinValue(parameter.defaultValue, parameter.type, parameter.min, parameter.max).f};
        }
        return {.kind = InputKind::STEP_OUTPUT, .stepIndex = m_stepOfNode.at(wire.srcNode), .outputPin = wire.srcPin};
    }

    Step makeStep(uint32_t nodeId) const
    {
        const GraphNode &node = *m_index.findNode(nodeId);
        const NodeDefinition &definition = *m_index.findDefinition(nodeId);
        Step step;
        step.callbacks = TerrainNodeCallbacks::find(definition.type);
        RP_ASSERT(step.callbacks != nullptr, "terrain node '{}' has nothing to run", definition.name);
        step.outputCount = static_cast<uint32_t>(definition.outputs.size());

        for (uint32_t pin = 0; pin < definition.inputs.size(); ++pin) {
            if (const GraphConnection *wire = m_index.findWireInto(nodeId, pin); wire != nullptr) {
                step.inputs.push_back(makeWiredInput(*wire));
            } else if (definition.inputs[pin].suppliedByNode) {
                step.inputs.push_back({.kind = InputKind::TERRAIN_HEIGHT});
            } else {
                step.inputs.push_back({.number = Graph_getAuthoredValue(node.inputValues, pin, definition.inputs[pin]).f});
            }
        }
        for (size_t i = 0; i < definition.settings.size(); ++i) {
            step.settings.push_back(Graph_getAuthoredValue(node.settingValues, i, definition.settings[i]));
        }
        if (step.callbacks->getReach != nullptr) {
            step.reach = step.callbacks->getReach(step.settings, m_compiled.m_sampleSpacing);
        }
        return step;
    }

    void connectOutputs(uint32_t outputNodeId)
    {
        for (uint32_t pin = 0; pin < TERRAIN_OUTPUT_PIN_COUNT; ++pin) {
            if (const GraphConnection *wire = m_index.findWireInto(outputNodeId, pin); wire != nullptr) {
                m_compiled.m_outputs[pin] = makeWiredInput(*wire);
            }
        }
    }

    void findFinishedSteps()
    {
        std::vector<Step> &steps = m_compiled.m_steps;
        static constexpr uint32_t KEPT = std::numeric_limits<uint32_t>::max();
        std::vector<uint32_t> lastReader(steps.size(), 0);
        for (uint32_t i = 0; i < steps.size(); ++i) {
            for (const StepInput &input : steps[i].inputs) {
                if (input.kind == InputKind::STEP_OUTPUT) {
                    lastReader[input.stepIndex] = i;
                }
            }
        }
        for (const std::optional<StepInput> &output : m_compiled.m_outputs) {
            if (output.has_value() && output->kind == InputKind::STEP_OUTPUT) {
                lastReader[output->stepIndex] = KEPT;
            }
        }
        for (uint32_t i = 0; i < steps.size(); ++i) {
            if (lastReader[i] != KEPT) {
                steps[lastReader[i]].finishedSteps.push_back(i);
            }
        }
    }

    /**
     * @brief Works out how far past the evaluated region every step has to fill
     * @return False if the graph reads further than it may
     */
    bool findBorders()
    {
        std::vector<Step> &steps = m_compiled.m_steps;
        for (size_t i = steps.size(); i-- > 0;) {
            const uint32_t readBorder = steps[i].border + steps[i].reach;
            if (readBorder > MAX_TERRAIN_GRAPH_REACH) {
                addError(m_nodeOfStep[i], "the nodes up to here read more than " + std::to_string(MAX_TERRAIN_GRAPH_REACH) +
                                              " samples away, lower their radius or strength");
                return false;
            }
            m_compiled.m_reach = std::max(m_compiled.m_reach, readBorder);
            for (const StepInput &input : steps[i].inputs) {
                if (input.kind == InputKind::STEP_OUTPUT) {
                    steps[input.stepIndex].border = std::max(steps[input.stepIndex].border, readBorder);
                }
            }
        }
        return true;
    }

  private:
    const NodeGraph &m_graph;
    NodeGraphIndex m_index;
    CompiledTerrainGraph &m_compiled;
    std::vector<GraphDiagnostic> &m_diagnostics;
    std::unordered_map<uint32_t, uint32_t> m_stepOfNode;
    std::vector<uint32_t> m_nodeOfStep;
};

std::optional<CompiledTerrainGraph> CompiledTerrainGraph::compile(const NodeGraph &graph, float sampleSpacing,
                                                                  std::vector<GraphDiagnostic> &diagnostics)
{
    RP_ASSERT(sampleSpacing > 0.0f, "a terrain's sample spacing is above zero");
    diagnostics.clear();
    CompiledTerrainGraph compiled(sampleSpacing);
    if (!Compiler(graph, compiled, diagnostics).run()) {
        return std::nullopt;
    }
    return compiled;
}

void CompiledTerrainGraph::runStep(const Step &step, const TerrainRegion &region, const TerrainGraphSource &source,
                                   std::vector<std::vector<TerrainField>> &fieldsOfStep, std::vector<TerrainField> &outputs) const
{
    TerrainField terrainHeight;
    const bool readsTerrainHeight = std::any_of(step.inputs.begin(), step.inputs.end(),
                                                [](const StepInput &input) { return input.kind == InputKind::TERRAIN_HEIGHT; });
    if (readsTerrainHeight) {
        terrainHeight = TerrainField(region.getGrown(step.border + step.reach));
        source.readHeight(terrainHeight);
    }

    std::vector<TerrainPinInput> pins;
    pins.reserve(step.inputs.size());
    for (const StepInput &input : step.inputs) {
        switch (input.kind) {
        case InputKind::NUMBER:
            pins.emplace_back(input.number);
            break;
        case InputKind::STEP_OUTPUT:
            pins.emplace_back(fieldsOfStep[input.stepIndex][input.outputPin]);
            break;
        case InputKind::TERRAIN_HEIGHT:
            pins.emplace_back(terrainHeight);
            break;
        }
    }

    outputs.assign(step.outputCount, TerrainField(region.getGrown(step.border)));
    step.callbacks->evaluate({.pins = pins, .settings = step.settings, .source = source, .sampleSpacing = m_sampleSpacing},
                             outputs);
    for (TerrainField &output : outputs) {
        for (float &sample : output.samples) {
            sample = s_getFiniteOrZero(sample);
        }
    }
}

TerrainGraphResult CompiledTerrainGraph::evaluate(const TerrainRegion &region, const TerrainGraphSource &source) const
{
    std::vector<std::vector<TerrainField>> fieldsOfStep(m_steps.size());
    for (size_t i = 0; i < m_steps.size(); ++i) {
        runStep(m_steps[i], region, source, fieldsOfStep, fieldsOfStep[i]);
        for (uint32_t finishedStep : m_steps[i].finishedSteps) {
            fieldsOfStep[finishedStep].clear();
        }
    }

    auto makeChannel = [&](TerrainOutputPin pin, float min, float max) -> std::optional<TerrainField> {
        const std::optional<StepInput> &output = m_outputs[pin];
        if (!output.has_value()) {
            return std::nullopt;
        }
        const TerrainPinInput made = output->kind == InputKind::STEP_OUTPUT
                                         ? TerrainPinInput(fieldsOfStep[output->stepIndex][output->outputPin])
                                         : TerrainPinInput(output->number);
        TerrainField channel(region);
        channel.fill([&](int32_t x, int32_t z) { return std::clamp(made.getAt(x, z), min, max); });
        return channel;
    };

    static constexpr float ANY_HEIGHT = std::numeric_limits<float>::max();
    return {.height = makeChannel(TERRAIN_OUTPUT_PIN_HEIGHT, -ANY_HEIGHT, ANY_HEIGHT),
            .coverage = makeChannel(TERRAIN_OUTPUT_PIN_COVERAGE, 0.0f, 1.0f)};
}

} // namespace Rapture
