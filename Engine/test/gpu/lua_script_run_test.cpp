#include "windowless_application_environment.h"

#include "scene/instances/scene_components/ScriptComponent.h"
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/scene/Scene.h>
#include <rapture/scene/World.h>
#include <rapture/scene/instances/Capsule3D.h>
#include <rapture/scene/instances/Folder.h>
#include <rapture/scene/instances/Node3D.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>

static constexpr float FRAME_DELTA_TIME = 0.25f;

/**
 * @brief A world that can be played, with scripts written in the test
 */
class LuaScriptRunTest : public WindowlessGpuTest {
  protected:
    void SetUp() override
    {
        WindowlessGpuTest::SetUp();

        const ::testing::TestInfo *test = ::testing::UnitTest::GetInstance()->current_test_info();
        m_scratchFolder = std::filesystem::temp_directory_path() / "rapture_tests" / (std::string("LuaScriptRun_") + test->name());
        std::filesystem::remove_all(m_scratchFolder);
        std::filesystem::create_directories(m_scratchFolder);

        m_world = std::make_unique<Rapture::World>("LuaScriptRun");
        m_world->setActive(true);
    }

    void TearDown() override
    {
        m_world.reset();
        std::filesystem::remove_all(m_scratchFolder);
        WindowlessGpuTest::TearDown();
    }

    Rapture::Scene &scene() { return *m_world->getScene(); }
    Rapture::SceneObject &root() { return *scene().root(); }

    /**
     * @brief Gives an object a script
     * @param object The object to run it
     * @param source The Lua
     * @return The component running it
     */
    Rapture::ScriptComponent *addScript(Rapture::SceneObject &object, std::string_view source)
    {
        const std::string name = "Script" + std::to_string(m_scriptCount++);
        const std::filesystem::path path = m_scratchFolder / (name + ".lua");
        std::ofstream(path, std::ios::binary) << source;

        Rapture::AssetRef script = Rapture::AssetManager::importAsset(Rapture::AssetImportFileRequest{
            .source = path,
            .output = m_scratchFolder,
            .name = name,
        });

        auto *component = object.addComponent<Rapture::ScriptComponent>();
        component->setScript(script->handle());
        return component;
    }

    void update() { m_world->onUpdate(FRAME_DELTA_TIME); }

  protected:
    std::unique_ptr<Rapture::World> m_world;

  private:
    std::filesystem::path m_scratchFolder;
    int m_scriptCount = 0;
};

TEST_F(LuaScriptRunTest, UpdateFiresOncePerFrameWithTheTimeStep)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, R"(
        script.onUpdate:connect(function(dt)
            local position = script.owner.position
            script.owner.position = Vector3.new(position.x + 1, position.y + dt, 0)
        end)
    )");

    m_world->play();
    update();
    update();

    EXPECT_FLOAT_EQ(node->position().x, 2.0f);
    EXPECT_FLOAT_EQ(node->position().y, 2.0f * FRAME_DELTA_TIME);
}

TEST_F(LuaScriptRunTest, OnlyTicksWhileSomethingIsConnectedToUpdate)
{
    auto *idleNode = root().add<Rapture::Node3D>("Idle");
    auto *idle = addScript(*idleNode, "local unused = script.onUpdate");
    auto *onceNode = root().add<Rapture::Node3D>("Once");
    auto *once = addScript(*onceNode, R"(
        local update = script.onUpdate
        update:once(function()
            script.owner.name = "Fired"
        end)
    )");

    m_world->play();
    EXPECT_FALSE(idle->isTickEnabled());
    EXPECT_TRUE(once->isTickEnabled());

    update();
    EXPECT_EQ(onceNode->name(), "Fired");
    EXPECT_FALSE(once->isTickEnabled());
}

TEST_F(LuaScriptRunTest, UpdateKeptInAVariableTicksAgainWhenConnectedLater)
{
    auto *target = root().add<Rapture::Node3D>("Target");
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, R"(
        local update = script.onUpdate
        update:once(function() end)
        script.owner.parent:findChild("Target").onDestroy:connect(function()
            update:connect(function() script.owner.name = "Ticked" end)
        end)
    )");

    m_world->play();
    update();
    update();
    scene().destroyInstance(target);
    update();

    EXPECT_EQ(node->name(), "Ticked");
}

TEST_F(LuaScriptRunTest, NothingOfARemovedScriptFiresAgain)
{
    auto *target = root().add<Rapture::Node3D>("Target");
    auto *result = root().add<Rapture::Node3D>("Result");
    auto *node = root().add<Rapture::Node3D>("Node");
    auto *component = addScript(*node, R"(
        local root = script.owner.parent
        local result = root:findChild("Result")
        kept = root:findChild("Target").onDestroy:connect(function() result.name = "Heard" end)
        script.onUpdate:connect(function() result.name = "Updated" end)
    )");

    m_world->play();
    node->removeComponent(component);
    update();
    scene().destroyInstance(target);

    EXPECT_EQ(result->name(), "Result");
}

