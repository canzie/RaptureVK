#include "assets/asset_manager/AssetCodec.h"
#include "assets/meshes/MeshPrimitives.h"
#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/assets/asset_manager/AssetManagerEditor.h>
#include <rapture/assets/asset_manager/AssetRegistry.h>
#include <rapture/assets/scripts/AScript.h>
#include <rapture/core/events/AssetEvents.h>
#include <rapture/assets/asset_manager/ReservedAssets.h>
#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/AMaterialInstance.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/MaterialInstance.h>
#include <rapture/assets/meshes/ASkeletalMesh.h>
#include <rapture/assets/meshes/AStaticMesh.h>
#include <rapture/assets/modules/AModule.h>
#include <rapture/assets/skeletons/ASkeleton.h>
#include <rapture/assets/terrains/ATerrain.h>
#include <rapture/assets/textures/ATexture.h>
#include <rapture/assets/worlds/AWorld.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/Telemetry.h>
#include <rapture/core/utils/UUID.h>
#include <rapture/gpu/textures/Texture.h>
#include <rapture/scene/instances/Instance.h>
#include <rapture/scene/instances/InstanceRegistry.h>

#include <algorithm>
#include <utility>
#include <filesystem>
#include <memory>

#include "concurrentqueue.h"

namespace Rapture {

static constexpr int32_t EVICTION_PRIORITY_LAZY = 1000; // EVICT_HINT_LAZY, drained before LAST
static constexpr int32_t EVICTION_PRIORITY_LAST = 0;    // EVICT_HINT_LAST, drained only under hard pressure

static constexpr double COLD_DRAIN_SOFT = 0.80;
static constexpr double COLD_DRAIN_STOP = 0.75;
static constexpr double COLD_DRAIN_HARD = 0.90;
static constexpr uint32_t COLD_DRAIN_CAP_SOFT = 8;
static constexpr uint32_t COLD_DRAIN_CAP_HARD = 64;

static constexpr float PRIMITIVE_SPHERE_RADIUS = 1.0f;
static constexpr uint32_t PRIMITIVE_SPHERE_SEGMENTS = 32;
static constexpr float PRIMITIVE_CAPSULE_RADIUS = 0.5f;
static constexpr float PRIMITIVE_CAPSULE_HALF_HEIGHT = 0.5f;
static constexpr uint32_t PRIMITIVE_CAPSULE_SEGMENTS = 32;

static uint64_t s_hashPath(const std::filesystem::path &path)
{
    return std::hash<std::string>{}(path.lexically_normal().generic_string());
}

/**
 * @brief The file name an asset is written under, which has no spaces where the asset's name does
 */
static std::string s_assetFileName(std::string_view name, AssetType assetType)
{
    std::string fileName(name);
    std::replace(fileName.begin(), fileName.end(), ' ', '_');
    return fileName + std::string(AssetRegistry::fileExtension(assetType));
}

static uint64_t s_assetSizeHint(const Asset &asset)
{
    if (const AStaticMesh *mesh = asset.as<AStaticMesh>()) {
        return mesh->geometry().getSizeBytes();
    }
    if (const ASkeletalMesh *mesh = asset.as<ASkeletalMesh>()) {
        return mesh->geometry().getSizeBytes();
    }
    if (const ATexture *texture = asset.as<ATexture>()) {
        return texture->texture().getSizeBytes();
    }
    return 0;
}

static int32_t s_evictionPriority(const AssetMetadata &metadata)
{
    return metadata.evictionPolicy == AssetEvictionPolicy::EVICT_HINT_LAST ? EVICTION_PRIORITY_LAST : EVICTION_PRIORITY_LAZY;
}

static std::unique_ptr<Asset> s_importFromSource(AssetMetadata &metadata, AssetHandle handle)
{
    const AssetClass *assetClass = AssetRegistry::find(metadata.assetType);
    if (assetClass == nullptr || assetClass->import == nullptr) {
        RP_CORE_ERROR("asset type {} cannot be imported from a source file", AssetRegistry::displayName(metadata.assetType));
        return nullptr;
    }

    return assetClass->import(metadata, handle);
}

static std::unique_ptr<Asset> s_deserializeAsset(const AssetMetadata &metadata, std::span<const uint8_t> payload)
{
    const AssetClass *assetClass = AssetRegistry::find(metadata.assetType);
    if (assetClass == nullptr || assetClass->deserialize == nullptr) {
        return nullptr;
    }

    return assetClass->deserialize(metadata, payload);
}

static std::unique_ptr<Asset> s_buildImportData(AssetImportDataVariant &data, std::vector<uint8_t> &payload, AssetType &type)
{
    if (auto *meshData = std::get_if<StaticMeshImportData>(&data)) {
        // the source bytes are already in hand here, so this skips the readback serialize does
        payload = AStaticMesh::serializeParams(meshData->params, meshData->materialSlots);
        type = ASSET_STATIC_MESH;
        return std::make_unique<AStaticMesh>(meshData->params, std::move(meshData->materialSlots));
    }
    if (auto *skeletalData = std::get_if<SkeletalMeshImportData>(&data)) {
        payload = ASkeletalMesh::serializeParams(skeletalData->params, skeletalData->skeleton, skeletalData->inverseBindMatrices,
                                                 skeletalData->materialSlots);
        type = ASSET_SKELETAL_MESH;
        return std::make_unique<ASkeletalMesh>(skeletalData->params, skeletalData->skeleton,
                                               std::move(skeletalData->inverseBindMatrices),
                                               std::move(skeletalData->materialSlots));
    }
    if (auto *moduleData = std::get_if<ModuleImportData>(&data)) {
        std::string text = moduleData->document->toText();
        payload.assign(text.begin(), text.end());
        type = ASSET_MODULE;
        return std::make_unique<AModule>(std::move(moduleData->document));
    }
    if (auto *materialData = std::get_if<BaseMaterialImportData>(&data)) {
        payload = materialData->material->serialize();
        type = ASSET_MATERIAL;
        return std::make_unique<AMaterial>(std::move(materialData->material));
    }
    if (auto *instanceData = std::get_if<MaterialInstanceImportData>(&data)) {
        payload = instanceData->instance->serialize();
        type = ASSET_MATERIAL_INSTANCE;
        return std::make_unique<AMaterialInstance>(std::move(instanceData->instance));
    }
    if (auto *worldData = std::get_if<WorldImportData>(&data)) {
        payload = worldData->world->serialize();
        type = ASSET_WORLD;
        return std::make_unique<AWorld>(std::move(worldData->world));
    }
    if (auto *skeletonData = std::get_if<SkeletonImportData>(&data)) {
        auto skeleton = std::make_unique<ASkeleton>(std::move(skeletonData->skeleton));
        payload = skeleton->serialize();
        type = ASSET_SKELETON;
        return skeleton;
    }
    if (auto *terrainData = std::get_if<TerrainImportData>(&data)) {
        auto terrain = std::make_unique<ATerrain>(std::move(terrainData->terrain));
        payload = terrain->serialize();
        type = ASSET_TERRAIN;
        return terrain;
    }

    type = ASSET_NONE;
    return nullptr;
}

struct AssetManagerEditor::UnloadCheckQueue {
    moodycamel::ConcurrentQueue<AssetHandle> handles;
};

AssetManagerEditor::AssetManagerEditor(const Telemetry *telemetry, uint32_t framesInFlight)
    : AssetManagerBase(), m_telemetry(telemetry), m_deferredFrees(static_cast<size_t>(framesInFlight) + 1),
      m_pendingUnloadChecks(std::make_unique<UnloadCheckQueue>())
{
}

AssetManagerEditor::~AssetManagerEditor()
{
    m_shuttingDown = true;
    // The pending writes hold refs into the assets and their metadata, so they have to go first
    m_pendingWrites.clear();
    m_deferredFrees.clear();
    m_assets.clear();
    m_defaultAssetHandles.clear();
}

bool AssetManagerEditor::isAssetHandleValid(AssetHandle handle) const
{
    return m_assets.find(handle) != nullptr;
}

bool AssetManagerEditor::isAssetLoaded(AssetHandle handle) const
{
    const AssetSlot *slot = m_assets.find(handle);
    return slot != nullptr && slot->isLoaded();
}

Asset *AssetManagerEditor::getAsset(AssetHandle handle)
{
    AssetSlot *slot = m_assets.find(handle);
    if (slot == nullptr) {
        RP_CORE_ERROR("Invalid asset handle {}, it is not registered", handle);
        return nullptr;
    }

    if (slot->isLoaded()) {
        return slot->asset.get();
    }

    AssetMetadata &metadata = *slot->metadata;
    if (!metadata) {
        RP_CORE_ERROR("Invalid asset metadata, import asset first");
        return nullptr;
    }

    std::unique_ptr<Asset> asset = loadFromMetadata(handle, metadata);
    if (!asset) {
        RP_CORE_ERROR("Failed to load asset '{}'", metadata.getName());
        return nullptr;
    }

    slot->asset = std::move(asset);
    metadata.sizeHintBytes = s_assetSizeHint(*slot->asset);
    return slot->asset.get();
}

AssetMetadata &AssetManagerEditor::getAssetMetadata(AssetHandle handle)
{
    AssetSlot *slot = m_assets.find(handle);
    if (slot != nullptr) {
        return *slot->metadata;
    }
    return AssetMetadata::null;
}

const AssetMetadata &AssetManagerEditor::getAssetMetadata(AssetHandle handle) const
{
    const AssetSlot *slot = m_assets.find(handle);
    if (slot != nullptr) {
        return *slot->metadata;
    }
    return AssetMetadata::const_null;
}

Asset *AssetManagerEditor::importAsset(const AssetImportFileRequest &request)
{
    if (request.source.empty()) {
        RP_CORE_ERROR("Import source path is empty");
        return nullptr;
    }

    if (AssetRegistry::isRaptureExtension(request.source.extension().string())) {
        RP_CORE_ERROR("importAsset expects an external file, use registerRaptureAsset for '{}'", request.source.string());
        return nullptr;
    }

    AssetType assetType = determineAssetType(request.source.string());

    // A reimport of the same source with the same config lands on the same type, so only that bucket can hold it
    for (const AssetSlot &slot : m_assets.ofType(assetType)) {
        if (slot.metadata->getSourcePath() == request.source && slot.metadata->importConfig == request.config) {
            return getAsset(slot.handle);
        }
    }

    auto metadata = std::make_unique<AssetMetadata>();
    metadata->storageType = AssetStorageType::DISK;
    metadata->provenance = AssetProvenance{.sourcePath = request.source};
    metadata->name = request.name.empty() ? request.source.stem().string() : request.name;
    metadata->assetType = assetType;
    metadata->importConfig = request.config;

    AssetHandle handle = UUIDGenerator::Generate();
    std::unique_ptr<Asset> asset = s_importFromSource(*metadata, handle);
    if (asset == nullptr) {
        RP_CORE_ERROR("Failed to import asset: {}", request.source.string());
        return nullptr;
    }

    return registerLoadingAsset(handle, std::move(asset), std::move(metadata), request.output);
}

Asset *AssetManagerEditor::importAsset(AssetImportDataRequest request)
{
    std::vector<uint8_t> payload;
    AssetType type = ASSET_NONE;
    std::unique_ptr<Asset> value = s_buildImportData(request.data, payload, type);
    if (type == ASSET_NONE) {
        RP_CORE_ERROR("Unsupported asset import data for '{}'", request.name);
        return nullptr;
    }

    AssetHandle handle = UUIDGenerator::Generate();
    std::unique_ptr<Asset> asset = std::move(value);
    asset->setHandle(handle);
    asset->setStatus(AssetStatus::LOADED);

    auto metadata = std::make_unique<AssetMetadata>();
    metadata->assetType = type;
    metadata->storageType = AssetStorageType::DISK;
    metadata->name = request.name;
    metadata->provenance = std::move(request.provenance);

    // recorded on the metadata so an asset can be filtered by class while its payload is evicted
    if (AModule *module = asset->as<AModule>()) {
        metadata->authoredClass = InstanceRegistry::find(Instance::readClassName(module->document().rootView()));
    }

    return registerImportedAsset(handle, std::move(asset), std::move(metadata), request.output, payload);
}

AssetHandle AssetManagerEditor::registerRaptureAsset(std::filesystem::path path)
{
    if (!AssetRegistry::isRaptureExtension(path.extension().string())) {
        RP_CORE_ERROR("registerRaptureAsset expects a Rapture asset file: {}", path.string());
        return INVALID_ASSET_HANDLE;
    }

    auto info = AssetCodec::readRaptureAssetInfo(path);
    if (!info || !info->metadata) {
        RP_CORE_ERROR("Failed to read the header of: {}", path.string());
        return INVALID_ASSET_HANDLE;
    }

    AssetHandle handle = info->uuid;

    AssetSlot *existing = m_assets.find(handle);
    if (existing == nullptr) {
        info->metadata->assetPath = path;
        m_assets.insert(handle, std::move(info->metadata));
    } else {
        // a file found somewhere else was moved, and the files it names are relative to where it is
        m_pathIndex.erase(s_hashPath(existing->metadata->assetPath));
        existing->metadata->assetPath = path;
        existing->metadata->provenance = std::move(info->metadata->provenance);
    }
    m_pathIndex[s_hashPath(path)] = handle;

    return handle;
}

uint32_t AssetManagerEditor::registerAssetDirectory(const std::filesystem::path &directory)
{
    std::error_code ec;
    if (!std::filesystem::exists(directory, ec)) {
        return 0;
    }

    uint32_t registered = 0;
    for (std::filesystem::recursive_directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file() || !AssetRegistry::isRaptureExtension(it->path().extension().string())) {
            continue;
        }
        if (registerRaptureAsset(it->path()) != INVALID_ASSET_HANDLE) {
            ++registered;
        }
    }

