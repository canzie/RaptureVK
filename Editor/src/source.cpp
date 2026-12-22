#include "layers/AmethystLayer.h"
#include "layers/TestLayer.h"
#include <rapture/app/Application.h>
#include <rapture/core/utils/Log.h>

#include "EntryPoint.h"
#include "app/EditorConfig.h"
#include <rapture/core/events/Events.h>
#include <rapture/core/events/GameEvents.h>
#include <rapture/scene/Project.h>

#include <filesystem>
#include <memory>

// The main Editor application class
class EditorApp : public Rapture::Application {
  public:
    EditorApp(int width, int height, const char *title, int argc, char **argv)
        : Application({.mainWindow = Rapture::MainWindowConfig{.width = width, .height = height, .title = title}})
    {

        // Log startup message
        RP_INFO("Rapture Editor starting up...");

        // Initialize event listeners
        setupEventHandlers();

        std::filesystem::path projectPath = argc > 1 ? std::filesystem::path(argv[1]) : EditorConfig::load().autoLaunchProject();
        if (!projectPath.empty()) {
            openProject(projectPath);
        }

        pushLayer(std::make_unique<TestLayer>());

        // Push Amethyst UI layer as an overlay so it renders on top

        pushOverlay(std::make_unique<AmethystLayer>());
    }

    ~EditorApp()
    {
        RP_INFO("Rapture Editor shutting down...");
    }

  private:
    void setupEventHandlers()
    {
        // Scene change events
        m_sceneActivatedListener = Rapture::GameEvents::onSceneActivated().addListener([](Rapture::Scene &scene) {
            (void)scene;
            RP_INFO("Scene activated");
        });

        m_worldActivatedListener = Rapture::GameEvents::onWorldActivated().addListener(
            [](Rapture::World *world) { RP_INFO("World activated: {0}", world->getName()); });

        // World transition events
        m_worldTransitionListener =
            Rapture::GameEvents::onWorldTransitionRequested().addListener([this](const std::string &worldName) {
                RP_INFO("World transition requested: {0}", worldName);
                // transitionToWorld(worldName);
            });
    }

    Rapture::EventSubscription m_sceneActivatedListener;
    Rapture::EventSubscription m_worldActivatedListener;
    Rapture::EventSubscription m_worldTransitionListener;
};

// Implementation of the function declared in AppEntryPoint.h
Rapture::Application *Rapture::CreateApplicationWindow(int width, int height, const char *title, int argc, char **argv)
{
    return new EditorApp(width, height, title, argc, argv);
}