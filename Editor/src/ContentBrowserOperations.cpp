#include "ContentBrowserOperations.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/asset_manager/AssetRegistry.h>
#include <rapture/assets/scripts/AScript.h>
#include <rapture/core/utils/Log.h>

#include <algorithm>
#include <cstdint>
#include <system_error>

// the file name an asset takes from its display name
static std::string s_getAssetFileName(std::string_view name)
{
    std::string fileName(name);
    std::ranges::replace(fileName, ' ', '_');
    return fileName;
}

static bool s_isAssetNameTaken(const std::filesystem::path &folder, const std::string &name, Rapture::AssetType type)
{
    const std::string extension(Rapture::AssetRegistry::fileExtension(type));
    const bool hasLuaFile = type == Rapture::ASSET_SCRIPT && std::filesystem::exists(folder / (name + std::string(Rapture::AScript::SOURCE_EXTENSION)));
    return hasLuaFile || std::filesystem::exists(folder / (s_getAssetFileName(name) + extension));
}

std::string ContentBrowserOperations::getUnusedFolderName(const std::filesystem::path &folder)
{
    std::string name = "Folder";
    for (uint32_t suffix = 2; std::filesystem::exists(folder / name); suffix++) {
        name = "Folder " + std::to_string(suffix);
    }
    return name;
}

std::string ContentBrowserOperations::getUnusedAssetName(const std::filesystem::path &folder, std::string_view baseName, Rapture::AssetType type)
{
    std::string name(baseName);
    for (uint32_t suffix = 2; s_isAssetNameTaken(folder, name, type); suffix++) {
        name = std::string(baseName) + " " + std::to_string(suffix);
    }
    return name;
}

bool ContentBrowserOperations::createFolder(const std::filesystem::path &folder, std::string_view name)
{
    std::error_code ec;
    std::filesystem::create_directory(folder / name, ec);
    if (ec) {
        RP_ERROR("Could not create '{}': {}", name, ec.message());
        return false;
    }
    return true;
}

std::string ContentBrowserOperations::getName(const std::filesystem::path &path)
{
    const Rapture::AssetHandle asset = Rapture::AssetManager::findAssetByPath(path);
    return asset != Rapture::INVALID_ASSET_HANDLE ? Rapture::AssetManager::getAssetMetadata(asset).getName() : path.filename().string();
}

void ContentBrowserOperations::rename(const std::filesystem::path &path, std::string_view name)
{
    const Rapture::AssetHandle asset = Rapture::AssetManager::findAssetByPath(path);
    if (asset != Rapture::INVALID_ASSET_HANDLE) {
        Rapture::AssetManager::renameAsset(asset, name);
        return;
    }

    const std::filesystem::path renamed = path.parent_path() / name;
    if (renamed == path) {
        return;
    }

    if (std::filesystem::exists(renamed)) {
        RP_ERROR("'{}' already exists", renamed.filename().string());
        return;
    }

    std::error_code ec;
    std::filesystem::rename(path, renamed, ec);
    if (ec) {
        RP_ERROR("Could not rename '{}': {}", path.filename().string(), ec.message());
        return;
    }

    Rapture::AssetManager::registerAssetDirectory(renamed);
}