    RP_CORE_INFO("Registered {} assets from '{}'", registered, directory.string());
    return registered;
}

Asset *AssetManagerEditor::importDefaultAsset(AssetType assetType)
{
    auto it = m_defaultAssetHandles.find(assetType);
    if (it != m_defaultAssetHandles.end()) {
        AssetHandle existingHandle = it->second;
        // Verify the asset is still loaded and valid
        if (isAssetLoaded(existingHandle)) {
            return getAsset(existingHandle);
        } else {
            // Asset was unloaded somehow, remove the handle and recreate
            RP_CORE_WARN("Default {} asset was unloaded, recreating", AssetRegistry::displayName(assetType));
            m_defaultAssetHandles.erase(it);
        }
    }

    switch (assetType) {
    case ASSET_TEXTURE: {
        auto defaultTexture = Texture::createDefaultWhiteTexture();
        if (!defaultTexture) {
            RP_CORE_ERROR("Failed to create default white texture");
            return nullptr;
        }

        Asset *asset = registerReservedAsset(RE_WHITE_TEXTURE, std::make_unique<ATexture>(std::move(defaultTexture)),
                                             "<default_white_texture>", ASSET_TEXTURE);
        if (asset != nullptr) {
            m_defaultAssetHandles[assetType] = asset->handle();
        }
        return asset;
    }
    case ASSET_MATERIAL_INSTANCE: {
        auto baseMaterial = MaterialManager::getMaterial("Default Material");
        if (!baseMaterial) {
            RP_CORE_ERROR("Failed to get default material");
            return nullptr;
        }

        auto defaultMaterial = std::make_unique<MaterialInstance>(baseMaterial, "Default");
        Asset *asset =
            registerReservedAsset(RE_DEFAULT_MATERIAL_INSTANCE, std::make_unique<AMaterialInstance>(std::move(defaultMaterial)),
                                  "<default_material>", ASSET_MATERIAL_INSTANCE);
        if (asset != nullptr) {
            m_defaultAssetHandles[assetType] = asset->handle();
        }
        return asset;
    }
    default:
        RP_CORE_WARN("Default asset type {} not implemented", AssetRegistry::displayName(assetType));
        return nullptr;
    }
}

