#include "ScriptingWorkspace.h"

#include "ContentBrowserOperations.h"
#include "Icons.h"
#include "panels/OutputPanel.h"
#include "panels/ScriptErrorsPanel.h"
#include "panels/ScriptsPanel.h"
#include "panels/TextEditorPanel.h"
#include "ui/AssetVisuals.h"
#include "ui/ControlTooltip.h"
#include "ui/controls/IconLabelButton.h"

#include <rapture/assets/asset_manager/AssetImportConfig.h>
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/scene/Project.h>
#include <rapture/scripting/LuaSyntax.h>

#include <array>
#include <fstream>
#include <set>
#include <string>
#include <utility>

enum ScriptingTooltip {
    SCRIPTING_TOOLTIP_NEW_SCRIPT,
    SCRIPTING_TOOLTIP_SAVE,
    SCRIPTING_TOOLTIP_SAVE_ALL,
    SCRIPTING_TOOLTIP_COUNT
};

static constexpr std::array<ControlTooltip, SCRIPTING_TOOLTIP_COUNT> SCRIPTING_TOOLTIPS = {{
    {.name = "New Script", .description = "Creates a script and opens it"},
    {.name = "Save", .description = "Writes the script in front to its file", .command = EDITOR_COMMAND_SAVE},
    {.name = "Save All", .description = "Writes every open script that changed to its file"},
}};

static constexpr std::string_view LUA_EXTENSION = ".lua";
static constexpr float SCRIPTS_SPLIT = 0.17f;
static constexpr float OUTPUT_SPLIT = 0.77f;

static constexpr std::string_view NEW_SCRIPT_BUTTON_CLASS = "hotbar-primary-button";

ScriptingWorkspace::ScriptingWorkspace(const EditorContext &context) : Workspace(context) {}

std::string_view ScriptingWorkspace::tabIcon() const
{
    return Asset_iconForType(Rapture::ASSET_SCRIPT);
}

std::optional<Amethyst::Color4> ScriptingWorkspace::tabIconColor() const
{
    return Amethyst::Color4(Asset_colorForType(Rapture::ASSET_SCRIPT), 1.0f);
}

void ScriptingWorkspace::build()
{
    Amethyst::TabBar *scriptsTabBar = nullptr;
    Amethyst::TabBar *outputTabBar = nullptr;
    const auto addTabBar = [](Amethyst::TabBar *&tabBar) {
        return [&tabBar](Amethyst::DockScope &dock) { dock.panel([&tabBar](Amethyst::TabBarScope &added) { tabBar = &added.component; }); };
    };
    Amethyst::DockScope(*m_contentDock)
        .split(Amethyst::SplitAxis::VERTICAL, SCRIPTS_SPLIT, addTabBar(scriptsTabBar), [&](Amethyst::DockScope &right) {
            right.split(Amethyst::SplitAxis::HORIZONTAL, OUTPUT_SPLIT, addTabBar(m_editorTabBar), addTabBar(outputTabBar));
        });

    // the dock removes a bar once its last tab is dragged out, and scripts always open in this one
    m_editorTabBar->setTabBarProperties({.tabTearOffEnabled = false});
    m_editorTabBar->onTabClosed = [this](Amethyst::Instance *content) { closeScript(content); };

    m_scriptsPanel = addPanel(std::make_unique<ScriptsPanel>(m_context), scriptsTabBar);
    setupScriptsPanel();

    Panel *outputPanel = addPanel(std::make_unique<OutputPanel>(m_context), outputTabBar);
    m_scriptErrorsPanel = addPanel(std::make_unique<ScriptErrorsPanel>(m_context), outputTabBar);
    m_scriptErrorsPanel->onErrorClicked = [this](const ScriptError &error) {
        openScript(error.script);
        showLine(error.script, error.line);
    };
    outputTabBar->select(outputPanel->root());
}

void ScriptingWorkspace::setupScriptsPanel()
{
    m_scriptsPanel->onScriptClicked = [this](Rapture::AssetHandle script) { openScript(script); };
    m_scriptsPanel->createScriptIn = [this](const std::filesystem::path &folder) { return createAndOpenScript(folder); };
    m_scriptsPanel->onRefreshed = [this]() { renameEditorTabs(); };
}

void ScriptingWorkspace::buildHotbar()
{
    IconLabelButton *newScriptButton = addHotbarButton("New Script", Icons::SVG_PLUS, NEW_SCRIPT_BUTTON_CLASS,
                                                       [this]() { createAndOpenScript(m_scriptsPanel->getSelectedFolder()); });
    ControlTooltip_attach(*newScriptButton, SCRIPTING_TOOLTIPS[SCRIPTING_TOOLTIP_NEW_SCRIPT]);
    addHotbarSeparator();

    IconLabelButton *saveButton = addHotbarButton("Save", Icons::SVG_SAVE, [this]() {
        if (TextEditorPanel *editor = shownEditor()) {
            editor->save();
        }
    });
    ControlTooltip_attachWithShortcut(*saveButton, SCRIPTING_TOOLTIPS[SCRIPTING_TOOLTIP_SAVE], *m_editor.shortcuts);
    IconLabelButton *saveAllButton = addHotbarButton("Save All", Icons::SVG_SAVE, [this]() { saveAllScripts(); });
    ControlTooltip_attach(*saveAllButton, SCRIPTING_TOOLTIPS[SCRIPTING_TOOLTIP_SAVE_ALL]);
}

