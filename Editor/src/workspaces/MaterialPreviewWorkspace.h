#ifndef RAPTURE__MATERIAL_PREVIEW_WORKSPACE_H
#define RAPTURE__MATERIAL_PREVIEW_WORKSPACE_H

#include "PreviewWorkspace.h"

#include <rapture/assets/asset_manager/Asset.h>

namespace Rapture {
class StaticMesh3D;
} // namespace Rapture

/**
 * @brief A workspace showing a material on a sphere in a lit scene of its own
 */
class MaterialPreviewWorkspace : public PreviewWorkspace {
  public:
    std::string_view tabIcon() const override;

  protected:
    /**
     * @brief Creates the workspace and its preview scene
     * @param context What the whole editor reaches
     * @param handle The asset this workspace is for
     */
    MaterialPreviewWorkspace(const EditorContext &context, Rapture::AssetHandle handle);

    /**
     * @brief Shows a material instance on the preview sphere
     * @param material The material instance asset to show
     */
    void showMaterialOnPreview(Rapture::AssetHandle material);

    /**
     * @brief Whether the open asset may be changed
     * @return True if the open asset is read-only
     */
    bool isReadOnly() const { return m_readOnly; }

  private:
    Rapture::StaticMesh3D *m_previewSphere = nullptr;
    Rapture::AssetRef m_skybox;
    bool m_readOnly = false;
};

#endif // RAPTURE__MATERIAL_PREVIEW_WORKSPACE_H