AssetType AssetManagerEditor::determineAssetType(const std::string &path)
{
    std::filesystem::path filePath(path);
    std::string extension = filePath.extension().string();

    for (char &c : extension) {
        c = std::tolower(c);
    }

    if (extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".tga" || extension == ".bmp" ||
        extension == ".hdr") {
        return ASSET_TEXTURE;
    } else if (extension == ".cubemap") {
        return ASSET_CUBEMAP;
    } else if (extension == ".gltf" || extension == ".glb" || extension == ".fbx") {
        return ASSET_MODULE;
    } else if (extension == ".rmat") {
        return ASSET_MATERIAL;
    } else if (extension == ".spv" || extension == ".glsl") {
        return ASSET_SHADER;
    } else if (extension == AScript::SOURCE_EXTENSION) {
        return ASSET_SCRIPT;
    }

    RP_CORE_WARN("Unknown asset type for extension: {}", extension);
    return ASSET_NONE;
}

Asset *AssetManagerEditor::registerVirtualAsset(std::unique_ptr<Asset> assetValue, const std::string &virtualName,
                                                AssetType assetType)
{
    if (assetValue == nullptr) {
        RP_CORE_ERROR("there is no asset to register under '{}'", virtualName);
        return nullptr;
    }

    if (virtualName.empty()) {
        RP_CORE_ERROR("Virtual name cannot be empty");
        return nullptr;
    }

    for (const AssetSlot &slot : m_assets.ofType(assetType)) {
        if (slot.metadata->isVirtualAsset() && slot.metadata->name == virtualName) {
            RP_CORE_WARN("Virtual asset with name '{}' already exists", virtualName);
            return nullptr;
        }
    }

    AssetHandle handle = UUIDGenerator::Generate();
    std::unique_ptr<Asset> asset = std::move(assetValue);
    asset->setHandle(handle);
    asset->setStatus(AssetStatus::LOADED); // Virtual assets are immediately loaded

    auto metadata = std::make_unique<AssetMetadata>();
    metadata->assetType = assetType;
    metadata->storageType = AssetStorageType::VIRTUAL;
    metadata->name = virtualName;
    metadata->sizeHintBytes = s_assetSizeHint(*asset);

    AssetSlot &slot = m_assets.insert(handle, std::move(metadata));
    slot.asset = std::move(asset);

    RP_CORE_INFO("Registered virtual {} asset: '{}'", AssetRegistry::displayName(assetType), virtualName);
    return slot.asset.get();
}

