#include "scripting/lua/LuaModuleManager.h"

#include <rapture/assets/asset_manager/AssetManager.h>

namespace Rapture::scripting {

/**
 * @brief The name a Lua file below a folder is required with, empty for one that is somewhere else
 */
static std::string s_getModuleName(const std::filesystem::path &luaFile, const std::filesystem::path &folder)
{
    std::filesystem::path relative = std::filesystem::absolute(luaFile).lexically_normal().lexically_relative(folder);
    if (relative.empty() || *relative.begin() == "..") {
        return {};
    }
    return relative.replace_extension().generic_string();
}

void LuaModuleManager::readScripts(const std::filesystem::path &folder)
{
    const std::filesystem::path root = std::filesystem::absolute(folder).lexically_normal();
    for (AssetHandle handle : AssetManager::getHandlesOfType(ASSET_SCRIPT)) {
        const std::filesystem::path luaFile = AssetManager::getAssetMetadata(handle).getSourcePath();
        std::string name = luaFile.empty() ? std::string() : s_getModuleName(luaFile, root);
        std::error_code error;
        if (name.empty() || !std::filesystem::exists(luaFile, error)) {
            continue;
        }

        AssetManager::reimportIfSourceChanged(handle);
        Ref<AScript> script = AssetManager::getAsset<AScript>(handle);
        if (!script) {
            continue;
        }

        // the extension keeps it apart from a script on an object, which goes by its bare name
        std::string sourceName = (name + std::string(AScript::SOURCE_EXTENSION)).substr(0, LUA_IDSIZE - 1);
        m_modules.insert_or_assign(std::move(name),
                                   LuaModule{.script = std::move(script), .handle = handle, .sourceName = std::move(sourceName), .value = {}});
    }
}

LuaModule *LuaModuleManager::find(std::string_view name)
{
    auto found = m_modules.find(std::string(name));
    return found != m_modules.end() ? &found->second : nullptr;
}

AssetHandle LuaModuleManager::findScriptBySourceName(std::string_view sourceName) const
{
    for (const auto &[name, module] : m_modules) {
        if (module.sourceName == sourceName) {
            return module.handle;
        }
    }
    return INVALID_ASSET_HANDLE;
}

} // namespace Rapture::scripting
