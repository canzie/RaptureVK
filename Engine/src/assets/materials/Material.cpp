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
#include <rapture/core/utils/EnginePaths.h>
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
static constexpr uint16_t MATERIAL_BLOB_VERSION_MAJOR = 2;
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
EventListenerId MaterialManager::s_serializeListener = 0;
EventListenerId MaterialManager::s_registerListener = 0;
EventListenerId MaterialManager::s_registerCompleteListener = 0;
std::mutex MaterialManager::s_instancesOfBaseMutex;
std::unordered_map<const BaseMaterial *, std::vector<MaterialInstance *>> MaterialManager::s_instancesOfBase;
std::mutex MaterialManager::s_instancesAwaitingTexturesMutex;
std::vector<MaterialInstance *> MaterialManager::s_instancesAwaitingTextures;

BaseMaterial::BaseMaterial(std::string name, GraphId graphId, MaterialGraph graph)
    : m_name(std::move(name)), m_graphId(graphId), m_graph(std::move(graph))
{
    rebuildParameters();
}

void BaseMaterial::rebuildParameters()
{
    m_parameters.clear();
    for (CompiledParameter &parameter : MaterialManager::getSurfaceGraphManager().getParameters(m_graphId)) {
        ParameterId id = parameter.name;
        m_parameters.emplace(std::move(id), std::move(parameter));
    }
}

bool BaseMaterial::setGraph(MaterialGraph graph)
{
    if (!MaterialManager::getSurfaceGraphManager().updateGraph(m_graphId, graph)) {
        return false;
    }

    m_graph = std::move(graph);
    rebuildParameters();
    MaterialManager::refreshInstancesOfBase(*this);
    return true;
}

const CompiledParameter *BaseMaterial::findParameter(const ParameterId &id) const
{
    auto it = m_parameters.find(id);
    return it == m_parameters.end() ? nullptr : &it->second;
}