Asset *AssetManagerEditor::registerReservedAsset(AssetHandle handle, std::unique_ptr<Asset> assetValue, const std::string &name,
                                                 AssetType assetType)
{
    if (!Asset_isReserved(handle)) {
        RP_CORE_ERROR("registerReservedAsset called with a non-reserved handle {}", handle);
        return nullptr;
    }

    if (assetValue == nullptr) {
        RP_CORE_ERROR("there is no asset to register under '{}'", name);
        return nullptr;
    }

    if (AssetSlot *existing = m_assets.find(handle); existing != nullptr && existing->asset != nullptr) {
        return existing->asset.get();
    }

    std::unique_ptr<Asset> asset = std::move(assetValue);
    asset->setHandle(handle);
    asset->setStatus(AssetStatus::LOADED);

    auto metadata = std::make_unique<AssetMetadata>();
    metadata->assetType = assetType;
    metadata->storageType = AssetStorageType::VIRTUAL;
    metadata->name = name;
    metadata->sizeHintBytes = s_assetSizeHint(*asset);
    metadata->readOnly = true;

    AssetSlot &slot = m_assets.insert(handle, std::move(metadata));
    slot.asset = std::move(asset);
    return slot.asset.get();
}

std::unique_ptr<Asset> AssetManagerEditor::loadFromMetadata(AssetHandle handle, AssetMetadata &metadata)
{
    // a class without a payload reader is read from its source file every time
    const AssetClass *assetClass = AssetRegistry::find(metadata.assetType);
    if (assetClass != nullptr && assetClass->deserialize != nullptr && !metadata.assetPath.empty() &&
        std::filesystem::exists(metadata.assetPath)) {
        std::vector<uint8_t> payload = AssetCodec::readRaptureAssetPayload(metadata.assetPath);
        if (std::unique_ptr<Asset> asset = s_deserializeAsset(metadata, payload)) {
            asset->setHandle(handle);
            asset->setStatus(AssetStatus::LOADED);
            asset->onLoaded();
            return asset;
        }
        RP_CORE_WARN("Failed to load '{}' from its asset file, falling back to the source file", metadata.getName());
    }

    return s_importFromSource(metadata, handle);
}