TEST_F(LuaScriptRunTest, AScriptHearsItsOwnOwnerBeingDestroyed)
{
    auto *result = root().add<Rapture::Node3D>("Result");
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, R"(
        local result = script.owner.parent:findChild("Result")
        script.owner.onDestroy:connect(function() result.name = "Heard" end)
    )");

    m_world->play();
    scene().destroyInstance(node);

    EXPECT_EQ(result->name(), "Heard");
}

TEST_F(LuaScriptRunTest, AScriptWhoseBodyFailsKeepsNothingGoing)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, R"(
        script.onUpdate:connect(function() script.owner.name = "Updated" end)
        error("stop here")
    )");

    m_world->play();
    update();

    EXPECT_EQ(node->name(), "Node");
}

TEST_F(LuaScriptRunTest, DestroyingItsOwnOwnerWaitsForTheUpdateToEnd)
{
    auto *result = root().add<Rapture::Node3D>("Result");
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, R"(
        local owner = script.owner
        local result = owner.parent:findChild("Result")
        script.onUpdate:connect(function()
            owner:destroy()
            owner:destroy()
            result.name = owner.name .. "StillThere"
        end)
    )");
    std::shared_ptr<bool> alive = node->aliveFlag();

    m_world->play();
    EXPECT_TRUE(*alive);
    update();

    EXPECT_EQ(result->name(), "NodeStillThere");
    EXPECT_FALSE(*alive);
}

TEST_F(LuaScriptRunTest, UsingADestroyedObjectIsAnError)
{
    root().add<Rapture::Node3D>("Target");
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, R"(
        local target = script.owner.parent:findChild("Target")
        target:destroy()
        script.onUpdate:connect(function()
            local succeeded, message = pcall(function() return target.name end)
            script.owner.name = succeeded and "Reached" or message:match("destroyed")
        end)
    )");

    m_world->play();
    EXPECT_EQ(root().findChild("Target"), nullptr);
    update();

    EXPECT_EQ(node->name(), "destroyed");
}

TEST_F(LuaScriptRunTest, StoppingBringsBackWhatAScriptDestroyed)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, "script.owner:destroy()");

    m_world->play();
    EXPECT_EQ(root().findChild("Node"), nullptr);
    m_world->stop();

    EXPECT_NE(root().findChild("Node"), nullptr);
}

TEST_F(LuaScriptRunTest, ADestroyStillWaitingWhenPlayStopsIsForgotten)
{
    auto *target = root().add<Rapture::Node3D>("Target");
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, R"(
        script.owner.parent:findChild("Target").onDestroy:connect(function() script.owner:destroy() end)
    )");
    std::shared_ptr<bool> alive = node->aliveFlag();

    m_world->play();
    scene().destroyInstance(target);
    EXPECT_TRUE(*alive);
    m_world->stop();
    m_world->play();
    update();

    EXPECT_TRUE(*alive);
}

TEST_F(LuaScriptRunTest, AClassWithNoLuaSideIsNotCreated)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, R"(
        local created = Instance.new("SkeletonPose", script.owner)
        local known, _ = pcall(Instance.new, "NoSuchClass")
        script.owner.name = tostring(created) .. tostring(known)
    )");

    m_world->play();

    EXPECT_EQ(node->name(), "nilfalse");
    EXPECT_TRUE(node->children().empty());
}

TEST_F(LuaScriptRunTest, EveryShapeAndLightCanBeCreated)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, R"(
        for _, class in ipairs({"Box3D", "Sphere3D", "Plane3D", "Capsule3D"}) do
            Instance.new(class, script.owner).visible = false
        end
        for _, class in ipairs({"DirectionalLight3D", "PointLight3D", "SpotLight3D"}) do
            Instance.new(class, script.owner).intensity = 2
        end
    )");

    m_world->play();

    EXPECT_EQ(node->children().size(), 7u);
}

TEST_F(LuaScriptRunTest, ThousandsOfObjectsComeAndGo)
{
    auto *folder = root().add<Rapture::Folder>("Folder");
    addScript(*folder, R"(
        local bodies = {}
        script.onUpdate:connect(function()
            for _, body in ipairs(bodies) do
                body:destroy()
            end
            bodies = {}
            for i = 1, 500 do
                bodies[i] = Instance.new("Capsule3D", script.owner)
                bodies[i].position = Vector3.new(i, 0, 0)
            end
        end)
    )");

    m_world->play();
    for (int frame = 0; frame < 10; frame++) {
        update();
        EXPECT_EQ(folder->children().size(), 500u);
    }
    m_world->stop();

    EXPECT_TRUE(root().findChild("Folder")->children().empty());
}
