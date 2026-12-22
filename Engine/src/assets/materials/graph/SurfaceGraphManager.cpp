#include <rapture/assets/materials/graph/SurfaceGraphManager.h>

#include <algorithm>
#include <array>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

#include "assets/materials/MaterialPipelineManager.h"
#include <rapture/assets/materials/graph/GraphDomain.h>
#include <rapture/assets/materials/graph/MaterialGraphTypes.h>
#include <rapture/assets/materials/graph/NoiseNodeTexture.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/rp_assert.h>

namespace Rapture {

static void s_logDiagnostics(std::string_view graphName, const CompileResult &result)
{
    for (const auto &diagnostic : result.diagnostics) {
        std::string where = diagnostic.nodeId == UINT32_MAX ? "" : (" (node " + std::to_string(diagnostic.nodeId) + ")");
        switch (diagnostic.level) {
        case MaterialCompilerDiagnosticLevel::ERROR:
            RP_CORE_ERROR("Surface graph '{}': {}{}", graphName, diagnostic.message, where);
            break;
        case MaterialCompilerDiagnosticLevel::WARNING:
            RP_CORE_WARN("Surface graph '{}': {}{}", graphName, diagnostic.message, where);
            break;
        case MaterialCompilerDiagnosticLevel::INFO:
        case MaterialCompilerDiagnosticLevel::NONE:
            RP_CORE_INFO("Surface graph '{}': {}{}", graphName, diagnostic.message, where);
            break;
        }
    }
}

SurfaceGraphManager::SurfaceGraphManager(MaterialPipelineManager &pipelines) : m_pipelines(pipelines)
{
    GraphDomainRegistry::registerBuiltins();
}

std::vector<Ref<ATexture>> SurfaceGraphManager::generateNoiseTextures(const MaterialGraph &graph, CompileResult &result)
{
    std::vector<Ref<ATexture>> textures;
    for (GraphTextureSlot &slot : result.textureSlots) {
        if (slot.noiseNodeId == INVALID_GRAPH_NODE_ID) {
            continue;
        }
        const GraphNode *node = graph.findNode(slot.noiseNodeId);
        NoiseNodeTexture noise(node->type);
        if (!noise.generate(node->settingValues)) {
            RP_CORE_ERROR("Surface graph '{}' could not generate the noise of node {}", graph.name, node->id);
            continue;
        }
        Ref<ATexture> texture = noise.getTexture();
        slot.texture = texture.get()->handle();
        textures.push_back(std::move(texture));
    }
    return textures;
}

GraphId SurfaceGraphManager::registerGraph(const MaterialGraph &graph)
{
    CompileResult result = m_compiler.compile(graph);
    s_logDiagnostics(graph.name, result);

    if (!result.success) {
        return INVALID_GRAPH_ID;
    }
    std::vector<Ref<ATexture>> noiseTextures = generateNoiseTextures(graph, result);

    GraphId graphId = 0;
    {
        std::unique_lock lock(m_mutex);
        if (m_graphs.size() >= MAX_GRAPHS) {
            RP_CORE_ERROR("Cannot register surface graph '{}', all {} graph ids are taken", graph.name, MAX_GRAPHS);
            return INVALID_GRAPH_ID;
        }
        graphId = static_cast<GraphId>(m_graphs.size());
        result.graphId = graphId;
        m_graphs.push_back(std::move(result));
        m_noiseTextures.push_back(std::move(noiseTextures));
    }

    requestPipelines(graphId);
    return graphId;
}

bool SurfaceGraphManager::updateGraph(GraphId graphId, const MaterialGraph &graph)
{
    CompileResult result = m_compiler.compile(graph);
    s_logDiagnostics(graph.name, result);

    if (!result.success) {
        return false;
    }
    std::vector<Ref<ATexture>> noiseTextures = generateNoiseTextures(graph, result);

    {
        std::unique_lock lock(m_mutex);
        if (graphId >= m_graphs.size()) {
            RP_CORE_ERROR("Cannot update unknown graph id {}", graphId);
            return false;
        }
        result.graphId = graphId;
        m_graphs[graphId] = std::move(result);
        std::swap(m_noiseTextures[graphId], noiseTextures);
    }

    m_pipelines.retirePipelines(graphId);
    requestPipelines(graphId);

    // A set containing the graph runs its old function on instance data laid out for the new one
    std::vector<std::pair<GraphSetId, std::vector<GraphId>>> setsWithGraph;
    {
        std::shared_lock lock(m_mutex);
        for (GraphSetId graphSetId = 0; graphSetId < m_graphSets.size(); ++graphSetId) {
            const GraphSet &set = m_graphSets[graphSetId];
            if (set.alive && std::binary_search(set.graphIds.begin(), set.graphIds.end(), graphId)) {
                setsWithGraph.emplace_back(graphSetId, set.graphIds);
            }
        }
    }
    for (auto &[graphSetId, graphIds] : setsWithGraph) {
        m_pipelines.retireGraphSetPipelines(graphSetId);
        requestGraphSetPipelines(graphSetId, std::move(graphIds));
    }
    return true;
}

uint32_t SurfaceGraphManager::getGraphCount() const
{
    std::shared_lock lock(m_mutex);
    return static_cast<uint32_t>(m_graphs.size());
}

void SurfaceGraphManager::requestPipelines(GraphId graphId)
{
    GraphDomain domain = GD_SURFACE;
    {
        std::shared_lock lock(m_mutex);
        domain = m_graphs[graphId].domain;
    }
    std::array<std::string, GP_COUNT> surfaceSources;
    for (uint32_t pass = 0; pass < GP_COUNT; ++pass) {
        surfaceSources[pass] = getMaterialSurfaceSource(graphId, static_cast<GraphPass>(pass));
    }
    m_pipelines.buildPipelines(graphId, domain, std::move(surfaceSources));
}

// The struct field type: a pin type, or an explicit override for a non-pin field like the model id
static std::string_view s_fieldGlslType(const GraphOutputField &field)
{
    return field.glslTypeOverride.empty() ? std::string_view(Graph_pinTypeGlsl(field.type)) : field.glslTypeOverride;
}

static std::string s_emitFileHeader(std::string_view brief)
{
    std::string out;
    out += "/**\n";
    out += " * @brief " + std::string(brief) + "\n";
    out += " * @author Rapture Material Graph Compiler\n";
    out += " * @version " + std::to_string(MATERIAL_GRAPH_COMPILER_VERSION) + "\n";
    out += " * @note DO NOT EDIT, this file is regenerated from material graphs\n";
    out += " */\n\n";
    return out;
}

// The pass output struct, the single source of truth the generated functions and consumers share
static std::string s_emitPassStruct(const GraphPassDefinition &pass)
{
    std::string out = "struct " + std::string(pass.structName) + " {\n";
    for (const auto &field : pass.fields) {
        out += "    " + std::string(s_fieldGlslType(field)) + " " + std::string(field.name) + ";\n";
    }
    out += "};\n\n";
    return out;
}

static std::string s_emitGraphFunction(const GraphPassDefinition &pass, const GraphDomainDefinition &domain, std::string_view functionName,
                                       const CompiledFunction &function)
{
    return std::string(pass.structName) + " " + std::string(functionName) + "(" + std::string(domain.inputStructName) +
           " si, uint base){\n" + function.glslBody + "}\n\n";
}

std::string SurfaceGraphManager::getMaterialSurfaceSource(GraphId graphId, GraphPass pass) const
{
    std::shared_lock lock(m_mutex);
    if (graphId >= m_graphs.size()) {
        return {};
    }
    const CompileResult &graph = m_graphs[graphId];
    const GraphDomainDefinition *domain = GraphDomainRegistry::forId(graph.domain);
    if (domain == nullptr) {
        return {};
    }
    const GraphPassDefinition &definition = domain->passes[pass];

    std::string out = s_emitFileHeader("One base material's surface function");
    out += "#ifndef MATERIAL_SURFACE_GLSL\n";
    out += "#define MATERIAL_SURFACE_GLSL\n\n";
    out += s_emitPassStruct(definition);
    out += s_emitGraphFunction(definition, *domain, definition.materialFunctionName, graph.functions[pass]);
    out += "#endif // MATERIAL_SURFACE_GLSL\n";
    return out;
}

std::string SurfaceGraphManager::getMaterialSurfaceSwitchSource(std::span<const GraphId> graphIds, GraphPass pass) const
{
    std::shared_lock lock(m_mutex);
    if (graphIds.empty()) {
        return {};
    }
    for (GraphId graphId : graphIds) {
        if (graphId >= m_graphs.size()) {
            return {};
        }
    }
    const GraphDomainDefinition *domain = GraphDomainRegistry::forId(m_graphs[graphIds.front()].domain);
    if (domain == nullptr) {
        return {};
    }
    const GraphPassDefinition &definition = domain->passes[pass];
    std::string functionName(definition.materialFunctionName);

    std::string out = s_emitFileHeader("A set of base materials' surface functions and the switch between them");
    out += "#ifndef MATERIAL_SURFACE_GLSL\n";
    out += "#define MATERIAL_SURFACE_GLSL\n\n";
    out += s_emitPassStruct(definition);
    for (GraphId graphId : graphIds) {
        out += s_emitGraphFunction(definition, *domain, functionName + "_" + std::to_string(graphId), m_graphs[graphId].functions[pass]);
    }

    out += std::string(definition.structName) + " " + functionName + "(uint graphId, " + std::string(domain->inputStructName) +
           " si, uint base){\n";
    out += "switch (graphId) {\n";
    for (size_t i = 0; i < graphIds.size(); ++i) {
        std::string id = std::to_string(graphIds[i]);
        if (i + 1 == graphIds.size()) {
            out += "default:\n";
        }
        out += "case " + id + "u: return " + functionName + "_" + id + "(si, base);\n";
    }
    out += "}\n";
    out += "}\n\n";
    out += "#endif // MATERIAL_SURFACE_GLSL\n";
    return out;
}

GraphSetId SurfaceGraphManager::createGraphSet()
{
    std::unique_lock lock(m_mutex);
    GraphSetId graphSetId = 0;
    if (!m_freeGraphSetIds.empty()) {
        graphSetId = m_freeGraphSetIds.back();
        m_freeGraphSetIds.pop_back();
    } else {
        graphSetId = static_cast<GraphSetId>(m_graphSets.size());
        m_graphSets.emplace_back();
    }
    m_graphSets[graphSetId].alive = true;
    return graphSetId;
}

void SurfaceGraphManager::setGraphSetMembers(GraphSetId graphSetId, std::vector<GraphId> graphIds)
{
    std::sort(graphIds.begin(), graphIds.end());
    graphIds.erase(std::unique(graphIds.begin(), graphIds.end()), graphIds.end());

    bool addsGraph = false;
    {
        std::unique_lock lock(m_mutex);
        RP_ASSERT(graphSetId < m_graphSets.size() && m_graphSets[graphSetId].alive, "graph set {} does not exist", graphSetId);
        GraphSet &set = m_graphSets[graphSetId];
        if (set.graphIds == graphIds) {
            return;
        }
        addsGraph = !std::includes(set.graphIds.begin(), set.graphIds.end(), graphIds.begin(), graphIds.end());
        set.graphIds = graphIds;
    }

    // The current pipelines would run another graph's function for an added graph, dropping one leaves them correct
    if (addsGraph) {
        m_pipelines.retireGraphSetPipelines(graphSetId);
    }
    requestGraphSetPipelines(graphSetId, std::move(graphIds));
}

void SurfaceGraphManager::destroyGraphSet(GraphSetId graphSetId)
{
    {
        std::unique_lock lock(m_mutex);
        RP_ASSERT(graphSetId < m_graphSets.size() && m_graphSets[graphSetId].alive, "graph set {} does not exist", graphSetId);
        m_graphSets[graphSetId] = GraphSet{};
        m_freeGraphSetIds.push_back(graphSetId);
    }
    m_pipelines.retireGraphSetPipelines(graphSetId);
}

void SurfaceGraphManager::requestGraphSetPipelines(GraphSetId graphSetId, std::vector<GraphId> graphIds)
{
    if (graphIds.empty()) {
        m_pipelines.retireGraphSetPipelines(graphSetId);
        return;
    }

    GraphDomain domain = GD_SURFACE;
    {
        std::shared_lock lock(m_mutex);
        domain = m_graphs[graphIds.front()].domain;
        for ([[maybe_unused]] GraphId graphId : graphIds) {
            RP_ASSERT(m_graphs[graphId].domain == domain, "graph set {} mixes the domains {} and {}", graphSetId,
                      Graph_domainName(domain), Graph_domainName(m_graphs[graphId].domain));
        }
    }

    std::array<std::string, GP_COUNT> surfaceSources;
    for (uint32_t pass = 0; pass < GP_COUNT; ++pass) {
        surfaceSources[pass] = getMaterialSurfaceSwitchSource(graphIds, static_cast<GraphPass>(pass));
    }
    m_pipelines.buildGraphSetPipelines(graphSetId, domain, std::move(surfaceSources));
}

GraphInstanceData SurfaceGraphManager::getDefaults(GraphId graphId) const
{
    std::shared_lock lock(m_mutex);
    if (graphId >= m_graphs.size()) {
        return {};
    }
    return m_graphs[graphId].defaults;
}

GraphSlotMapping SurfaceGraphManager::getMapping(GraphId graphId) const
{
    std::shared_lock lock(m_mutex);
    if (graphId >= m_graphs.size()) {
        return {};
    }
    return m_graphs[graphId].mapping;
}

std::vector<CompiledParameter> SurfaceGraphManager::getParameters(GraphId graphId) const
{
    std::shared_lock lock(m_mutex);
    if (graphId >= m_graphs.size()) {
        return {};
    }
    return m_graphs[graphId].parameters;
}

std::vector<GraphTextureSlot> SurfaceGraphManager::getTextureSlots(GraphId graphId) const
{
    std::shared_lock lock(m_mutex);
    if (graphId >= m_graphs.size()) {
        return {};
    }
    return m_graphs[graphId].textureSlots;
}

} // namespace Rapture