Asset *AssetManagerEditor::registerImportedAsset(AssetHandle handle, std::unique_ptr<Asset> asset,
                                                 std::unique_ptr<AssetMetadata> metadata, const std::filesystem::path &outputFolder,
                                                 std::span<const uint8_t> payload)
{
    metadata->sizeHintBytes = s_assetSizeHint(*asset);

    if (outputFolder.empty()) {
        RP_CORE_ERROR("No output folder provided for '{}'", metadata->name);
    } else {
        writeRaptureAssetFile(handle, outputFolder, *metadata, payload);
    }

    AssetSlot &slot = m_assets.insert(handle, std::move(metadata));
    slot.asset = std::move(asset);
    return slot.asset.get();
}

Asset *AssetManagerEditor::registerLoadingAsset(AssetHandle handle, std::unique_ptr<Asset> asset,
                                                std::unique_ptr<AssetMetadata> metadata, const std::filesystem::path &outputFolder)
{
    metadata->sizeHintBytes = s_assetSizeHint(*asset);

    // Shaders keep their native format, everything else is expected to own an asset file
    bool wantsAssetFile = !outputFolder.empty();
    if (!wantsAssetFile && metadata->assetType != ASSET_SHADER) {
        RP_CORE_ERROR("No output folder provided for '{}'", metadata->name);
    }

    AssetSlot &slot = m_assets.insert(handle, std::move(metadata));
    slot.asset = std::move(asset);

    if (wantsAssetFile) {
        m_pendingWrites.push_back({AssetRef(slot.asset.get()), outputFolder});
    }

    return slot.asset.get();
}

bool AssetManagerEditor::unregisterVirtualAsset(AssetHandle handle)
{
    AssetSlot *slot = m_assets.find(handle);
    if (slot == nullptr) {
        RP_CORE_WARN("Asset handle not found in registry");
        return false;
    }

    if (!slot->metadata->isVirtualAsset()) {
        RP_CORE_ERROR("Cannot unregister non-virtual asset: {}", slot->metadata->name);
        return false;
    }

    // The name is read after the erase, so it cannot stay a reference into the metadata being dropped
    std::string name = slot->metadata->name;
    m_assets.erase(handle);

    RP_CORE_INFO("Unregistered virtual asset: '{}'", name);
    return true;
}

