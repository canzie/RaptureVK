#include <rapture/assets/materials/graph/SurfaceGraphManager.h>

#include <rapture/assets/textures/ATexture.h>

#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_set>

#include "assets/materials/MaterialPipelineManager.h"
#include "core/events/ShaderEvents.h"
#include <rapture/app/Application.h>
#include <rapture/assets/materials/graph/GraphDomain.h>
#include <rapture/assets/materials/graph/MaterialGraphTypes.h>
#include <rapture/core/utils/Log.h>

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

GraphId SurfaceGraphManager::registerGraph(const MaterialGraph &graph)
{
    CompileResult result = m_compiler.compile(graph);
    s_logDiagnostics(graph.name, result);

    if (!result.success) {
        return INVALID_GRAPH_ID;
    }

    GraphId graphId = 0;
    {
        std::unique_lock lock(m_mutex);
        graphId = static_cast<GraphId>(m_graphs.size());
        result.graphId = graphId;
        m_graphs.push_back(std::move(result));
    }

    requestRasterPipelines(graphId);
    return graphId;
}

bool SurfaceGraphManager::updateGraph(GraphId graphId, const MaterialGraph &graph)
{
    CompileResult result = m_compiler.compile(graph);
    s_logDiagnostics(graph.name, result);

    if (!result.success) {
        return false;
    }

    {
        std::unique_lock lock(m_mutex);
        if (graphId >= m_graphs.size()) {
            RP_CORE_ERROR("Cannot update unknown graph id {}", graphId);
            return false;
        }
        result.graphId = graphId;
        m_graphs[graphId] = std::move(result);
    }

    m_pipelines.retirePipelines(graphId);
    requestRasterPipelines(graphId);
    return true;
}

void SurfaceGraphManager::requestRasterPipelines(GraphId graphId)
{
    GraphDomain domain = GD_SURFACE;
    {
        std::shared_lock lock(m_mutex);
        domain = m_graphs[graphId].domain;
    }
    m_pipelines.buildRasterPipelines(graphId, domain, getMaterialSurfaceSource(graphId, GRAPH_GBUFFER_PASS));
}

// The struct field type: a pin type, or an explicit override for a non-pin field like the model id
static std::string_view s_fieldGlslType(const GraphOutputField &field)
{
    return field.glslTypeOverride.empty() ? std::string_view(graph_pinTypeGlsl(field.type)) : field.glslTypeOverride;
}

static std::string s_dispatchedFunctionName(const GraphPass &pass, GraphId graphId)
{
    return std::string(pass.funcPrefix) + std::to_string(graphId);
}

