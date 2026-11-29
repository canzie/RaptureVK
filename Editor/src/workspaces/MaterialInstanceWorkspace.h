#ifndef RAPTURE__MATERIAL_INSTANCE_WORKSPACE_H
#define RAPTURE__MATERIAL_INSTANCE_WORKSPACE_H

#include "MaterialPreviewWorkspace.h"

/**
 * @brief The workspace one open material instance is tuned in, shown on a sphere beside its parameters
 */
class MaterialInstanceWorkspace : public MaterialPreviewWorkspace {
  public:
    std::string_view typeName() const override { return "MaterialInstanceWorkspace"; }
    MaterialInstanceWorkspace(const EditorContext &context, Rapture::AssetHandle handle);

  protected:
    void build() override;
    void buildHotbar() override;
};

#endif // RAPTURE__MATERIAL_INSTANCE_WORKSPACE_H
