#include "MaterialEditorWorkspace.h"

#include "Icons.h"
#include "panels/MaterialDetailsPanel.h"
#include "panels/MaterialParametersPanel.h"
#include "panels/NodeEditorPanel.h"
#include "panels/ViewportPanel.h"
#include "ui/ControlTooltip.h"
#include "ui/controls/IconLabelButton.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/AMaterialInstance.h>
#include <rapture/assets/materials/MaterialInstance.h>
#include <rapture/core/utils/Log.h>

#include <components/extensions/ui_list_layout.h>
#include <components/text_label.h>
#include <components/ui_scope.h>

#include <array>
#include <format>
#include <string>

enum MaterialEditorTooltip {
    MATERIAL_EDITOR_TOOLTIP_COMPILE,
    MATERIAL_EDITOR_TOOLTIP_SAVE,
    MATERIAL_EDITOR_TOOLTIP_COUNT
};

static constexpr std::array<ControlTooltip, MATERIAL_EDITOR_TOOLTIP_COUNT> MATERIAL_EDITOR_TOOLTIPS = {{
    {.name = "Compile", .description = "Builds the material's shader from its graph"},
    {.name = "Save", .description = "Writes the base material and its graph as drawn to its file, compiled or not"},
}};

static constexpr float SIDE_COLUMN_SPLIT = 0.28f;
static constexpr float PREVIEW_SPLIT = 0.45f;
static constexpr float PARAMETERS_SPLIT = 0.35f;

static constexpr std::string_view COMPILE_BUTTON_CLASS = "hotbar-primary-button";
static constexpr std::string_view STATUS_NOTE_CLASS = "compile-status-note";
static constexpr float COMPILE_STATUS_DOT_SIZE = 8.0f;
static constexpr float COMPILE_STATUS_GAP = 8.0f;
static constexpr std::array<std::string_view, MaterialEditorWorkspace::COMPILE_STATUS_COUNT> COMPILE_STATUS_DOT_CLASSES = {
    "compile-status-compiled",
    "compile-status-changed",
    "compile-status-failed",
};

MaterialEditorWorkspace::MaterialEditorWorkspace(const EditorContext &context, Rapture::AssetHandle handle)
    : MaterialPreviewWorkspace(context, handle)
{
    Rapture::Ref<Rapture::AMaterial> base = Rapture::AssetManager::getAsset<Rapture::AMaterial>(handle);
    if (!base) {
        RP_ERROR("'{}' holds no base material, its preview stays empty", assetName());
        return;
    }

    const std::string previewName = std::string(assetName()) + " Preview";
    auto instance = std::make_unique<Rapture::MaterialInstance>(std::move(base), previewName);
    m_previewMaterial = Rapture::AssetManager::registerVirtualAsset(std::make_unique<Rapture::AMaterialInstance>(std::move(instance)),
                                                                    previewName, Rapture::ASSET_MATERIAL_INSTANCE)
                            .as<Rapture::AMaterialInstance>();
}

MaterialEditorWorkspace::~MaterialEditorWorkspace() = default;

void MaterialEditorWorkspace::build()
{
    Amethyst::TabBar *previewTabBar = nullptr;
    Amethyst::TabBar *parametersTabBar = nullptr;
    Amethyst::TabBar *detailsTabBar = nullptr;
    Amethyst::TabBar *graphTabBar = nullptr;
    Amethyst::DockScope(*m_contentDock)
        .split(
            Amethyst::SplitAxis::VERTICAL, SIDE_COLUMN_SPLIT,
            [&](Amethyst::DockScope &side) {
                side.split(
                    Amethyst::SplitAxis::HORIZONTAL, PREVIEW_SPLIT,
                    [&](Amethyst::DockScope &top) { top.panel([&](Amethyst::TabBarScope &tb) { previewTabBar = &tb.component; }); },
                    [&](Amethyst::DockScope &bottom) {
                        bottom.split(
                            Amethyst::SplitAxis::HORIZONTAL, PARAMETERS_SPLIT,
                            [&](Amethyst::DockScope &upper) {
                                upper.panel([&](Amethyst::TabBarScope &tb) { parametersTabBar = &tb.component; });
                            },
                            [&](Amethyst::DockScope &lower) {
                                lower.panel([&](Amethyst::TabBarScope &tb) { detailsTabBar = &tb.component; });
                            });
                    });
            },
            [&](Amethyst::DockScope &main) { main.panel([&](Amethyst::TabBarScope &tb) { graphTabBar = &tb.component; }); });

    addPanel(std::make_unique<ViewportPanel>(m_context, ViewportOverlays{.toolbar = true, .orientationGizmo = false}), previewTabBar);

    m_nodeEditor = addPanel(std::make_unique<NodeEditorPanel>(m_context, handle()), graphTabBar);
    m_compiledConn = m_nodeEditor->onCompiled().connect(
        [this](bool succeeded, size_t nodeCount) {
            (void)nodeCount;
            showCompileStatus(succeeded ? COMPILE_STATUS_COMPILED : COMPILE_STATUS_FAILED);
        });
    m_nodeEditedConn = m_nodeEditor->onNodeEdited().connect([this](uint32_t nodeId) {
        (void)nodeId;
        showCompileStatus(COMPILE_STATUS_CHANGED);
    });
    m_nodeValuesConn = m_nodeEditor->onNodeValuesChanged().connect([this](uint32_t nodeId) {
        (void)nodeId;
        showCompileStatus(COMPILE_STATUS_CHANGED);
    });
    m_parametersChangedConn = m_nodeEditor->onParametersChanged().connect([this]() { showCompileStatus(COMPILE_STATUS_CHANGED); });

    addPanel(std::make_unique<MaterialParametersPanel>(m_context, *m_nodeEditor), parametersTabBar);

    const Rapture::AssetHandle previewMaterial = m_previewMaterial ? m_previewMaterial.get()->handle() : Rapture::INVALID_ASSET_HANDLE;
    addPanel(std::make_unique<MaterialDetailsPanel>(m_context, previewMaterial, *m_nodeEditor), detailsTabBar);
    showMaterialOnPreview(previewMaterial);

    showCompileStatus(getOpenCompileStatus());
}

