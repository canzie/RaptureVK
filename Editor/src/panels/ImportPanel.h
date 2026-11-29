#ifndef RAPTURE__IMPORT_PANEL_H
#define RAPTURE__IMPORT_PANEL_H

#include <amethyst/Amethyst.h>
#include <components/popup.h>
#include <components/ui_scope.h>
#include <components/window.h>

#include <filesystem>
#include <functional>
#include <string>

class ImportPanel {
  public:
    ImportPanel(Amethyst::Window &window, const std::filesystem::path &path, const std::filesystem::path &outputFolder);
    ~ImportPanel();
    ImportPanel(const ImportPanel &) = delete;
    ImportPanel &operator=(const ImportPanel &) = delete;
    ImportPanel(ImportPanel &&) = delete;
    ImportPanel &operator=(ImportPanel &&) = delete;

    /**
     * @brief Fired after the panel has closed, for a caller awaiting the result.
     */
    std::function<void(void)> onClose;

  private:
    void build(void);

    /**
     * @brief Adds the rows that import an image as a terrain heightmap, below the output rows
     * @param root The scope the rows are added to
     */
    void buildTerrainRows(Amethyst::UIScope &root);

    void doImport(void);

    /**
     * @brief Writes the source image as a terrain asset, using the heightmap rows
     * @param output The folder the asset is written into
     * @param name The asset's name
     * @return True if the terrain was written
     */
    bool importTerrain(const std::filesystem::path &output, const std::string &name);

    void close(void);

    std::filesystem::path m_path;
    std::filesystem::path m_outputFolder;

    Amethyst::Popup *m_popup = nullptr;
    Amethyst::Frame *m_titleBar = nullptr;
    Amethyst::TextInput *m_outputInput = nullptr;
    Amethyst::TextInput *m_sampleSpacingInput = nullptr;
    Amethyst::TextInput *m_minHeightInput = nullptr;
    Amethyst::TextInput *m_maxHeightInput = nullptr;
    Amethyst::EventConnection m_popupDestroyConn;

    Amethyst::TickHandle m_tick;
    bool m_importRequested = false;
    bool m_closeRequested = false;
    bool m_createSubfolder = true;
    bool m_sourceIsImage = false;
    bool m_importAsTerrain = false;
};

#endif // RAPTURE__IMPORT_PANEL_H
