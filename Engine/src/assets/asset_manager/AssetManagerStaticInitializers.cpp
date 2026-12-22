#include <rapture/assets/asset_manager/AssetManager.h>

#include "core/utils/TextureFlattener.h"
#include "renderer/generators/textures/TextureCompressor.h"
#include <rapture/core/utils/Log.h>

namespace Rapture {

bool AssetManager::s_isInitialized = false;

AssetManagerEditor *AssetManager::s_activeAssetManager = nullptr;

EventSubscription AssetManager::s_serializeListener;
EventSubscription AssetManager::s_registerListener;

void AssetManager::shutdown()
{
    if (!s_isInitialized) {
        RP_CORE_WARN("AssetManager not initialized");
        return;
    }
    s_serializeListener.unsubscribe();
    s_registerListener.unsubscribe();
    TextureFlattener::shutdown();
    TextureCompressor::shutdown();
    delete s_activeAssetManager;
    s_isInitialized = false;
}

} // namespace Rapture