MaterialEditorWorkspace::CompileStatus MaterialEditorWorkspace::getOpenCompileStatus() const
{
    Rapture::Ref<Rapture::AMaterial> base = Rapture::AssetManager::getAsset<Rapture::AMaterial>(handle());
    if (!base || base->getGraphId() == Rapture::INVALID_GRAPH_ID) {
        return COMPILE_STATUS_FAILED;
    }
    return base->isGraphCompiled() ? COMPILE_STATUS_COMPILED : COMPILE_STATUS_CHANGED;
}

void MaterialEditorWorkspace::saveGraph()
{
    if (m_nodeEditor == nullptr) {
        return;
    }
    m_nodeEditor->storeGraph();
    saveOpenAsset(m_nodeEditor->getCanvasLayout().serialize());
}

void MaterialEditorWorkspace::buildHotbar()
{
    if (isReadOnly()) {
        addFittedHotbarItem([](Amethyst::UIScope &slot) {
            slot.textLabel({
                .classes = {std::string(STATUS_NOTE_CLASS)},
                .base = {.automaticSize = Amethyst::AutomaticSize::X, .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
                .label = "Read-only",
            });
        });
        return;
    }

    IconLabelButton *compileButton = addHotbarButton("Compile", Icons::SVG_BUILD, COMPILE_BUTTON_CLASS, [this]() {
        if (m_nodeEditor != nullptr) {
            m_nodeEditor->compileGraph();
        }
    });
    ControlTooltip_attach(*compileButton, MATERIAL_EDITOR_TOOLTIPS[MATERIAL_EDITOR_TOOLTIP_COMPILE]);

    IconLabelButton *saveButton = addHotbarButton("Save", Icons::SVG_SAVE, [this]() { saveGraph(); });
    ControlTooltip_attach(*saveButton, MATERIAL_EDITOR_TOOLTIPS[MATERIAL_EDITOR_TOOLTIP_SAVE]);
    addHotbarSeparator();

    addFittedHotbarItem([this](Amethyst::UIScope &slot) {
        auto *row = slot.get().as<Amethyst::Frame>()->addExtension<Amethyst::UIListLayout>();
        row->fillDirection = Amethyst::FillDirection::FILL_HORIZONTAL;
        row->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_CENTER_V;
        row->innerPadding = Amethyst::UDim::fromOffset(COMPILE_STATUS_GAP);

        slot.frame(
            {
                .base = {.layoutOrder = 0, .size = Amethyst::UDim2::fromOffset(COMPILE_STATUS_DOT_SIZE, COMPILE_STATUS_DOT_SIZE)},
            },
            [this](Amethyst::FrameScope &dot) { m_compileStatusDot = &dot.component; });
        slot.textLabel(
            {
                .classes = {std::string(STATUS_NOTE_CLASS)},
                .base = {.automaticSize = Amethyst::AutomaticSize::X, .layoutOrder = 1, .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
            },
            [this](Amethyst::TextLabelScope &label) { m_compileStatusLabel = &label.component; });
        m_compileStatusDot->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
        m_compileStatusLabel->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
    });
}

void MaterialEditorWorkspace::showCompileStatus(CompileStatus status)
{
    if (m_compileStatusDot == nullptr || m_compileStatusLabel == nullptr) {
        return;
    }

    m_compileStatusDot->setClasses({std::string(COMPILE_STATUS_DOT_CLASSES[status])});
    switch (status) {
    case COMPILE_STATUS_COMPILED:
        m_compileStatusLabel->setText(std::format("Compiled, {} nodes", m_nodeEditor->getNodeCount()));
        break;
    case COMPILE_STATUS_CHANGED:
        m_compileStatusLabel->setText("Changed since the last compile");
        break;
    case COMPILE_STATUS_FAILED:
        m_compileStatusLabel->setText("Compile failed, see the log");
        break;
    case COMPILE_STATUS_COUNT:
        break;
    }
}