void AssetManagerEditor::registerBuiltinAssets()
{
    registerReservedAsset(RE_PRIMITIVE_CUBE_MESH, std::make_unique<AStaticMesh>(Primitives::CreateCube()), "<cube>",
                          ASSET_STATIC_MESH);
    registerReservedAsset(
        RE_PRIMITIVE_SPHERE_MESH,
        std::make_unique<AStaticMesh>(Primitives::CreateSphere(PRIMITIVE_SPHERE_RADIUS, PRIMITIVE_SPHERE_SEGMENTS)), "<sphere>",
        ASSET_STATIC_MESH);
    registerReservedAsset(RE_PRIMITIVE_PLANE_MESH, std::make_unique<AStaticMesh>(Primitives::CreatePlane()), "<plane>",
                          ASSET_STATIC_MESH);
    registerReservedAsset(RE_PRIMITIVE_CAPSULE_MESH,
                          std::make_unique<AStaticMesh>(Primitives::CreateCapsule(
                              PRIMITIVE_CAPSULE_RADIUS, PRIMITIVE_CAPSULE_HALF_HEIGHT, PRIMITIVE_CAPSULE_SEGMENTS)),
                          "<capsule>", ASSET_STATIC_MESH);

    importDefaultAsset(ASSET_TEXTURE);
    importDefaultAsset(ASSET_MATERIAL_INSTANCE);

    auto gridMaterial = MaterialManager::getMaterial("Grid Material");
    if (gridMaterial) {
        registerReservedAsset(RE_GRID_MATERIAL_INSTANCE,
                              std::make_unique<AMaterialInstance>(std::make_unique<MaterialInstance>(gridMaterial, "Grid")),
                              "<grid>", ASSET_MATERIAL_INSTANCE);
    } else {
        RP_CORE_ERROR("grid material was not created at startup, so it has no instance to draw with");
    }
}

Asset *AssetManagerEditor::getVirtualAssetByName(const std::string &virtualName)
{
    for (int type = 0; type < ASSET_TYPE_COUNT; ++type) {
        for (const AssetSlot &slot : m_assets.ofType(static_cast<AssetType>(type))) {
            if (slot.metadata->isVirtualAsset() && slot.metadata->name == virtualName) {
                return getAsset(slot.handle);
            }
        }
    }
    return nullptr;
}

std::vector<AssetHandle> AssetManagerEditor::getVirtualAssetsByType(AssetType type) const
{
    std::vector<AssetHandle> result;
    for (const AssetSlot &slot : m_assets.ofType(type)) {
        if (slot.metadata->isVirtualAsset()) {
            result.push_back(slot.handle);
        }
    }
    return result;
}

AssetHandle AssetManagerEditor::findAssetByPath(const std::filesystem::path &path) const
{
    auto it = m_pathIndex.find(s_hashPath(path));
    if (it == m_pathIndex.end()) {
        return INVALID_ASSET_HANDLE;
    }

    // Guard against the rare hash collision by confirming the stored path matches
    const AssetMetadata &metadata = getAssetMetadata(it->second);
    if (metadata.assetPath.lexically_normal() != path.lexically_normal()) {
        return INVALID_ASSET_HANDLE;
    }
    return it->second;
}

void AssetManagerEditor::markSourceChanged(const std::filesystem::path &sourcePath)
{
    // the hash alone, since a collision only costs whoever asks an extra read of a file that is
    // already on disk, and the paths themselves would sit here for the life of the project
    m_changedSources.insert(s_hashPath(sourcePath));
}

bool AssetManagerEditor::reimportIfSourceChanged(AssetHandle handle)
{
    AssetSlot *slot = m_assets.find(handle);
    if (slot == nullptr || slot->asset == nullptr || slot->metadata == nullptr) {
        return false;
    }

    std::filesystem::path sourcePath = slot->metadata->getSourcePath();
    if (sourcePath.empty()) {
        return false;
    }

    auto it = m_changedSources.find(s_hashPath(sourcePath));
    if (it == m_changedSources.end()) {
        return false;
    }

    m_changedSources.erase(it);

    if (!slot->asset->reimport(*slot->metadata)) {
        return false;
    }

    RP_CORE_INFO("Read '{}' again, '{}' had changed", slot->metadata->getName(), sourcePath.string());
    return true;
}

void AssetManagerEditor::onUpdate()
{
    m_deferredFreeBucket = (m_deferredFreeBucket + 1) % m_deferredFrees.size();

    std::vector<std::unique_ptr<Asset>> toFree = std::move(m_deferredFrees[m_deferredFreeBucket]);
    m_deferredFrees[m_deferredFreeBucket].clear();

    processUnloadRequests();
    processPendingWrites();
    drainColdList();

    toFree.clear();
}

void AssetManagerEditor::processPendingWrites()
{
    for (size_t i = 0; i < m_pendingWrites.size();) {
        Asset *asset = m_pendingWrites[i].asset.get();

        bool finished = true;
        if (asset != nullptr) {
            AssetHandle handle = asset->handle();
            AssetMetadata &metadata = getAssetMetadata(handle);
            AssetStatus status = asset->status();
            if (status == AssetStatus::LOADED) {
                writeRaptureAssetFile(handle, m_pendingWrites[i].outputFolder, metadata, asset->serialize());
            } else if (status == AssetStatus::FAILED) {
                RP_CORE_WARN("Dropping the deferred asset file write for '{}' ({}), its load failed", metadata.getName(),
                             AssetRegistry::displayName(metadata.assetType));
            } else {
                finished = false;
            }
        }

        if (finished) {
            m_pendingWrites[i] = std::move(m_pendingWrites.back());
            m_pendingWrites.pop_back();
        } else {
            ++i;
        }
    }
}

