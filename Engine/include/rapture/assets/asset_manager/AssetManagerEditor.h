#ifndef RAPTURE__ASSET_MANAGER_EDITOR_H
#define RAPTURE__ASSET_MANAGER_EDITOR_H

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/asset_manager/AssetImportData.h>
#include <rapture/assets/asset_manager/AssetManagerBase.h>
#include <rapture/core/utils/PriorityQueue.h>

namespace Rapture {

struct Telemetry;

class AssetManagerEditor : public AssetManagerBase {
  public:
    AssetManagerEditor(const Telemetry *telemetry, uint32_t framesInFlight);
    ~AssetManagerEditor();

    bool isAssetLoaded(AssetHandle handle) const;
    virtual bool isAssetHandleValid(AssetHandle handle) const override;
    virtual Asset *getAsset(AssetHandle handle) override;

    AssetMetadata &getAssetMetadata(AssetHandle handle);
    const AssetMetadata &getAssetMetadata(AssetHandle handle) const;

    /**
     * @brief Imports an external non-asset file into an owned asset
     * @param request The source file, output folder, import config and name
     * @return The imported asset, or nullptr on failure
     */
    Asset *importAsset(const AssetImportFileRequest &request);

    /**
     * @brief Imports in-memory data into an owned asset, writing its asset file
     * @param request The data, output folder, name and provenance
     * @return The imported asset, or nullptr on failure
     */
    Asset *importAsset(AssetImportDataRequest request);

    /**
     * @brief Registers an owned asset from its asset file without loading its data
     * @param path The asset file
     * @return The registered asset handle, or INVALID_ASSET_HANDLE on failure
     */
    AssetHandle registerRaptureAsset(std::filesystem::path path);

    /**
     * @brief Registers every asset file under a directory tree without loading their data
     * @param directory The directory to scan recursively
     * @return The number of newly registered assets
     */
    uint32_t registerAssetDirectory(const std::filesystem::path &directory);

    /**
     * @brief Replaces an owned asset's contents and rewrites its asset file in place
     * @param handle The asset to overwrite, which must already be registered from a file
     * @param asset The new asset value
     * @return True if the file now holds the new contents
     */
    bool updateAsset(AssetHandle handle, std::unique_ptr<Asset> asset);

    /**
     * @brief Writes a loaded asset back into its file, giving it one if it has none yet
     * @param handle The asset to write
     * @param folder Directory an asset with no file yet is written into
     * @param toolData Bytes the tool editing the asset keeps in its file, empty optional to keep the ones it has
     * @return True if the asset's file now holds its contents
     */
    bool saveAsset(AssetHandle handle, const std::filesystem::path &folder,
                   std::optional<std::span<const uint8_t>> toolData = std::nullopt);

    /**
     * @brief Renames an asset along with its file and whatever else its class keeps beside that
     * @param handle The asset to rename, which must have a file and does not have to be loaded
     * @param name The new name
     * @return True if the asset now has the name, false if nothing was changed
     */
    bool renameAsset(AssetHandle handle, std::string_view name);

    /**
     * @brief Reads the bytes the tool editing an asset keeps in its file
     * @param handle The asset
     * @return The bytes as they were saved, or empty if the asset has none
     */
    std::vector<uint8_t> readToolData(AssetHandle handle) const;

    Asset *importDefaultAsset(AssetType assetType);

    Asset *registerVirtualAsset(std::unique_ptr<Asset> asset, const std::string &virtualName, AssetType assetType);
    bool unregisterVirtualAsset(AssetHandle handle);

    /**
     * @brief Registers an engine builtin under its fixed reserved handle, recreated in code each run
     * @param handle The reserved handle
     * @param asset The built asset value
     * @param name A display name for the asset
     * @param assetType The asset type
     * @return The registered asset, or the existing one if the handle is already registered
     */
    Asset *registerReservedAsset(AssetHandle handle, std::unique_ptr<Asset> asset, const std::string &name, AssetType assetType);

    /**
     * @brief Builds every engine builtin, so a scene referencing one resolves it whatever the load order
     *
     * Runs once the buffer arenas and the material manager exist, which the builtins allocate from.
     */
    void registerBuiltinAssets();

    Asset *getVirtualAssetByName(const std::string &virtualName);
    std::vector<AssetHandle> getVirtualAssetsByType(AssetType type) const;