std::vector<MaterialParameterInfo> BaseMaterial::getParameters() const
{
    std::vector<MaterialParameterInfo> parameters;
    parameters.reserve(m_parameters.size());
    for (const auto &[id, parameter] : m_parameters) {
        parameters.push_back({.id = id, .type = parameter.type});
    }
    std::sort(parameters.begin(), parameters.end(), [](const MaterialParameterInfo &a, const MaterialParameterInfo &b) { return a.id < b.id; });
    return parameters;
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

    // Recompile the graph to obtain a runtime id
    GraphId graphId = MaterialManager::getSurfaceGraphManager().registerGraph(*graph);
    if (graphId == INVALID_GRAPH_ID) {
        RP_CORE_ERROR("Failed to recompile material graph for '{}'", name);
        return nullptr;
    }

    return std::make_unique<BaseMaterial>(std::move(name), graphId, std::move(*graph));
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
    ProjectEvents::onProjectSerialize().removeListener(s_serializeListener);
    ProjectEvents::onProjectRegister().removeListener(s_registerListener);
    ProjectEvents::onProjectRegisterComplete().removeListener(s_registerCompleteListener);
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

static GraphNode s_makeParameterNode(uint32_t id, GraphNodeType type, const ParameterId &name, PinValue defaultValue)
{
    return {.id = id, .type = type, .parameter = {.name = name, .defaultValue = defaultValue}};
}

static GraphNode s_makeTextureParameterNode(uint32_t id, const ParameterId &name, Ref<ATexture> defaultTexture)
{
    return {.id = id, .type = GraphNodeType::PARAMETER_TEXTURE, .parameter = {.name = name, .defaultValue = std::move(defaultTexture)}};
}

static void s_createGltfBaseMaterial()
{
    Ref<ATexture> white = AssetManager::importDefaultAsset(ASSET_TEXTURE).as<ATexture>();
    Ref<ATexture> flatNormal = AssetManager::registerReservedAsset(
                                   RE_FLAT_NORMAL_TEXTURE, std::make_unique<ATexture>(Texture::createDefaultFlatNormalTexture()),
                                   "<default_flat_normal>", ASSET_TEXTURE)
                                   .as<ATexture>();

    using GN = GraphNodeType;
    MaterialGraph graph;
    graph.name = "glTF";

    graph.nodes.push_back({.id = 1, .type = GN::TEXCOORD});

    graph.nodes.push_back({.id = 2, .type = GN::TEXTURE_SAMPLE});
    graph.nodes.push_back(s_makeParameterNode(3, GN::PARAMETER_VEC4, MP_ALBEDO, PinValue(glm::vec4(1.0f))));
    graph.nodes.push_back({.id = 4, .type = GN::MULTIPLY_VEC3});

    graph.nodes.push_back({.id = 5, .type = GN::TEXTURE_SAMPLE});
    graph.nodes.push_back({.id = 6, .type = GN::NORMAL_MAP_RG});

    graph.nodes.push_back({.id = 7, .type = GN::TEXTURE_SAMPLE});
    graph.nodes.push_back({.id = 8, .type = GN::SPLIT_VEC4});
    graph.nodes.push_back(s_makeParameterNode(9, GN::PARAMETER_FLOAT, MP_ROUGHNESS, PinValue(1.0f)));
    graph.nodes.push_back({.id = 10, .type = GN::MULTIPLY_FLOAT});
    graph.nodes.push_back(s_makeParameterNode(11, GN::PARAMETER_FLOAT, MP_METALLIC, PinValue(1.0f)));
    graph.nodes.push_back({.id = 12, .type = GN::MULTIPLY_FLOAT});

    graph.nodes.push_back({.id = 13, .type = GN::TEXTURE_SAMPLE});
    graph.nodes.push_back(s_makeParameterNode(14, GN::PARAMETER_FLOAT, MP_AO, PinValue(1.0f)));
    graph.nodes.push_back({.id = 15, .type = GN::MULTIPLY_FLOAT});

    graph.nodes.push_back({.id = 16, .type = GN::TEXTURE_SAMPLE});
    graph.nodes.push_back(s_makeParameterNode(17, GN::PARAMETER_VEC3, MP_EMISSIVE, PinValue(glm::vec3(1.0f))));
    graph.nodes.push_back({.id = 18, .type = GN::MULTIPLY_VEC3});
    graph.nodes.push_back(s_makeParameterNode(19, GN::PARAMETER_FLOAT, MP_EMISSIVE_STRENGTH, PinValue(0.0f)));

    graph.nodes.push_back({.id = 20, .type = GN::SURFACE_OUTPUT});
    graph.outputNodeId = 20;

    graph.nodes.push_back(s_makeTextureParameterNode(21, MP_ALBEDO_MAP, white));
    graph.nodes.push_back(s_makeTextureParameterNode(22, MP_NORMAL_MAP, flatNormal));
    graph.nodes.push_back(s_makeTextureParameterNode(23, MP_METALLIC_ROUGHNESS_MAP, white));
    graph.nodes.push_back(s_makeTextureParameterNode(24, MP_AO_MAP, white));
    graph.nodes.push_back(s_makeTextureParameterNode(25, MP_EMISSIVE_MAP, white));

    graph.connections = {
        {1, 0, 2, 1},   {1, 0, 5, 1},   {1, 0, 7, 1},   {1, 0, 13, 1},  {1, 0, 16, 1},  {2, 0, 4, 0},
        {3, 0, 4, 1},   {4, 0, 20, 0},  {5, 0, 6, 0},   {6, 0, 20, 1},  {7, 0, 8, 0},   {8, 1, 10, 0},
        {9, 0, 10, 1},  {10, 0, 20, 2}, {8, 2, 12, 0},  {11, 0, 12, 1}, {12, 0, 20, 3}, {13, 0, 15, 0},
        {14, 0, 15, 1}, {15, 0, 20, 4}, {16, 0, 18, 0}, {17, 0, 18, 1}, {18, 0, 20, 5}, {19, 0, 20, 6},
        {21, 0, 2, 0},  {22, 0, 5, 0},  {23, 0, 7, 0},  {24, 0, 13, 0}, {25, 0, 16, 0},
    };

    GraphId graphId = MaterialManager::getSurfaceGraphManager().registerGraph(graph);
    if (graphId == INVALID_GRAPH_ID) {
        RP_CORE_ERROR("Failed to compile the glTF base material graph");
        return;
    }

    MaterialManager::createBuiltinMaterial("glTF Base Material", graphId, std::move(graph), RE_GLTF_BASE_MATERIAL);
}

// Both grids read a world position shifted by half a subdivision, which keeps a surface sitting on a
// whole coordinate, as a floor at the origin does, off the lines. Sharing one shift is what keeps
// every fourth subdivision line under a spacing line rather than beside it.
static void s_createGridMaterial()
{
    using GN = GraphNodeType;
    MaterialGraph graph;
    graph.name = "Grid";
    graph.domain = GD_SURFACE;

    graph.nodes.push_back({.id = 1, .type = GN::POSITION});
    graph.nodes.push_back(s_makeParameterNode(2, GN::PARAMETER_VEC3, MP_GRID_SPACING, PinValue(glm::vec3(GRID_DEFAULT_SPACING))));
    graph.nodes.push_back(
        s_makeParameterNode(3, GN::PARAMETER_VEC3, MP_GRID_SUBDIVISIONS, PinValue(glm::vec3(GRID_DEFAULT_SUBDIVISIONS))));
    graph.nodes.push_back({.id = 4, .type = GN::DIVIDE_VEC3});
    graph.nodes.push_back({.id = 5, .type = GN::CONSTANT_VEC3, .inputValues = {PinValue(glm::vec3(0.5f))}});
    graph.nodes.push_back({.id = 6, .type = GN::MULTIPLY_VEC3});
    graph.nodes.push_back({.id = 7, .type = GN::ADD_VEC3});
    graph.nodes.push_back({.id = 8, .type = GN::CONSTANT_FLOAT, .inputValues = {PinValue(0.5f)}});

    graph.nodes.push_back({.id = 9, .type = GN::DIVIDE_VEC3});
    graph.nodes.push_back({.id = 10, .type = GN::FRACT_VEC3});
    graph.nodes.push_back({.id = 11, .type = GN::SUBTRACT_VEC3});
    graph.nodes.push_back({.id = 12, .type = GN::ABS_VEC3});
    graph.nodes.push_back({.id = 13, .type = GN::SPLIT_VEC3});
    graph.nodes.push_back({.id = 14, .type = GN::MAX_FLOAT});
    graph.nodes.push_back({.id = 15, .type = GN::MAX_FLOAT});

    graph.nodes.push_back({.id = 16, .type = GN::DIVIDE_VEC3});
    graph.nodes.push_back({.id = 17, .type = GN::FRACT_VEC3});
    graph.nodes.push_back({.id = 18, .type = GN::SUBTRACT_VEC3});
    graph.nodes.push_back({.id = 19, .type = GN::ABS_VEC3});
    graph.nodes.push_back({.id = 20, .type = GN::SPLIT_VEC3});
    graph.nodes.push_back({.id = 21, .type = GN::MAX_FLOAT});
    graph.nodes.push_back({.id = 22, .type = GN::MAX_FLOAT});

    graph.nodes.push_back(s_makeParameterNode(23, GN::PARAMETER_FLOAT, MP_GRID_LINE_WIDTH, PinValue(GRID_DEFAULT_LINE_WIDTH)));
    graph.nodes.push_back({.id = 24, .type = GN::SUBTRACT_FLOAT});
    graph.nodes.push_back({.id = 25, .type = GN::SMOOTHSTEP_FLOAT});
    graph.nodes.push_back(
        s_makeParameterNode(26, GN::PARAMETER_FLOAT, MP_GRID_MINOR_LINE_WIDTH, PinValue(GRID_DEFAULT_MINOR_LINE_WIDTH)));
    graph.nodes.push_back({.id = 27, .type = GN::SUBTRACT_FLOAT});
    graph.nodes.push_back({.id = 28, .type = GN::SMOOTHSTEP_FLOAT});

    graph.nodes.push_back(s_makeParameterNode(29, GN::PARAMETER_VEC3, MP_GRID_COLOR, PinValue(GRID_DEFAULT_COLOR)));
    graph.nodes.push_back(s_makeParameterNode(30, GN::PARAMETER_VEC3, MP_GRID_LINE_COLOR, PinValue(GRID_DEFAULT_LINE_COLOR)));
    graph.nodes.push_back(
        s_makeParameterNode(31, GN::PARAMETER_VEC3, MP_GRID_MINOR_LINE_COLOR, PinValue(GRID_DEFAULT_MINOR_LINE_COLOR)));
    graph.nodes.push_back({.id = 32, .type = GN::MIX_VEC3});
    graph.nodes.push_back({.id = 33, .type = GN::MIX_VEC3});

    graph.nodes.push_back({.id = 34, .type = GN::SURFACE_OUTPUT});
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

    GraphId graphId = MaterialManager::getSurfaceGraphManager().registerGraph(graph);
    if (graphId == INVALID_GRAPH_ID) {
        RP_CORE_ERROR("Failed to compile the grid material graph");
        return;
    }

    MaterialManager::createBuiltinMaterial("Grid Material", graphId, std::move(graph), RE_GRID_MATERIAL);
}

void MaterialManager::createDefaultMaterials()
{
    // Blender-style default surface: a bare output node resolves to white albedo, roughness 0.5,
    // metallic 0 and ao 1 from the SurfaceData fallbacks
    MaterialGraph graph;
    graph.name = "Default";
    graph.domain = GD_SURFACE;
    graph.nodes.push_back({.id = 1, .type = GraphNodeType::SURFACE_OUTPUT});
    graph.outputNodeId = 1;

    GraphId graphId = s_surfaceGraphManager->registerGraph(graph);
    if (graphId == INVALID_GRAPH_ID) {
        RP_CORE_ERROR("Failed to compile the default material graph");
        return;
    }

    createBuiltinMaterial("Default Material", graphId, std::move(graph), RE_DEFAULT_MATERIAL);
    s_pipelineManager->setDomainFallback(GD_SURFACE, graphId);

    // The same bare output in the terrain domain, so terrain starts white and is authored from there
    MaterialGraph terrainGraph;
    terrainGraph.name = "Terrain";
    terrainGraph.domain = GD_TERRAIN;
    terrainGraph.nodes.push_back({.id = 1, .type = GraphNodeType::SURFACE_OUTPUT});
    terrainGraph.outputNodeId = 1;

    GraphId terrainGraphId = s_surfaceGraphManager->registerGraph(terrainGraph);
    if (terrainGraphId == INVALID_GRAPH_ID) {
        RP_CORE_ERROR("Failed to compile the terrain material graph");
        return;
    }

    createBuiltinMaterial("Terrain Base Material", terrainGraphId, std::move(terrainGraph), RE_TERRAIN_MATERIAL);
    s_pipelineManager->setDomainFallback(GD_TERRAIN, terrainGraphId);

    s_createGltfBaseMaterial();
    s_createGridMaterial();

    s_surfaceGraphManager->writeGeneratedFiles(EnginePaths::shaderDirectory() / "glsl/generated");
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

void MaterialManager::refreshInstancesOfBase(const BaseMaterial &base)
{
    std::lock_guard<std::mutex> lock(s_instancesOfBaseMutex);
    auto it = s_instancesOfBase.find(&base);
    if (it == s_instancesOfBase.end()) {
        return;
    }
    for (MaterialInstance *instance : it->second) {
        instance->refreshFromBaseMaterial();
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