// The dispatcher fallback for a field: its debug errorFallback if set, else its normal fallback, with
// its domain input references bound the same way a node template's are
static std::string s_fieldFallback(const GraphOutputField &field, const GraphDomainDefinition &domain)
{
    std::string expr(field.errorFallback.empty() ? field.fallback : field.errorFallback);
    Graph_substituteDomainInputs(expr, domain);
    return expr;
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
static std::string s_emitPassStruct(const GraphPass &pass)
{
    std::string out = "struct " + std::string(pass.structName) + " {\n";
    for (const auto &field : pass.fields) {
        out += "    " + std::string(s_fieldGlslType(field)) + " " + std::string(field.name) + ";\n";
    }
    out += "};\n\n";
    return out;
}

static std::string s_emitGraphFunction(const GraphPass &pass, const GraphDomainDefinition &domain, std::string_view functionName,
                                       const CompiledFunction &function)
{
    return std::string(pass.structName) + " " + std::string(functionName) + "(" + std::string(domain.inputStructName) +
           " si, uint base){\n" + function.glslBody + "}\n\n";
}

/**
 * @brief Build the generated file for one pass: its struct, every graph's function, and the dispatcher
 * @param graphs The registered graphs
 * @param domain The domain owning this pass
 * @param pass The pass to emit
 * @param passIndex The pass index, selecting each graph's function
 * @return The file contents
 */
static std::string s_emitPassFile(const std::vector<CompileResult> &graphs, const GraphDomainDefinition &domain, const GraphPass &pass,
                                  size_t passIndex)
{
    std::string out = s_emitFileHeader("Generated surface graph functions and their dispatcher");
    out += "#ifndef " + std::string(pass.guard) + "\n";
    out += "#define " + std::string(pass.guard) + "\n\n";
    out += s_emitPassStruct(pass);

    for (const auto &graph : graphs) {
        if (graph.domain == domain.id && passIndex < graph.functions.size()) {
            out += s_emitGraphFunction(pass, domain, s_dispatchedFunctionName(pass, graph.graphId), graph.functions[passIndex]);
        }
    }

    out += std::string(pass.structName) + " " + std::string(pass.dispatcherName) + "(uint graphId, " +
           std::string(domain.inputStructName) + " si, uint base) {\n";
    out += "    switch (graphId) {\n";
    for (const auto &graph : graphs) {
        if (graph.domain == domain.id && passIndex < graph.functions.size()) {
            out += "        case " + std::to_string(graph.graphId) + "u: return " + s_dispatchedFunctionName(pass, graph.graphId) +
                   "(si, base);\n";
        }
    }
    out += "    }\n\n";
    out += "    " + std::string(pass.structName) + " surf;\n";
    for (const auto &field : pass.fields) {
        out += "    surf." + std::string(field.name) + " = " + s_fieldFallback(field, domain) + ";\n";
    }
    out += "    return surf;\n";
    out += "}\n\n";
    out += "#endif // " + std::string(pass.guard) + "\n";
    return out;
}

static bool s_writeFile(const std::filesystem::path &path, const std::string &content)
{
    std::ofstream file(path, std::ios::trunc);
    if (!file.is_open()) {
        RP_CORE_ERROR("Failed to open generated surface graph file for writing: {}", path.string());
        return false;
    }
    file << content;
    return true;
}

bool SurfaceGraphManager::writeGeneratedFiles(const std::filesystem::path &directory)
{
    std::shared_lock lock(m_mutex);
    bool ok = true;
    for (const auto &domain : GraphDomainRegistry::all()) {
        for (size_t passIndex = 0; passIndex < domain.passes.size(); ++passIndex) {
            const GraphPass &pass = domain.passes[passIndex];
            if (pass.fileName.empty()) {
                continue;
            }
            std::string content = s_emitPassFile(m_graphs, domain, pass, passIndex);
            ok = s_writeFile(directory / std::string(pass.fileName), content) && ok;
        }
    }
    return ok;
}

void SurfaceGraphManager::notifyShadersOfRegeneration() const
{
    Application::getInstance().getVulkanContext().waitIdle();

    std::unordered_set<std::string_view> fired;
    for (const auto &domain : GraphDomainRegistry::all()) {
        for (const GraphPass &pass : domain.passes) {
            if (!pass.fileName.empty() && fired.insert(pass.fileName).second) {
                ShaderEvents::onShaderSourceChanged().publish(pass.fileName);
            }
        }
    }
}

std::string SurfaceGraphManager::getMaterialSurfaceSource(GraphId graphId, size_t passIndex) const
{
    std::shared_lock lock(m_mutex);
    if (graphId >= m_graphs.size()) {
        return {};
    }
    const CompileResult &graph = m_graphs[graphId];
    const GraphDomainDefinition *domain = GraphDomainRegistry::forId(graph.domain);
    if (domain == nullptr || passIndex >= domain->passes.size() || passIndex >= graph.functions.size()) {
        return {};
    }
    const GraphPass &pass = domain->passes[passIndex];

    std::string out = s_emitFileHeader("One base material's surface function");
    out += "#ifndef MATERIAL_SURFACE_GLSL\n";
    out += "#define MATERIAL_SURFACE_GLSL\n\n";
    out += s_emitPassStruct(pass);
    out += s_emitGraphFunction(pass, *domain, pass.materialFunctionName, graph.functions[passIndex]);
    out += "#endif // MATERIAL_SURFACE_GLSL\n";
    return out;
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

std::vector<Ref<ATexture>> SurfaceGraphManager::getTextureRefs(GraphId graphId) const
{
    std::shared_lock lock(m_mutex);
    if (graphId >= m_graphs.size()) {
        return {};
    }
    return m_graphs[graphId].textureRefs;
}

} // namespace Rapture
