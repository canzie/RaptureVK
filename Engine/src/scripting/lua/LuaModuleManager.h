#ifndef RAPTURE__LUAMODULEMANAGER_H
#define RAPTURE__LUAMODULEMANAGER_H

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/scripts/AScript.h>

#include <sol/sol.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace Rapture::scripting {

/**
 * @brief A script other scripts can require
 */
struct LuaModule {
    Ref<AScript> script;
    AssetHandle handle = INVALID_ASSET_HANDLE;
    /// What Lua calls the module in its own messages
    std::string sourceName;
    bool hasStarted = false;
    /// What the module returned, empty until it has
    std::optional<sol::main_object> value;
};

/**
 * @brief Owns the modules of one state, as they were when they were read
 */
class LuaModuleManager {
  public:
    /**
     * @brief Reads every script below a folder
     * @param folder The folder the names of the modules start from
     */
    void readScripts(const std::filesystem::path &folder);

    /**
     * @brief Finds a module by the name it is required with
     * @param name The path of the script below the folder without its extension, such as "scripts/village"
     * @return The module, or nullptr if there is none
     */
    LuaModule *find(std::string_view name);

    /**
     * @brief Finds the script of a module by what Lua calls it
     * @param sourceName The name in Lua's messages
     * @return The script, or an invalid handle if no module is called that
     */
    AssetHandle findScriptBySourceName(std::string_view sourceName) const;

  private:
    std::unordered_map<std::string, LuaModule> m_modules;
};

} // namespace Rapture::scripting

#endif // RAPTURE__LUAMODULEMANAGER_H