bool AssetManagerEditor::updateAsset(AssetHandle handle, std::unique_ptr<Asset> asset)
{
    AssetSlot *slot = m_assets.find(handle);
    if (slot == nullptr) {
        RP_CORE_ERROR("cannot update unregistered asset {}", handle);
        return false;
    }

    AssetMetadata &metadata = *slot->metadata;
    if (metadata.assetPath.empty()) {
        RP_CORE_ERROR("'{}' has no file to update", metadata.getName());
        return false;
    }

    slot->asset = std::move(asset);

    Asset &loadedAsset = *slot->asset;
    loadedAsset.setHandle(handle);
    loadedAsset.setStatus(AssetStatus::LOADED);

    std::vector<uint8_t> payload = loadedAsset.serialize();
    if (payload.empty()) {
        RP_CORE_ERROR("Failed to serialize '{}'", metadata.getName());
        return false;
    }

    if (!AssetCodec::writeRaptureAsset(metadata.assetPath, handle, metadata, payload)) {
        RP_CORE_ERROR("Failed to write asset file for '{}'", metadata.getName());
        return false;
    }

    return true;
}

bool AssetManagerEditor::saveAsset(AssetHandle handle, const std::filesystem::path &folder,
                                   std::optional<std::span<const uint8_t>> toolData)
{
    AssetSlot *slot = m_assets.find(handle);
    if (slot == nullptr || slot->asset == nullptr) {
        RP_CORE_ERROR("cannot save asset {}, it holds nothing", handle);
        return false;
    }

    AssetMetadata &metadata = *slot->metadata;
    if (metadata.readOnly) {
        RP_CORE_WARN("'{}' is read-only and is not saved", metadata.getName());
        return false;
    }
    std::vector<uint8_t> payload = slot->asset->serialize();

    if (metadata.assetPath.empty()) {
        metadata.storageType = AssetStorageType::DISK;
        writeRaptureAssetFile(handle, folder, metadata, payload, toolData);
        return !metadata.assetPath.empty();
    }

    if (!AssetCodec::writeRaptureAsset(metadata.assetPath, handle, metadata, payload, toolData)) {
        RP_CORE_ERROR("Failed to write asset file for '{}'", metadata.getName());
        return false;
    }
    return true;
}

bool AssetManagerEditor::renameAsset(AssetHandle handle, std::string_view name)
{
    AssetSlot *slot = m_assets.find(handle);
    if (slot == nullptr) {
        RP_CORE_ERROR("cannot rename unregistered asset {}", handle);
        return false;
    }

    AssetMetadata &metadata = *slot->metadata;
    if (metadata.readOnly || metadata.assetPath.empty()) {
        RP_CORE_ERROR("'{}' has no file of its own to rename", metadata.getName());
        return false;
    }
    if (name.empty() || name.find_first_of("/\\") != std::string_view::npos) {
        RP_CORE_ERROR("'{}' is not a name an asset can have", name);
        return false;
    }

    const std::filesystem::path oldPath = metadata.assetPath;
    const std::filesystem::path newPath = oldPath.parent_path() / s_assetFileName(name, metadata.assetType);
    std::error_code ec;
    if (newPath != oldPath && std::filesystem::exists(newPath, ec)) {
        RP_CORE_ERROR("'{}' already exists", newPath.string());
        return false;
    }

    const AssetClass *assetClass = AssetRegistry::find(metadata.assetType);
    const std::string oldSourceName = metadata.getSourcePath().stem().string();
    if (assetClass->rename != nullptr && !assetClass->rename(metadata, name)) {
        return false;
    }

    const std::string oldName = std::exchange(metadata.name, std::string(name));
    if (!AssetCodec::rewriteRaptureAsset(oldPath, newPath, metadata)) {
        RP_CORE_ERROR("Could not rename '{}'", oldName);
        metadata.name = oldName;
        if (assetClass->rename != nullptr) {
            assetClass->rename(metadata, oldSourceName);
        }
        return false;
    }

    if (newPath != oldPath) {
        std::filesystem::remove(oldPath, ec);
        if (ec) {
            RP_CORE_WARN("Could not remove '{}': {}", oldPath.string(), ec.message());
        }
        m_pathIndex.erase(s_hashPath(oldPath));
        m_pathIndex[s_hashPath(newPath)] = handle;
        metadata.assetPath = newPath;
    }
    AssetEvents::onAssetRenamed().publish(handle);
    return true;
}

