#include <rapture/assets/materials/Material.h>

#include "assets/materials/MaterialPipelineManager.h"
#include "gpu/buffers/FreeListStorageBuffer.h"
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/asset_manager/ReservedAssets.h>
#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/MaterialInstance.h>
#include <rapture/assets/materials/graph/MaterialGraphCompiler.h>
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>
#include <rapture/assets/textures/ATexture.h>
#include <rapture/core/events/ProjectEvents.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/rp_assert.h>
#include <rapture/gpu/buffers/VirtualStorageBuffer.h>
#include <rapture/gpu/textures/Texture.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cstring>

namespace Rapture {

static constexpr uint32_t MATERIAL_BLOB_MAGIC = 0x424D5052; // "RPMB", identifies the blob as a base material

// Version packs major in the high 16 bits and minor in the low 16, matching the other asset blobs.
static constexpr uint16_t MATERIAL_BLOB_VERSION_MAJOR = 3;
static constexpr uint16_t MATERIAL_BLOB_VERSION_MINOR = 0;
static constexpr uint32_t MATERIAL_BLOB_VERSION =
    (static_cast<uint32_t>(MATERIAL_BLOB_VERSION_MAJOR) << 16) | MATERIAL_BLOB_VERSION_MINOR;

struct MaterialBlobHeader {
    uint32_t magic = MATERIAL_BLOB_MAGIC;
    uint32_t version = MATERIAL_BLOB_VERSION;
    uint32_t nameOffset = 0;
    uint32_t graphOffset = 0;
    uint32_t reserved[4] = {};
};

// The graph data arena is a byte pool sub-allocated in fixed blocks; a graph instance takes as
// many blocks as its packed slice needs
static constexpr uint32_t GRAPH_BLOCK_BYTES = 32;
static constexpr uint32_t GRAPH_BLOCKS_PER_MATERIAL = 8;
static constexpr uint32_t GRAPH_ARENA_BLOCKS = MAX_MATERIALS * GRAPH_BLOCKS_PER_MATERIAL;

static constexpr float GRID_DEFAULT_SPACING = 1.0f;
static constexpr float GRID_DEFAULT_SUBDIVISIONS = 4.0f;
// a fraction of a cell, so the lines keep their proportion as the spacing changes
static constexpr float GRID_DEFAULT_LINE_WIDTH = 0.02f;
static constexpr float GRID_DEFAULT_MINOR_LINE_WIDTH = 0.03f;
static const glm::vec3 GRID_DEFAULT_COLOR = glm::vec3(0.62f, 0.62f, 0.64f);
static const glm::vec3 GRID_DEFAULT_LINE_COLOR = glm::vec3(0.13f, 0.13f, 0.15f);
static const glm::vec3 GRID_DEFAULT_MINOR_LINE_COLOR = glm::vec3(0.36f, 0.36f, 0.38f);

bool MaterialManager::s_initialized = false;
uint32_t MaterialManager::s_defaultTextureIndex = 0;
std::unordered_map<std::string, AssetHandle> MaterialManager::s_materialHandles;
std::unique_ptr<FreeListStorageBuffer> MaterialManager::s_materialBuffer;
std::unique_ptr<VirtualStorageBuffer> MaterialManager::s_graphBuffer;
std::unique_ptr<MaterialPipelineManager> MaterialManager::s_pipelineManager;
std::unique_ptr<SurfaceGraphManager> MaterialManager::s_surfaceGraphManager;
EventSubscription MaterialManager::s_serializeListener;
EventSubscription MaterialManager::s_registerListener;
EventSubscription MaterialManager::s_registerCompleteListener;
std::mutex MaterialManager::s_instancesOfBaseMutex;
std::unordered_map<const BaseMaterial *, std::vector<MaterialInstance *>> MaterialManager::s_instancesOfBase;
std::mutex MaterialManager::s_instancesAwaitingTexturesMutex;
std::vector<MaterialInstance *> MaterialManager::s_instancesAwaitingTextures;

BaseMaterial::BaseMaterial(std::string name, GraphId graphId, MaterialGraph graph)
    : m_name(std::move(name)), m_graphId(graphId), m_graph(std::move(graph)), m_graphCompiled(graphId != INVALID_GRAPH_ID)
{
    rebuildParameters();
}

void BaseMaterial::rebuildParameters()
{
    m_parameters = MaterialManager::getSurfaceGraphManager().getParameters(m_graphId);
    m_parameterIndices.clear();
    for (uint32_t i = 0; i < m_parameters.size(); ++i) {
        m_parameterIndices.emplace(m_parameters[i].name, i);
    }
}

void BaseMaterial::setGraph(MaterialGraph graph)
{
    if (graph.serialize() == m_graph.serialize()) {
        return;
    }
    m_graph = std::move(graph);
    m_graphCompiled = false;
}

std::vector<GraphDiagnostic> BaseMaterial::compileGraph()
{
    std::vector<GraphDiagnostic> diagnostics;
    SurfaceGraphManager &graphs = MaterialManager::getSurfaceGraphManager();
    if (m_graphId == INVALID_GRAPH_ID) {
        m_graphId = graphs.registerGraph(m_graph, diagnostics);
        m_graphCompiled = m_graphId != INVALID_GRAPH_ID;
    } else {
        m_graphCompiled = graphs.updateGraph(m_graphId, m_graph, diagnostics);
    }
    if (!m_graphCompiled) {
        return diagnostics;
    }

    std::vector<CompiledParameter> previousParameters = std::move(m_parameters);
    rebuildParameters();
    MaterialManager::refreshInstancesOfBase(*this, previousParameters);
    return diagnostics;
}

const CompiledParameter *BaseMaterial::findParameter(const ParameterId &id) const
{
    std::optional<uint32_t> index = findParameterIndex(id);
    return index.has_value() ? &m_parameters[*index] : nullptr;
}

std::optional<uint32_t> BaseMaterial::findParameterIndex(const ParameterId &id) const
{
    auto it = m_parameterIndices.find(id);
    if (it == m_parameterIndices.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::vector<uint8_t> BaseMaterial::serialize() const
{
    auto appendBytes = [](std::vector<uint8_t> &out, const void *data, size_t size) {
        const uint8_t *bytes = static_cast<const uint8_t *>(data);
        out.insert(out.end(), bytes, bytes + size);
    };
    auto appendU32 = [&](std::vector<uint8_t> &out, uint32_t v) { appendBytes(out, &v, sizeof(v)); };
    auto appendString = [&](std::vector<uint8_t> &out, std::string_view s) {
        appendU32(out, static_cast<uint32_t>(s.size()));
        appendBytes(out, s.data(), s.size());
    };

    std::vector<uint8_t> nameSection;
    appendString(nameSection, m_name);

    std::vector<uint8_t> graphSection = m_graph.serialize();

    MaterialBlobHeader header;
    header.nameOffset = sizeof(MaterialBlobHeader);
    header.graphOffset = static_cast<uint32_t>(header.nameOffset + nameSection.size());

    std::vector<uint8_t> blob(sizeof(MaterialBlobHeader));
    std::memcpy(blob.data(), &header, sizeof(MaterialBlobHeader));
    blob.insert(blob.end(), nameSection.begin(), nameSection.end());
    blob.insert(blob.end(), graphSection.begin(), graphSection.end());
    return blob;
}

std::unique_ptr<BaseMaterial> BaseMaterial::deserialize(std::span<const uint8_t> blob)
{
    if (blob.size() < sizeof(MaterialBlobHeader)) {
        RP_CORE_ERROR("Material blob is smaller than its header");
        return nullptr;
    }

    MaterialBlobHeader header;
    std::memcpy(&header, blob.data(), sizeof(MaterialBlobHeader));
    if (header.magic != MATERIAL_BLOB_MAGIC) {
        RP_CORE_ERROR("Material blob has an invalid magic");
        return nullptr;
    }
    if ((header.version >> 16) != MATERIAL_BLOB_VERSION_MAJOR) {
        RP_CORE_ERROR("Material blob major version {} is unsupported", header.version >> 16);
        return nullptr;
    }
    if (header.graphOffset > blob.size()) {
        RP_CORE_ERROR("Material blob graph offset is out of range");
        return nullptr;
    }

    size_t offset = 0;
    auto read = [&](void *dst, size_t size) -> bool {
        if (offset + size > blob.size()) {
            return false;
        }
        std::memcpy(dst, blob.data() + offset, size);
        offset += size;
        return true;
    };
    auto readU32 = [&](uint32_t &v) { return read(&v, sizeof(v)); };
    auto readString = [&](std::string &s) -> bool {
        uint32_t length = 0;
        if (!readU32(length) || offset + length > blob.size()) {
            return false;
        }
        s.assign(reinterpret_cast<const char *>(blob.data() + offset), length);
        offset += length;
        return true;
    };

    offset = header.nameOffset;
    std::string name;
    if (!readString(name)) {
        RP_CORE_ERROR("Material blob name is truncated");
        return nullptr;
    }

    std::optional<MaterialGraph> graph = MaterialGraph::deserialize(blob.subspan(header.graphOffset));
    if (!graph) {
        return nullptr;
    }

    return std::make_unique<BaseMaterial>(std::move(name), INVALID_GRAPH_ID, std::move(*graph));
}

void MaterialManager::init()
{
    if (s_initialized) {
        RP_CORE_WARN("MaterialManager already initialized");
        return;
    }

    s_materialHandles.clear();

    s_materialBuffer = std::make_unique<FreeListStorageBuffer>(sizeof(MaterialData), MAX_MATERIALS,
                                                               DescriptorSetBindingLocation::MATERIAL_DATA_SSBO);
    s_graphBuffer = std::make_unique<VirtualStorageBuffer>(static_cast<VkDeviceSize>(GRAPH_ARENA_BLOCKS) * GRAPH_BLOCK_BYTES,
                                                           GRAPH_BLOCK_BYTES, DescriptorSetBindingLocation::GRAPH_DATA_SSBO);

    s_pipelineManager = std::make_unique<MaterialPipelineManager>();
    s_surfaceGraphManager = std::make_unique<SurfaceGraphManager>(*s_pipelineManager);

    Ref<ATexture> asset = AssetManager::importDefaultAsset(ASSET_TEXTURE).as<ATexture>();
    Texture *defaultTexture = asset ? &asset.get()->texture() : nullptr;
    if (defaultTexture && defaultTexture->isReady()) {
        s_defaultTextureIndex = defaultTexture->getBindlessIndex();
    } else {
        RP_CORE_ERROR("Failed to get default white texture index");
        s_defaultTextureIndex = 0;
    }

    s_initialized = true;
    createDefaultMaterials();

    s_serializeListener = ProjectEvents::onProjectSerialize().addListener([](WriteNode &root) { (void)root; });
    s_registerListener = ProjectEvents::onProjectRegister().addListener([](ReadNode &root) { (void)root; });
    s_registerCompleteListener = ProjectEvents::onProjectRegisterComplete().addListener([]() {});
}

void MaterialManager::releaseGraphResources()
{
    s_materialHandles.clear();
    s_instancesOfBase.clear();
    s_surfaceGraphManager.reset();
}

void MaterialManager::shutdown()
{
    s_serializeListener.unsubscribe();
    s_registerListener.unsubscribe();
    s_registerCompleteListener.unsubscribe();
    s_materialHandles.clear();
    s_surfaceGraphManager.reset();
    s_pipelineManager.reset();
    s_materialBuffer.reset();
    s_graphBuffer.reset();
    s_initialized = false;
}

SurfaceGraphManager &MaterialManager::getSurfaceGraphManager()
{
    RP_ASSERT(s_surfaceGraphManager != nullptr, "Initialise the material manager first");
    return *s_surfaceGraphManager;
}

MaterialPipelineManager &MaterialManager::getPipelineManager()
{
    RP_ASSERT(s_pipelineManager != nullptr, "Initialise the material manager first");
    return *s_pipelineManager;
}

void MaterialManager::destroyRetiredPipelines(uint64_t frameCount, uint32_t framesInFlight)
{
    if (s_pipelineManager != nullptr) {
        s_pipelineManager->destroyRetiredPipelines(frameCount, framesInFlight);
    }
}

uint32_t MaterialManager::allocateSlot()
{
    RP_ASSERT(s_materialBuffer != nullptr, "Initialise the material manager first");
    return s_materialBuffer->allocate();
}

void MaterialManager::freeSlot(uint32_t slot)
{
    RP_ASSERT(s_materialBuffer != nullptr, "Initialise the material manager first");
    s_materialBuffer->free(slot);
}

void MaterialManager::writeSlot(uint32_t slot, const MaterialData &data)
{
    RP_ASSERT(s_materialBuffer != nullptr, "Initialise the material manager first");
    s_materialBuffer->write(slot, &data);
}

VirtualStorageBuffer::Allocation MaterialManager::allocateGraphData(uint32_t sizeBytes)
{
    RP_ASSERT(s_graphBuffer != nullptr, "Initialise the material manager first");
    return s_graphBuffer->allocate(sizeBytes);
}

void MaterialManager::freeGraphData(VirtualStorageBuffer::Allocation &allocation)
{
    RP_ASSERT(s_graphBuffer != nullptr, "Initialise the material manager first");
    s_graphBuffer->free(allocation);
}

void MaterialManager::writeGraphData(const VirtualStorageBuffer::Allocation &allocation, std::span<const uint32_t> data,
                                     uint32_t uintOffset)
{
    RP_ASSERT(s_graphBuffer != nullptr, "Initialise the material manager first");
    s_graphBuffer->write(allocation, std::as_bytes(data), static_cast<VkDeviceSize>(uintOffset) * sizeof(uint32_t));
}

static MaterialGraph s_makeOutputOnlyGraph(std::string name, GraphDomain domain)
{
    MaterialGraph graph;
    graph.name = std::move(name);
    graph.domain = domain;
    graph.nodes.push_back({.id = 1, .type = MNT_SURFACE_OUTPUT});
    graph.outputNodeId = 1;
    return graph;
}

static void s_addParameterNode(MaterialGraph &graph, uint32_t nodeId, const ParameterId &name, PinType type, PinValue defaultValue)
{
    const uint32_t parameterId = static_cast<uint32_t>(graph.parameters.size()) + 1;
    graph.parameters.push_back({.id = parameterId, .name = name, .type = type, .defaultValue = defaultValue});
    graph.nodes.push_back({.id = nodeId, .type = MaterialNode_parameterType(type), .parameterId = parameterId});
}

/**
 * @brief Compiles a graph the engine wrote itself, which failing is a bug in the engine
 */
static GraphId s_registerEngineGraph(const MaterialGraph &graph)
{
    std::vector<GraphDiagnostic> diagnostics;
    GraphId graphId = MaterialManager::getSurfaceGraphManager().registerGraph(graph, diagnostics);
    if (graphId == INVALID_GRAPH_ID) {
        for (const GraphDiagnostic &diagnostic : diagnostics) {
            RP_CORE_ERROR("Graph '{}' does not compile: {} (node {})", graph.name, diagnostic.message, diagnostic.nodeId);
        }
    }
    RP_ASSERT(graphId != INVALID_GRAPH_ID, "the graph '{}' does not compile", graph.name);
    return graphId;
}

static void s_createGltfBaseMaterial()
{
    AssetManager::importDefaultAsset(ASSET_TEXTURE);
    AssetManager::registerReservedAsset(RE_FLAT_NORMAL_TEXTURE, std::make_unique<ATexture>(Texture::createDefaultFlatNormalTexture()),
                                        "<default_flat_normal>", ASSET_TEXTURE);

    MaterialGraph graph;
    graph.name = "glTF";

    graph.nodes.push_back({.id = 1, .type = MNT_TEXCOORD});

    graph.nodes.push_back({.id = 2, .type = MNT_TEXTURE_SAMPLE});
    s_addParameterNode(graph, 3, MP_ALBEDO, PinType::VEC4, PinValue(glm::vec4(1.0f)));
    graph.nodes.push_back({.id = 4, .type = MNT_MULTIPLY_VEC3});

    graph.nodes.push_back({.id = 5, .type = MNT_TEXTURE_SAMPLE});
    graph.nodes.push_back({.id = 6, .type = MNT_NORMAL_MAP_RG});

    graph.nodes.push_back({.id = 7, .type = MNT_TEXTURE_SAMPLE});
    graph.nodes.push_back({.id = 8, .type = MNT_SPLIT_VEC4});
    s_addParameterNode(graph, 9, MP_ROUGHNESS, PinType::FLOAT, PinValue(1.0f));
    graph.nodes.push_back({.id = 10, .type = MNT_MULTIPLY_FLOAT});
    s_addParameterNode(graph, 11, MP_METALLIC, PinType::FLOAT, PinValue(1.0f));
    graph.nodes.push_back({.id = 12, .type = MNT_MULTIPLY_FLOAT});

    graph.nodes.push_back({.id = 13, .type = MNT_TEXTURE_SAMPLE});
    s_addParameterNode(graph, 14, MP_AO, PinType::FLOAT, PinValue(1.0f));
    graph.nodes.push_back({.id = 15, .type = MNT_MULTIPLY_FLOAT});

    graph.nodes.push_back({.id = 16, .type = MNT_TEXTURE_SAMPLE});
    s_addParameterNode(graph, 17, MP_EMISSIVE, PinType::VEC3, PinValue(glm::vec3(1.0f)));
    graph.nodes.push_back({.id = 18, .type = MNT_MULTIPLY_VEC3});
    s_addParameterNode(graph, 19, MP_EMISSIVE_STRENGTH, PinType::FLOAT, PinValue(0.0f));

    graph.nodes.push_back({.id = 20, .type = MNT_SURFACE_OUTPUT});
    graph.outputNodeId = 20;

    s_addParameterNode(graph, 21, MP_ALBEDO_MAP, PinType::TEXTURE, PinValue(AssetHandle{RE_WHITE_TEXTURE}));
    s_addParameterNode(graph, 22, MP_NORMAL_MAP, PinType::TEXTURE, PinValue(AssetHandle{RE_FLAT_NORMAL_TEXTURE}));
    s_addParameterNode(graph, 23, MP_METALLIC_ROUGHNESS_MAP, PinType::TEXTURE, PinValue(AssetHandle{RE_WHITE_TEXTURE}));
    s_addParameterNode(graph, 24, MP_AO_MAP, PinType::TEXTURE, PinValue(AssetHandle{RE_WHITE_TEXTURE}));
    s_addParameterNode(graph, 25, MP_EMISSIVE_MAP, PinType::TEXTURE, PinValue(AssetHandle{RE_WHITE_TEXTURE}));

    graph.connections = {
        {1, 0, 2, 1},   {1, 0, 5, 1},   {1, 0, 7, 1},   {1, 0, 13, 1},  {1, 0, 16, 1},  {2, 0, 4, 0},
        {3, 0, 4, 1},   {4, 0, 20, 0},  {5, 0, 6, 0},   {6, 0, 20, 1},  {7, 0, 8, 0},   {8, 1, 10, 0},
        {9, 0, 10, 1},  {10, 0, 20, 2}, {8, 2, 12, 0},  {11, 0, 12, 1}, {12, 0, 20, 3}, {13, 0, 15, 0},
        {14, 0, 15, 1}, {15, 0, 20, 4}, {16, 0, 18, 0}, {17, 0, 18, 1}, {18, 0, 20, 5}, {19, 0, 20, 6},
        {21, 0, 2, 0},  {22, 0, 5, 0},  {23, 0, 7, 0},  {24, 0, 13, 0}, {25, 0, 16, 0},
    };

    GraphId graphId = s_registerEngineGraph(graph);
    if (graphId == INVALID_GRAPH_ID) {
        return;
    }

    MaterialManager::createBuiltinMaterial("glTF Base Material", graphId, std::move(graph), RE_GLTF_BASE_MATERIAL);
}

// Both grids read a world position shifted by half a subdivision, which keeps a surface sitting on a
// whole coordinate, as a floor at the origin does, off the lines. Sharing one shift is what keeps
// every fourth subdivision line under a spacing line rather than beside it.
static void s_createGridMaterial()
{
    MaterialGraph graph;
    graph.name = "Grid";
    graph.domain = GD_SURFACE;

    graph.nodes.push_back({.id = 1, .type = MNT_POSITION});
    s_addParameterNode(graph, 2, MP_GRID_SPACING, PinType::VEC3, PinValue(glm::vec3(GRID_DEFAULT_SPACING)));
    s_addParameterNode(graph, 3, MP_GRID_SUBDIVISIONS, PinType::VEC3, PinValue(glm::vec3(GRID_DEFAULT_SUBDIVISIONS)));
    graph.nodes.push_back({.id = 4, .type = MNT_DIVIDE_VEC3});
    graph.nodes.push_back({.id = 5, .type = MNT_CONSTANT_VEC3, .inputValues = {PinValue(glm::vec3(0.5f))}});
    graph.nodes.push_back({.id = 6, .type = MNT_MULTIPLY_VEC3});
    graph.nodes.push_back({.id = 7, .type = MNT_ADD_VEC3});
    graph.nodes.push_back({.id = 8, .type = MNT_CONSTANT_FLOAT, .inputValues = {PinValue(0.5f)}});

    graph.nodes.push_back({.id = 9, .type = MNT_DIVIDE_VEC3});
    graph.nodes.push_back({.id = 10, .type = MNT_FRACT_VEC3});
    graph.nodes.push_back({.id = 11, .type = MNT_SUBTRACT_VEC3});
    graph.nodes.push_back({.id = 12, .type = MNT_ABS_VEC3});
    graph.nodes.push_back({.id = 13, .type = MNT_SPLIT_VEC3});
    graph.nodes.push_back({.id = 14, .type = MNT_MAX_FLOAT});
    graph.nodes.push_back({.id = 15, .type = MNT_MAX_FLOAT});

    graph.nodes.push_back({.id = 16, .type = MNT_DIVIDE_VEC3});
    graph.nodes.push_back({.id = 17, .type = MNT_FRACT_VEC3});
    graph.nodes.push_back({.id = 18, .type = MNT_SUBTRACT_VEC3});
    graph.nodes.push_back({.id = 19, .type = MNT_ABS_VEC3});
    graph.nodes.push_back({.id = 20, .type = MNT_SPLIT_VEC3});
    graph.nodes.push_back({.id = 21, .type = MNT_MAX_FLOAT});
    graph.nodes.push_back({.id = 22, .type = MNT_MAX_FLOAT});

    s_addParameterNode(graph, 23, MP_GRID_LINE_WIDTH, PinType::FLOAT, PinValue(GRID_DEFAULT_LINE_WIDTH));
    graph.nodes.push_back({.id = 24, .type = MNT_SUBTRACT_FLOAT});
    graph.nodes.push_back({.id = 25, .type = MNT_SMOOTHSTEP_FLOAT});
    s_addParameterNode(graph, 26, MP_GRID_MINOR_LINE_WIDTH, PinType::FLOAT, PinValue(GRID_DEFAULT_MINOR_LINE_WIDTH));
    graph.nodes.push_back({.id = 27, .type = MNT_SUBTRACT_FLOAT});
    graph.nodes.push_back({.id = 28, .type = MNT_SMOOTHSTEP_FLOAT});

    s_addParameterNode(graph, 29, MP_GRID_COLOR, PinType::VEC3, PinValue(GRID_DEFAULT_COLOR));
    s_addParameterNode(graph, 30, MP_GRID_LINE_COLOR, PinType::VEC3, PinValue(GRID_DEFAULT_LINE_COLOR));
    s_addParameterNode(graph, 31, MP_GRID_MINOR_LINE_COLOR, PinType::VEC3, PinValue(GRID_DEFAULT_MINOR_LINE_COLOR));
    graph.nodes.push_back({.id = 32, .type = MNT_MIX_VEC3});
    graph.nodes.push_back({.id = 33, .type = MNT_MIX_VEC3});

    graph.nodes.push_back({.id = 34, .type = MNT_SURFACE_OUTPUT});
    graph.outputNodeId = 34;

    graph.connections = {
        {2, 0, 4, 0},   {3, 0, 4, 1},   {4, 0, 6, 0},   {5, 0, 6, 1},   {1, 0, 7, 0},   {6, 0, 7, 1},

        {7, 0, 9, 0},   {2, 0, 9, 1},   {9, 0, 10, 0},  {10, 0, 11, 0}, {5, 0, 11, 1},  {11, 0, 12, 0}, {12, 0, 13, 0},
        {13, 0, 14, 0}, {13, 1, 14, 1}, {14, 0, 15, 0}, {13, 2, 15, 1},

        {7, 0, 16, 0},  {4, 0, 16, 1},  {16, 0, 17, 0}, {17, 0, 18, 0}, {5, 0, 18, 1},  {18, 0, 19, 0}, {19, 0, 20, 0},
        {20, 0, 21, 0}, {20, 1, 21, 1}, {21, 0, 22, 0}, {20, 2, 22, 1},

        {8, 0, 24, 0},  {23, 0, 24, 1}, {24, 0, 25, 0}, {8, 0, 25, 1},  {15, 0, 25, 2}, {8, 0, 27, 0},  {26, 0, 27, 1},
        {27, 0, 28, 0}, {8, 0, 28, 1},  {22, 0, 28, 2},

        {29, 0, 32, 0}, {31, 0, 32, 1}, {28, 0, 32, 2}, {32, 0, 33, 0}, {30, 0, 33, 1}, {25, 0, 33, 2}, {33, 0, 34, 0},
    };

    GraphId graphId = s_registerEngineGraph(graph);
    if (graphId == INVALID_GRAPH_ID) {
        return;
    }

    MaterialManager::createBuiltinMaterial("Grid Material", graphId, std::move(graph), RE_GRID_MATERIAL);
}

void MaterialManager::createDefaultMaterials()
{
    // Blender-style default surface: a bare output node resolves to white albedo, roughness 0.5,
    // metallic 0 and ao 1 from the SurfaceData fallbacks
    MaterialGraph graph = s_makeOutputOnlyGraph("Default", GD_SURFACE);

    GraphId graphId = s_registerEngineGraph(graph);
    if (graphId == INVALID_GRAPH_ID) {
        return;
    }

    createBuiltinMaterial("Default Material", graphId, std::move(graph), RE_DEFAULT_MATERIAL);
    s_pipelineManager->setDomainFallback(GD_SURFACE, graphId);

    GraphSetId fallbackGraphSetId = s_surfaceGraphManager->createGraphSet();
    s_surfaceGraphManager->setGraphSetMembers(fallbackGraphSetId, {graphId});
    s_pipelineManager->setDomainGraphSetFallback(GD_SURFACE, fallbackGraphSetId);

    s_createGltfBaseMaterial();
    s_createGridMaterial();
}

Ref<AMaterial> MaterialManager::getMaterial(const std::string &name)
{
    auto it = s_materialHandles.find(name);
    if (it == s_materialHandles.end()) {
        return {};
    }
    return AssetManager::getAsset<AMaterial>(it->second);
}

Ref<AMaterial> MaterialManager::createMaterial(const std::string &name, GraphId graphId, MaterialGraph graph,
                                               std::filesystem::path outputFolder)
{
    RP_ASSERT(s_initialized, "Initialise the material manager first");

    if (s_materialHandles.find(name) != s_materialHandles.end()) {
        RP_CORE_ERROR("Material '{}' already exists", name);
        return {};
    }

    auto material = std::make_unique<BaseMaterial>(name, graphId, std::move(graph));
    AssetRef ref = AssetManager::importAsset(AssetImportDataRequest{
        .data = BaseMaterialImportData{std::move(material)}, .output = std::move(outputFolder), .name = name});
    if (!ref) {
        return {};
    }

    s_materialHandles[name] = ref->handle();
    return ref.as<AMaterial>();
}

Ref<AMaterial> MaterialManager::createMaterialFromDefault(const std::string &name, std::filesystem::path outputFolder)
{
    Ref<AMaterial> defaultMaterial = AssetManager::getAsset<AMaterial>(RE_DEFAULT_MATERIAL);
    if (!defaultMaterial) {
        RP_CORE_ERROR("The default material is not registered, '{}' cannot start from it", name);
        RP_ASSERT(static_cast<bool>(defaultMaterial), "The default material is registered as the material manager initialises");
        return {};
    }
    MaterialGraph graph = defaultMaterial->getGraph();
    graph.name = name;
    GraphId graphId = s_registerEngineGraph(graph);
    if (graphId == INVALID_GRAPH_ID) {
        return {};
    }
    return createMaterial(name, graphId, std::move(graph), std::move(outputFolder));
}

Ref<AMaterial> MaterialManager::createBuiltinMaterial(const std::string &name, GraphId graphId, MaterialGraph graph,
                                                      AssetHandle reservedHandle)
{
    RP_ASSERT(s_initialized, "Initialise the material manager first");

    if (s_materialHandles.find(name) != s_materialHandles.end()) {
        RP_CORE_ERROR("Material '{}' already exists", name);
        return {};
    }

    auto material = std::make_unique<BaseMaterial>(name, graphId, std::move(graph));
    AssetRef ref =
        AssetManager::registerReservedAsset(reservedHandle, std::make_unique<AMaterial>(std::move(material)), name, ASSET_MATERIAL);
    if (!ref) {
        return {};
    }

    s_materialHandles[name] = ref->handle();
    return ref.as<AMaterial>();
}

uint32_t MaterialManager::getDefaultTextureIndex()
{
    return s_defaultTextureIndex;
}

void MaterialManager::printMaterialNames()
{
    for (const auto &[name, handle] : s_materialHandles) {
        RP_CORE_INFO("\t {}", name);
    }
}

void MaterialManager::bindLoadedPendingTextures()
{
    std::lock_guard<std::mutex> lock(s_instancesAwaitingTexturesMutex);
    std::erase_if(s_instancesAwaitingTextures, [](MaterialInstance *instance) { return !instance->bindLoadedPendingTextures(); });
}

void MaterialManager::refreshInstancesOfBase(const BaseMaterial &base, const std::vector<CompiledParameter> &previousParameters)
{
    std::lock_guard<std::mutex> lock(s_instancesOfBaseMutex);
    auto it = s_instancesOfBase.find(&base);
    if (it == s_instancesOfBase.end()) {
        return;
    }
    for (MaterialInstance *instance : it->second) {
        instance->refreshFromBaseMaterial(previousParameters);
    }
}

void MaterialManager::registerInstance(MaterialInstance *instance)
{
    std::lock_guard<std::mutex> lock(s_instancesOfBaseMutex);
    s_instancesOfBase[instance->getBaseMaterial()].push_back(instance);
}

void MaterialManager::unregisterInstance(MaterialInstance *instance)
{
    std::lock_guard<std::mutex> lock(s_instancesOfBaseMutex);
    auto it = s_instancesOfBase.find(instance->getBaseMaterial());
    if (it == s_instancesOfBase.end()) {
        return;
    }
    std::erase(it->second, instance);
    if (it->second.empty()) {
        s_instancesOfBase.erase(it);
    }
}

void MaterialManager::addInstanceAwaitingTextures(MaterialInstance *instance)
{
    std::lock_guard<std::mutex> lock(s_instancesAwaitingTexturesMutex);
    s_instancesAwaitingTextures.push_back(instance);
}

void MaterialManager::removeInstanceAwaitingTextures(MaterialInstance *instance)
{
    std::lock_guard<std::mutex> lock(s_instancesAwaitingTexturesMutex);
    std::erase(s_instancesAwaitingTextures, instance);
}

} // namespace Rapture