    /**
     * @brief Looks up the asset registered at an on-disk asset file path
     * @param path The asset file path
     * @return The asset handle, or INVALID_ASSET_HANDLE if no asset is registered there
     */
    AssetHandle findAssetByPath(const std::filesystem::path &path) const;

    /**
     * @brief Records that a file some asset was imported from has changed on disk
     *
     * Nothing is read here. The file is only noted as having moved on, for whoever next wants the
     * asset built from it to be current.
     *
     * @param sourcePath The file that changed
     */
    void markSourceChanged(const std::filesystem::path &sourcePath);

    /**
     * @brief Reads an asset again where the file it was imported from has changed since
     * @param handle The asset to bring up to date
     * @return True if the asset was read again
     */
    bool reimportIfSourceChanged(AssetHandle handle);

    void onUpdate();

    /**
     * @brief Queues an asset for an eviction check, safe to call from any thread
     * @param handle The asset to check for unloading
     */
    void requestUnload(AssetHandle handle);

  private:
    // Determine asset type from file extension
    AssetType determineAssetType(const std::string &path);

    bool evictAsset(AssetHandle handle);

    void processUnloadRequests();
    void addToColdList(AssetHandle handle, const AssetMetadata &metadata);
    void drainColdList();

    /**
     * @brief Writes the asset file for any imported asset whose load has finished
     */
    void processPendingWrites();

    /**
     * @brief Writes an asset's payload into a folder under its name and its type's extension, and records its path
     * @param handle The asset handle stored in the file
     * @param folder The output directory
     * @param metadata The asset metadata encoded into the file
     * @param payload The serialized asset bytes
     */
    void writeRaptureAssetFile(AssetHandle handle, const std::filesystem::path &folder, AssetMetadata &metadata,
                               std::span<const uint8_t> payload, std::optional<std::span<const uint8_t>> toolData = std::nullopt);

    /**
     * @brief Registers a built asset and writes its asset file
     * @param handle The asset handle
     * @param asset The built asset
     * @param metadata The asset metadata
     * @param outputFolder Directory the owned asset file is written into
     * @param payload The serialized asset bytes
     * @return The registered asset
     */
    Asset *registerImportedAsset(AssetHandle handle, std::unique_ptr<Asset> asset, std::unique_ptr<AssetMetadata> metadata,
                                 const std::filesystem::path &outputFolder, std::span<const uint8_t> payload);

    /**
     * @brief Registers an asset that is still loading, writing its asset file once the load finishes
     * @param handle The asset handle
     * @param asset The asset being loaded
     * @param metadata The asset metadata
     * @param outputFolder Directory the owned asset file is written into, empty for a type that owns no asset file
     * @return The registered asset
     */
    Asset *registerLoadingAsset(AssetHandle handle, std::unique_ptr<Asset> asset, std::unique_ptr<AssetMetadata> metadata,
                                const std::filesystem::path &outputFolder);

    /**
     * @brief Rebuilds an asset from its reload source described in the metadata
     * @param handle The asset handle
     * @param metadata The asset's metadata
     * @return The rebuilt asset, or nullptr on failure
     */
    std::unique_ptr<Asset> loadFromMetadata(AssetHandle handle, AssetMetadata &metadata);

    struct UnloadCheckQueue;

    /**
     * @brief An import whose async load must finish before its asset file can be written
     *
     * The ref pins the asset for the lifetime of the entry, so an eviction cannot destroy it before its payload is serialized.
     */
    struct PendingWrite {
        AssetRef asset;
        std::filesystem::path outputFolder;
    };

    const Telemetry *m_telemetry = nullptr;

    std::unordered_map<AssetType, AssetHandle> m_defaultAssetHandles;

    // One bucket is freed per frame as we rotate through them, so an evicted asset outlives every in-flight frame
    std::vector<std::vector<std::unique_ptr<Asset>>> m_deferredFrees;
    size_t m_deferredFreeBucket = 0;
    bool m_shuttingDown = false;

    std::unique_ptr<UnloadCheckQueue> m_pendingUnloadChecks;

    PriorityQueue<AssetHandle> m_coldList;
    bool m_coldDraining = false;

    // Hash of an asset file path to the handle registered at that path
    std::unordered_map<uint64_t, AssetHandle> m_pathIndex;

    // Hashes of the source files that have changed since whoever uses them last read them
    std::unordered_set<uint64_t> m_changedSources;

    std::vector<PendingWrite> m_pendingWrites;
};

} // namespace Rapture

#endif // RAPTURE__ASSET_MANAGER_EDITOR_H
