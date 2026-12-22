#ifndef RAPTURE__MATERIAL_EDITOR_WORKSPACE_H
#define RAPTURE__MATERIAL_EDITOR_WORKSPACE_H

#include "MaterialPreviewWorkspace.h"

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/core/events/EventSignal.h>

class NodeEditorPanel;

namespace Amethyst {
class Frame;
class TextLabel;
} // namespace Amethyst

namespace Rapture {
class AMaterialInstance;
} // namespace Rapture

/**
 * @brief The workspace one open base material is authored in, its graph beside a sphere showing an instance of it
 */
class MaterialEditorWorkspace : public MaterialPreviewWorkspace {
  public:
    std::string_view typeName() const override { return "MaterialEditorWorkspace"; }
    MaterialEditorWorkspace(const EditorContext &context, Rapture::AssetHandle handle);
    ~MaterialEditorWorkspace() override;

    /**
     * @brief What the hotbar says about the graph's last compile
     */
    enum CompileStatus {
        COMPILE_STATUS_COMPILED,
        COMPILE_STATUS_CHANGED,
        COMPILE_STATUS_FAILED,
        COMPILE_STATUS_COUNT
    };

  protected:
    void build() override;
    void buildHotbar() override;

  private:
    /**
     * @brief Writes the base material to its file with its graph as drawn, whether or not it compiles
     */
    void saveGraph();

    /**
     * @brief How the open base material's graph stands before anything is edited
     * @return The status
     */
    CompileStatus getOpenCompileStatus() const;

    /**
     * @brief Shows the graph's compile status in the hotbar
     * @param status The status
     */
    void showCompileStatus(CompileStatus status);

  private:
    NodeEditorPanel *m_nodeEditor = nullptr;
    Amethyst::Frame *m_compileStatusDot = nullptr;
    Amethyst::TextLabel *m_compileStatusLabel = nullptr;
    Rapture::EventConnection m_compiledConn;
    Rapture::EventConnection m_nodeEditedConn;
    Rapture::EventConnection m_nodeValuesConn;
    Rapture::EventConnection m_parametersChangedConn;
    Rapture::Ref<Rapture::AMaterialInstance> m_previewMaterial;
};

#endif // RAPTURE__MATERIAL_EDITOR_WORKSPACE_H
