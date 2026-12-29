#ifndef RAPTURE__CONTENT_BROWSER_OPERATIONS_H
#define RAPTURE__CONTENT_BROWSER_OPERATIONS_H

#include <rapture/assets/asset_manager/AssetCommon.h>

#include <filesystem>
#include <string>
#include <string_view>

/**
 * @brief What can be done to the folders and assets the content browser shows
 */
class ContentBrowserOperations {
  public:
    /**
     * @brief A name no file or folder in a folder has yet
     * @param folder The folder the new folder goes in
     * @return The name
     */
    static std::string getUnusedFolderName(const std::filesystem::path &folder);

    /**
     * @brief A name no asset of a type in a folder has yet
     * @param folder The folder the asset goes in
     * @param baseName The name, which gets a number behind it when it is taken
     * @param type The asset's type
     * @return The name
     */
    static std::string getUnusedAssetName(const std::filesystem::path &folder, std::string_view baseName, Rapture::AssetType type);

    /**
     * @brief Creates a folder
     * @param folder The folder it goes in
     * @param name Its name
     * @return Whether it was created
     */
    static bool createFolder(const std::filesystem::path &folder, std::string_view name);

    /**
     * @brief The name an asset or folder is shown and renamed by
     * @param path The asset's file or the folder
     * @return The name
     */
    static std::string getName(const std::filesystem::path &path);

    /**
     * @brief Renames an asset or a folder
     * @param path The asset's file or the folder
     * @param name The name it takes
     */
    static void rename(const std::filesystem::path &path, std::string_view name);
};

#endif // RAPTURE__CONTENT_BROWSER_OPERATIONS_H