Rapture::AssetHandle ScriptingWorkspace::createScript(const std::filesystem::path &folder, std::string_view name)
{
    const std::filesystem::path source = folder / (std::string(name) + std::string(LUA_EXTENSION));
    if (std::filesystem::exists(source)) {
        RP_ERROR("'{}' already exists", source.string());
        return Rapture::INVALID_ASSET_HANDLE;
    }

    if (!std::ofstream(source, std::ios::binary)) {
        RP_ERROR("Could not create '{}'", source.string());
        return Rapture::INVALID_ASSET_HANDLE;
    }

    Rapture::AssetRef script = Rapture::AssetManager::importAsset(Rapture::AssetImportFileRequest{
        .source = source,
        .output = folder,
        .name = std::string(name),
    });

    if (!script) {
        RP_ERROR("Could not create a script named '{}' in '{}'", name, folder.string());
        return Rapture::INVALID_ASSET_HANDLE;
    }

    return script->handle();
}

Rapture::AssetHandle ScriptingWorkspace::createAndOpenScript(const std::filesystem::path &folder)
{
    const std::string name = ContentBrowserOperations::getUnusedAssetName(folder, "Script", Rapture::ASSET_SCRIPT);
    const Rapture::AssetHandle script = createScript(folder, name);
    if (script != Rapture::INVALID_ASSET_HANDLE) {
        openScript(script);
    }
    return script;
}

void ScriptingWorkspace::openScript(Rapture::AssetHandle handle)
{
    if (m_editorTabBar == nullptr) {
        return;
    }

    auto open = m_openScripts.find(handle);
    if (open != m_openScripts.end()) {
        m_editorTabBar->select(open->second->root());
        return;
    }

    const std::string fileName = Rapture::AssetManager::getAssetMetadata(handle).getSourcePath().filename().string();
    TextEditorPanel *editor = addPanel(std::make_unique<TextEditorPanel>(m_context, fileName), m_editorTabBar);
    editor->openScript(handle);
    editor->onSaved = [this, handle](std::string_view code) {
        m_scriptErrors.clearErrors(handle);
        if (const auto error = Rapture::scripting::LuaSyntax::findError(code)) {
            m_scriptErrors.addError({.script = handle, .line = error->line, .message = error->message});
        }
    };

    m_openScripts.emplace(handle, editor);
    m_editorTabBar->select(editor->root());
    showOpenScripts();
}

void ScriptingWorkspace::showOpenScripts()
{
    std::set<Rapture::AssetHandle> scripts;
    for (const auto &[script, editor] : m_openScripts) {
        scripts.insert(script);
    }
    m_scriptsPanel->setOpenScripts(std::move(scripts));

    // an editor that just opened has nothing marked yet
    m_shownErrorsRevision = UINT64_MAX;
}

void ScriptingWorkspace::renameEditorTabs()
{
    for (const auto &[script, editor] : m_openScripts) {
        editor->rename(editor->getPath().filename().string());
    }
}

void ScriptingWorkspace::saveAllScripts()
{
    for (const auto &[script, editor] : m_openScripts) {
        if (editor->isModified()) {
            editor->save();
        }
    }
}

void ScriptingWorkspace::showLine(Rapture::AssetHandle handle, uint32_t line)
{
    auto open = m_openScripts.find(handle);
    if (open != m_openScripts.end()) {
        open->second->showLine(line);
    }
}

TextEditorPanel *ScriptingWorkspace::shownEditor() const
{
    if (m_editorTabBar == nullptr) {
        return nullptr;
    }

    Amethyst::Instance *shown = m_editorTabBar->getSelectedContent();
    for (const auto &entry : m_openScripts) {
        if (entry.second->root() == shown) {
            return entry.second;
        }
    }
    return nullptr;
}

void ScriptingWorkspace::closeScript(Amethyst::Instance *content)
{
    std::erase_if(m_openScripts, [content](const auto &entry) { return entry.second->root() == content; });
    std::erase_if(m_panels, [content](const std::unique_ptr<Panel> &panel) { return panel->root() == content; });
    showOpenScripts();
}

void ScriptingWorkspace::onUpdate(float dt)
{
    RAPTURE_PROFILE_FUNCTION();

    if (!isActive()) {
        return;
    }

    const TextEditorPanel *editor = shownEditor();
    m_scriptsPanel->setShownScript(editor != nullptr ? editor->getScript() : Rapture::INVALID_ASSET_HANDLE);

    Workspace::onUpdate(dt);

    m_scriptErrors.takeLoggedErrors();
    showErrors();
}

void ScriptingWorkspace::showErrors()
{
    if (m_scriptErrors.revision() == m_shownErrorsRevision) {
        return;
    }
    m_shownErrorsRevision = m_scriptErrors.revision();

    m_scriptErrorsPanel->showErrors(m_scriptErrors.getErrors());

    for (const auto &[script, editor] : m_openScripts) {
        std::vector<CodeError> errors;
        for (const ScriptError &error : m_scriptErrors.getErrors()) {
            if (error.script == script && error.line > 0) {
                errors.push_back({.line = error.line - 1, .message = error.message});
            }
        }
        editor->setErrors(std::move(errors));
    }
}