std::vector<uint8_t> AssetManagerEditor::readToolData(AssetHandle handle) const
{
    const AssetSlot *slot = m_assets.find(handle);
    if (slot == nullptr || slot->metadata->assetPath.empty()) {
        return {};
    }
    return AssetCodec::readRaptureAssetToolData(slot->metadata->assetPath);
}

void AssetManagerEditor::writeRaptureAssetFile(AssetHandle handle, const std::filesystem::path &folder, AssetMetadata &metadata,
                                               std::span<const uint8_t> payload, std::optional<std::span<const uint8_t>> toolData)
{
    std::filesystem::path output = folder / s_assetFileName(metadata.getName(), metadata.assetType);
    if (AssetCodec::writeRaptureAsset(output, handle, metadata, payload, toolData)) {
        metadata.assetPath = output;
        m_pathIndex[s_hashPath(output)] = handle;
    } else {
        RP_CORE_ERROR("Failed to write asset file for '{}'", metadata.getName());
    }
}

void AssetManagerEditor::processUnloadRequests()
{
    std::vector<AssetHandle> stillLoading;
    AssetHandle handle;
    while (m_pendingUnloadChecks->handles.try_dequeue(handle)) {
        const AssetSlot *slot = m_assets.find(handle);
        // a handle released to zero twice before this runs is queued twice, and the first check already evicted it
        if (slot == nullptr || slot->asset == nullptr) {
            continue;
        }

        AssetStatus status = slot->asset->status();
        if (status == AssetStatus::REQUESTED || status == AssetStatus::LOADING) {
            stillLoading.push_back(handle);
            continue;
        }

        const AssetMetadata &metadata = *slot->metadata;
        if (slot->asset->useCount() != 0) {
            continue;
        }

        if (metadata.evictionPolicy == AssetEvictionPolicy::EVICT_IMMEDIATE) {
            evictAsset(handle);
        } else {
            addToColdList(handle, metadata);
        }
    }

    for (AssetHandle h : stillLoading) {
        m_pendingUnloadChecks->handles.enqueue(h);
    }
}

void AssetManagerEditor::addToColdList(AssetHandle handle, const AssetMetadata &metadata)
{
    m_coldList.push(handle, s_evictionPriority(metadata));
}

void AssetManagerEditor::drainColdList()
{
    if (m_telemetry == nullptr || m_telemetry->vramBudgetBytes == 0 || m_coldList.empty()) {
        return;
    }

    double usage = static_cast<double>(m_telemetry->vramUsedBytes) / static_cast<double>(m_telemetry->vramBudgetBytes);
    if (usage < COLD_DRAIN_STOP) {
        m_coldDraining = false;
    } else if (usage > COLD_DRAIN_SOFT) {
        m_coldDraining = true;
    }

    bool hard = usage > COLD_DRAIN_HARD;
    if (!m_coldDraining && !hard) {
        return;
    }

    uint32_t cap = hard ? COLD_DRAIN_CAP_HARD : COLD_DRAIN_CAP_SOFT;
    uint32_t drained = 0;
    while (!m_coldList.empty() && drained < cap) {
        AssetHandle handle = m_coldList.front();
        const AssetMetadata &metadata = getAssetMetadata(handle);

        if (!hard && metadata.evictionPolicy == AssetEvictionPolicy::EVICT_HINT_LAST) {
            break;
        }

        m_coldList.pop();

        const AssetSlot *slot = m_assets.find(handle);
        if (slot == nullptr || slot->asset == nullptr || slot->asset->useCount() != 0) {
            continue;
        }

        evictAsset(handle);
        ++drained;
    }
}

bool AssetManagerEditor::evictAsset(AssetHandle handle)
{
    AssetSlot *slot = m_assets.find(handle);
    if (slot == nullptr || slot->asset == nullptr) {
        return false;
    }

    // Engine builtins live under reserved handles and are never evicted
    if (Asset_isReserved(handle)) {
        return false;
    }

    const AssetMetadata &metadata = *slot->metadata;
    uint32_t refCount = slot->asset->useCount();
    if (refCount != 0) {
        RP_CORE_WARN("Cannot unload asset({}) still in use, {} references remain", AssetRegistry::displayName(metadata.assetType),
                     refCount);
        return false;
    }

    RP_CORE_INFO("Evicting {} asset '{}'", AssetRegistry::displayName(metadata.assetType), metadata.name);
    bool isVirtual = metadata.isVirtualAsset();

    m_deferredFrees[m_deferredFreeBucket].push_back(std::move(slot->asset));

    // A virtual asset has no file to reload from, so dropping its payload drops its registration too
    if (isVirtual) {
        m_assets.erase(handle);
    }

    return true;
}

void AssetManagerEditor::requestUnload(AssetHandle handle)
{
    if (m_shuttingDown) {
        return;
    }
    m_pendingUnloadChecks->handles.enqueue(handle);
}

} // namespace Rapture
