#include "WorldSettingsPanel.h"

#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/scene/World.h>
#include <rapture/scene/instances/Node3D.h>
#include <rapture/scene/instances/controllers/Controller.h>

#include <components/common.h>

// a puppet is any scene object with a place in the world, which is all a controller can drive
static bool s_isPuppetAsset(Rapture::AssetHandle handle, const Rapture::AssetMetadata &metadata)
{
    (void)handle;
    return metadata.authoredClass != nullptr && metadata.authoredClass->isA(Rapture::Node3D::staticType());
}

static bool s_isControllerAsset(Rapture::AssetHandle handle, const Rapture::AssetMetadata &metadata)
{
    (void)handle;
    return metadata.authoredClass != nullptr && metadata.authoredClass->isA(Rapture::Controller::staticType());
}

void WorldPlaySection::buildBody(Amethyst::CollapsibleHeaderScope &ch)
{
    fieldTable(ch, [this](Amethyst::TableScope &t) {
        rowAssetPicker(t, "Puppet", m_puppetPicker,
                       {.types = {Rapture::ASSET_MODULE}, .predicate = s_isPuppetAsset, .allowsEmpty = true},
                       [this](Rapture::AssetHandle handle) {
                           if (world != nullptr) {
                               world->data().puppet = handle;
                           }
                       });
        rowAssetPicker(t, "Controller", m_controllerPicker,
                       {.types = {Rapture::ASSET_MODULE}, .predicate = s_isControllerAsset, .allowsEmpty = true},
                       [this](Rapture::AssetHandle handle) {
                           if (world != nullptr) {
                               world->data().controller = handle;
                           }
                       });
        rowDragFloat(t, "Gravity", &m_gravity, 0.05, -1000.0, 1000.0, {}, [this](double v) {
            if (world != nullptr) {
                world->setGravity(glm::vec3(0.0f, static_cast<float>(v), 0.0f));
            }
        });
    });
}

void WorldPlaySection::sync()
{
    if (world == nullptr) {
        return;
    }

    if (m_puppetPicker.has_value()) {
        m_puppetPicker->setAsset(world->data().puppet);
    }
    if (m_controllerPicker.has_value()) {
        m_controllerPicker->setAsset(world->data().controller);
    }

    m_gravity = world->gravity().y;
}

WorldSettingsPanel::WorldSettingsPanel(const WorkspaceContext &context) : Panel("World Settings", context), m_world(context.world)
{
    m_icon = Icons::SVG_WORLD;
}

void WorldSettingsPanel::build(Amethyst::UIScope &scope)
{
    setupPlaceholder(scope);
    setupWorldView();

    m_placeholderText->setBaseProperties({.visible = m_world == nullptr});
    m_sections->setVisible(m_world != nullptr);
    refresh();
}

void WorldSettingsPanel::onRootDestroyed()
{
    m_placeholderText = nullptr;
}

void WorldSettingsPanel::setupPlaceholder(Amethyst::UIScope &scope)
{
    scope.textLabel(
        {
            .base =
                {
                    .position = Amethyst::UDim2::fromOffset(0.0f, 0.0f),
                    .size = Amethyst::UDim2(1.0f, 0.0f, 1.0f, 0.0f),
                },
            .style = {.backgroundTransparency = 1.0f},
            .text =
                {
                    .textColor = Amethyst::Color4(0.5f, 0.5f, 0.5f, 1.0f),
                    .textXAlignment = Amethyst::TextXAlignment::CENTER,
                    .textYAlignment = Amethyst::TextYAlignment::CENTER,
                },
            .label = "No world open",
        },
        [this](Amethyst::TextLabelScope &tl) { m_placeholderText = &tl.component; });
}

void WorldSettingsPanel::setupWorldView()
{
    m_sections.emplace(*m_root, Amethyst::ScrollingFrameProperties{
                                    .classes = {"panel"},
                                    .base =
                                        {
                                            .clipsDescendants = true,
                                            .position = Amethyst::UDim2::fromOffset(0.0f, 0.0f),
                                            .size = Amethyst::UDim2(1.0f, 0.0f, 1.0f, 0.0f),
                                            .visible = false,
                                        },
                                    .scroll =
                                        {
                                            .scrollAxis = Amethyst::ScrollAxis::Y,
                                            .scrollBarVisibility = Amethyst::ScrollBarVisibility::AUTO,
                                            .canvasSize = Amethyst::UDim2(glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 0.0f)),
                                        },
                                });
}

void WorldSettingsPanel::refresh()
{
    m_sections->refresh([this]() {
        if (WorldPlaySection *section = m_sections->ensure<WorldPlaySection>(m_world != nullptr)) {
            section->world = m_world;
        }
    });
}

void WorldSettingsPanel::onUpdate(float dt)
{
    RAPTURE_PROFILE_FUNCTION();

    (void)dt;
    if (m_world == nullptr) {
        return;
    }
    m_sections->sync();
}
