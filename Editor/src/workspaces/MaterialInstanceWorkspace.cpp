#include "MaterialInstanceWorkspace.h"

#include "Icons.h"
#include "context/WorkspaceManager.h"
#include "panels/AssetDetailsPanel.h"
#include "panels/ViewportPanel.h"
#include "ui/ControlTooltip.h"
#include "ui/controls/IconLabelButton.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/materials/AMaterialInstance.h>
#include <rapture/assets/materials/MaterialInstance.h>

#include <array>

enum MaterialInstanceTooltip {
    MATERIAL_INSTANCE_TOOLTIP_SAVE,
    MATERIAL_INSTANCE_TOOLTIP_OPEN_BASE_MATERIAL,
    MATERIAL_INSTANCE_TOOLTIP_COUNT
};

static constexpr std::array<ControlTooltip, MATERIAL_INSTANCE_TOOLTIP_COUNT> MATERIAL_INSTANCE_TOOLTIPS = {{
    {.name = "Save", .description = "Writes the material instance and its overrides to its file"},
    {.name = "Open Base Material", .description = "Opens the base material this instance overrides, in its graph"},
}};

static constexpr float PREVIEW_SPLIT = 0.65f;

MaterialInstanceWorkspace::MaterialInstanceWorkspace(const EditorContext &context, Rapture::AssetHandle handle)
    : MaterialPreviewWorkspace(context, handle)
{
}

void MaterialInstanceWorkspace::build()
{
    Amethyst::TabBar *previewTabBar = nullptr;
    Amethyst::TabBar *detailsTabBar = nullptr;
    Amethyst::DockScope(*m_contentDock)
        .split(
            Amethyst::SplitAxis::VERTICAL, PREVIEW_SPLIT,
            [&](Amethyst::DockScope &left) { left.panel([&](Amethyst::TabBarScope &tb) { previewTabBar = &tb.component; }); },
            [&](Amethyst::DockScope &right) { right.panel([&](Amethyst::TabBarScope &tb) { detailsTabBar = &tb.component; }); });

    addPanel(std::make_unique<ViewportPanel>(m_context, ViewportOverlays{.toolbar = true, .orientationGizmo = false}), previewTabBar);
    addPanel(std::make_unique<AssetDetailsPanel>(m_context, handle()), detailsTabBar);

    showMaterialOnPreview(handle());
}

void MaterialInstanceWorkspace::buildHotbar()
{
    if (!isReadOnly()) {
        IconLabelButton *saveButton = addHotbarButton("Save", Icons::SVG_SAVE, [this]() { saveOpenAsset(); });
        ControlTooltip_attach(*saveButton, MATERIAL_INSTANCE_TOOLTIPS[MATERIAL_INSTANCE_TOOLTIP_SAVE]);
        addHotbarSeparator();
    }

    IconLabelButton *openBaseButton = addHotbarButton("Open Base Material", Icons::SVG_BASE_MATERIAL, [this]() {
        Rapture::Ref<Rapture::AMaterialInstance> instance = Rapture::AssetManager::getAsset<Rapture::AMaterialInstance>(handle());
        const Rapture::AssetHandle base = instance ? instance->getBaseMaterialHandle() : Rapture::INVALID_ASSET_HANDLE;
        if (base != Rapture::INVALID_ASSET_HANDLE) {
            m_editor.workspaces->openAsset(base);
        }
    });
    ControlTooltip_attach(*openBaseButton, MATERIAL_INSTANCE_TOOLTIPS[MATERIAL_INSTANCE_TOOLTIP_OPEN_BASE_MATERIAL]);
}
