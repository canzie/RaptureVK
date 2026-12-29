#include "windowless_application_environment.h"

#include <rapture/scene/instances/ScriptComponent.h>
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/core/events/GameEvents.h>
#include <rapture/messages/MessageLog.h>
#include <rapture/scene/Scene.h>
#include <rapture/scene/World.h>
#include <rapture/scene/instances/Capsule3D.h>
#include <rapture/scene/instances/Folder.h>
#include <rapture/scene/instances/Node3D.h>

#include <chrono>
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

TEST_F(LuaScriptRunTest, PlayIsAnnouncedOnceBeforeAnyScriptRuns)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, "script.owner.name = 'Ran'");

    int announcedCount = 0;
    const Rapture::EventSubscription listener =
        Rapture::GameEvents::onWorldPlayStarting().addListener([&](Rapture::World &world) {
            EXPECT_EQ(&world, m_world.get());
            EXPECT_EQ(node->name(), "Node");
            announcedCount++;
        });

    m_world->play();
    EXPECT_EQ(node->name(), "Ran");
    m_world->play();
    EXPECT_EQ(announcedCount, 1);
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

TEST_F(LuaScriptRunTest, AnErrorNamesItsLineObjectAndCallStack)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    auto *component = addScript(*node, R"(local function open(door)
    return door.hinge.angle
end

script.onUpdate:connect(function()
    local angle = open({})
    return angle
end))");

    m_world->play();
    const uint64_t before = Rapture::MessageLog::revision();
    update();
    update();
    update();

    std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(before);
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_EQ(messages[0].level, Rapture::MESSAGE_LEVEL_ERROR);
    EXPECT_EQ(messages[0].count, 3u);
    EXPECT_TRUE(messages[0].text.starts_with("attempt to index")) << messages[0].text;

    const Rapture::ScriptLocation failed{.script = component->script(), .line = 2, .object = node->id()};
    const Rapture::ScriptLocation caller{.script = component->script(), .line = 6, .object = node->id()};
    EXPECT_EQ(messages[0].location.location, decltype(Rapture::MessageLocation::location)(failed));
    ASSERT_EQ(messages[0].callStack.size(), 2u);
    EXPECT_EQ(messages[0].callStack[0].function, "open");
    EXPECT_EQ(messages[0].callStack[0].location.location, decltype(Rapture::MessageLocation::location)(failed));
    EXPECT_EQ(messages[0].callStack[1].location.location, decltype(Rapture::MessageLocation::location)(caller));
}

TEST_F(LuaScriptRunTest, AScriptThatDoesNotCompileNamesTheLine)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    auto *component = addScript(*node, "local a = 1\nlocal = 2");

    const uint64_t before = Rapture::MessageLog::revision();
    m_world->play();

    std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(before);
    ASSERT_EQ(messages.size(), 1u);
    const Rapture::ScriptLocation expected{.script = component->script(), .line = 2, .object = node->id()};
    EXPECT_EQ(messages[0].location.location, decltype(Rapture::MessageLocation::location)(expected));
    EXPECT_TRUE(messages[0].callStack.empty());
}

TEST_F(LuaScriptRunTest, AnErrorThatIsNotTextStillHasALine)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    auto *component = addScript(*node, "\nerror({})");

    const uint64_t before = Rapture::MessageLog::revision();
    m_world->play();

    std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(before);
    ASSERT_EQ(messages.size(), 1u);
    const Rapture::ScriptLocation expected{.script = component->script(), .line = 2, .object = node->id()};
    EXPECT_EQ(messages[0].location.location, decltype(Rapture::MessageLocation::location)(expected));
}

TEST_F(LuaScriptRunTest, LogTakesAnyValueAndNamesTheLine)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    auto *component = addScript(*node, "\nlog(\"value\", nil, true, 3)\nwarn(\"careful\")");

    const uint64_t before = Rapture::MessageLog::revision();
    m_world->play();

    std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(before);
    ASSERT_EQ(messages.size(), 2u);
    EXPECT_EQ(messages[0].text, "value nil true 3");
    EXPECT_EQ(messages[1].level, Rapture::MESSAGE_LEVEL_WARNING);
    const Rapture::ScriptLocation expected{.script = component->script(), .line = 3, .object = node->id()};
    EXPECT_EQ(messages[1].location.location, decltype(Rapture::MessageLocation::location)(expected));
}

TEST_F(LuaScriptRunTest, ACaughtErrorIsNotReported)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, "pcall(error, \"handled\")");

    const uint64_t before = Rapture::MessageLog::revision();
    m_world->play();

    EXPECT_TRUE(Rapture::MessageLog::messagesSince(before).empty());
}

/**
 * @brief Plays a script whose update never returns, next to one that does
 */
class LuaTimeLimitTest : public LuaScriptRunTest {
  protected:
    static constexpr std::chrono::duration<double> TIME_LIMIT{0.05};

    void expectUpdateIsStopped(std::string_view source)
    {
        auto *stuck = root().add<Rapture::Node3D>("Stuck");
        addScript(*stuck, source);
        auto *healthy = root().add<Rapture::Node3D>("Healthy");
        addScript(*healthy, R"(
            script.onUpdate:connect(function()
                script.owner.position = Vector3.new(script.owner.position.x + 1, 0, 0)
            end)
        )");

        scene().setScriptTimeLimit(TIME_LIMIT);
        m_world->play();
        const uint64_t before = Rapture::MessageLog::revision();
        update();
        update();

        EXPECT_FLOAT_EQ(healthy->position().x, 2.0f);
        std::vector<Rapture::LoggedMessage> messages = Rapture::MessageLog::messagesSince(before);
        ASSERT_EQ(messages.size(), 1u);
        EXPECT_EQ(messages[0].count, 1u);
        EXPECT_TRUE(messages[0].text.starts_with("ran for more than 0.05 seconds")) << messages[0].text;
        const auto *location = std::get_if<Rapture::ScriptLocation>(&messages[0].location.location);
        ASSERT_NE(location, nullptr);
        EXPECT_EQ(location->object, stuck->id());
        EXPECT_GT(location->line, 0u);
    }
};

TEST_F(LuaTimeLimitTest, AnEndlessLoopIsStopped)
{
    expectUpdateIsStopped("script.onUpdate:connect(function() while true do end end)");
}

TEST_F(LuaTimeLimitTest, CatchingTheErrorDoesNotKeepALoopGoing)
{
    expectUpdateIsStopped(R"(
        local function work()
            for i = 1, 100000 do end
        end
        script.onUpdate:connect(function()
            while true do
                pcall(work)
            end
        end)
    )");
}

TEST_F(LuaTimeLimitTest, ALoopInCoroutinesIsStopped)
{
    expectUpdateIsStopped(R"(
        script.onUpdate:connect(function()
            while true do
                coroutine.resume(coroutine.create(function() while true do end end))
            end
        end)
    )");
}

TEST_F(LuaTimeLimitTest, ShortCallsNeverAddUpToTheLimit)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, "script.onUpdate:connect(function() for i = 1, 20000 do end end)");
    scene().setScriptTimeLimit(TIME_LIMIT);
    m_world->play();

    const uint64_t before = Rapture::MessageLog::revision();
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < 3.0 * TIME_LIMIT) {
        update();
    }
    EXPECT_TRUE(Rapture::MessageLog::messagesSince(before).empty());
}

TEST_F(LuaTimeLimitTest, NothingIsStoppedWithoutALimit)
{
    auto *node = root().add<Rapture::Node3D>("Node");
    addScript(*node, R"(
        for i = 1, 20000000 do end
        script.owner.name = "Finished"
    )");

    scene().setScriptTimeLimit(TIME_LIMIT);
    scene().setScriptTimeLimit(std::nullopt);
    const auto start = std::chrono::steady_clock::now();
    m_world->play();

    EXPECT_GT(std::chrono::steady_clock::now() - start, TIME_LIMIT);
    EXPECT_EQ(node->name(), "Finished");
}

/**
 * @brief Scripts that wait, one update being a quarter of a second
 */
class LuaWaitTest : public LuaScriptRunTest {
  protected:
    void SetUp() override
    {
        LuaScriptRunTest::SetUp();
        m_node = root().add<Rapture::Node3D>("");
    }

    /**
     * @brief Plays a script that adds to its owner's name through note
     */
    Rapture::ScriptComponent *play(std::string_view source)
    {
        auto *component = addScript(*m_node, "local function note(text) script.owner.name = script.owner.name .. text end\n" +
                                                 std::string(source));
        m_node->setName("-");
        m_world->play();
        return component;
    }

    std::string notesAfterUpdates(int count)
    {
        for (int i = 0; i < count; i++) {
            update();
        }
        return std::string(m_node->name());
    }

    std::vector<Rapture::LoggedMessage> errorsOf(std::string_view source, int updateCount)
    {
        const uint64_t before = Rapture::MessageLog::revision();
        play(source);
        notesAfterUpdates(updateCount);
        return Rapture::MessageLog::messagesSince(before);
    }

  protected:
    Rapture::Node3D *m_node = nullptr;
};

TEST_F(LuaWaitTest, ABodyWaitsAndIsToldForHowLong)
{
    play("note('a') local waited = wait(0.4) note(waited == 0.5 and 'b' or 'wrong')");
    EXPECT_EQ(notesAfterUpdates(1), "-a");
    EXPECT_EQ(notesAfterUpdates(1), "-ab");
}

TEST_F(LuaWaitTest, SpawnRunsUntilItsFirstWait)
{
    play("spawn(function() note('a') wait(0.25) note('c') end) note('b')");
    EXPECT_EQ(notesAfterUpdates(0), "-ab");
    EXPECT_EQ(notesAfterUpdates(1), "-abc");
}

TEST_F(LuaWaitTest, DelayStartsLaterAndMayWait)
{
    play("delay(0.25, function() note('b') wait(0.25) note('c') end) note('a')");
    EXPECT_EQ(notesAfterUpdates(0), "-a");
    EXPECT_EQ(notesAfterUpdates(1), "-ab");
    EXPECT_EQ(notesAfterUpdates(1), "-abc");
}

TEST_F(LuaWaitTest, WaitWithoutATimeContinuesInTheNextUpdate)
{
    play("while true do wait() note('x') end");
    EXPECT_EQ(notesAfterUpdates(0), "-");
    EXPECT_EQ(notesAfterUpdates(3), "-xxx");
}

TEST_F(LuaWaitTest, TheOneDoneFirstContinuesFirst)
{
    play("delay(0.2, function() note('c') end) delay(0.1, function() note('a') end) delay(0.1, function() note('b') end)");
    EXPECT_EQ(notesAfterUpdates(1), "-abc");
}

TEST_F(LuaWaitTest, EveryCallOfACallbackRunsWhileEarlierOnesWait)
{
    play("local count = 0 script.onUpdate:connect(function() count = count + 1 local id = count wait(0.5) note(id) end)");
    EXPECT_EQ(notesAfterUpdates(5), "-123");
}

TEST_F(LuaWaitTest, WaitWorksInsidePcall)
{
    play("note(pcall(function() wait(0.25) error('x') end) and 'wrong' or 'caught')");
    EXPECT_EQ(notesAfterUpdates(1), "-caught");
}

TEST_F(LuaWaitTest, PausingPausesEveryWait)
{
    play("wait(0.5) note('a')");
    update();
    m_world->pause();
    EXPECT_EQ(notesAfterUpdates(5), "-");
    m_world->resume();
    EXPECT_EQ(notesAfterUpdates(1), "-a");
}

TEST_F(LuaWaitTest, NothingOfARemovedScriptContinues)
{
    auto *component = play("delay(0.25, function() note('x') end) wait(0.25) note('y')");
    m_node->removeComponent(component);
    EXPECT_EQ(notesAfterUpdates(3), "-");
}

TEST_F(LuaWaitTest, AWaitAfterDestroyingItsOwnerNeverContinues)
{
    auto *result = root().add<Rapture::Node3D>("Result");
    play(R"(
        local result = script.owner.parent:findChild("Result")
        wait(0.25)
        script.owner:destroy()
        wait(0.25)
        result.name = "Continued"
    )");
    for (int i = 0; i < 4; i++) {
        update();
    }
    EXPECT_EQ(result->name(), "Result");
}

TEST_F(LuaWaitTest, AnErrorAfterAWaitNamesItsLineAndEndsAFailedBody)
{
    const auto messages = errorsOf("script.onUpdate:connect(function() note('x') end)\nwait(0.25)\nerror('late')", 3);
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_EQ(messages[0].text, "late");
    const auto *location = std::get_if<Rapture::ScriptLocation>(&messages[0].location.location);
    ASSERT_NE(location, nullptr);
    EXPECT_EQ(location->line, 4u);
    EXPECT_EQ(m_node->name(), "-");
}

TEST_F(LuaWaitTest, AnErrorInASpawnedFunctionLeavesItsCallerRunning)
{
    const auto messages = errorsOf("spawn(function() error('inner') end) note('a')", 0);
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_EQ(messages[0].text, "inner");
    EXPECT_EQ(m_node->name(), "-a");
}

TEST_F(LuaWaitTest, WaitingWhereItIsNotPossibleIsAnError)
{
    auto messages = errorsOf(R"(
        spawn(function() table.sort({2, 1}, function() wait(1) end) end)
        spawn(function() coroutine.wrap(function() wait(1) end)() end)
        spawn(function() coroutine.yield() end)
        spawn(5)
    )", 0);
    ASSERT_EQ(messages.size(), 4u);
    EXPECT_NE(messages[0].text.find("table.sort"), std::string::npos) << messages[0].text;
    EXPECT_NE(messages[1].text.find("use spawn"), std::string::npos) << messages[1].text;
    EXPECT_NE(messages[2].text.find("coroutine.yield"), std::string::npos) << messages[2].text;
    EXPECT_NE(messages[3].text.find("function expected"), std::string::npos) << messages[3].text;
}

TEST_F(LuaWaitTest, SpawningWithoutEndIsAnErrorInsteadOfACrash)
{
    const auto messages = errorsOf("local function again() spawn(again) end again() note('a')", 1);
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_NE(messages[0].text.find("overflow"), std::string::npos) << messages[0].text;
    EXPECT_EQ(m_node->name(), "-a");
}

TEST_F(LuaWaitTest, AnErrorWhoseTextFailsIsStillReported)
{
    const auto messages = errorsOf("error(setmetatable({}, {__tostring = function() error('no') end}))", 0);
    ASSERT_EQ(messages.size(), 1u);
}

TEST_F(LuaWaitTest, ThousandsOfFunctionsWaitAtOnce)
{
    play(R"(
        local done = 0
        for i = 1, 5000 do
            spawn(function() wait(i % 4 * 0.25) done = done + 1 if done == 5000 then note('all') end end)
        end
    )");
    EXPECT_EQ(notesAfterUpdates(2), "-");
    EXPECT_EQ(notesAfterUpdates(2), "-all");
}

TEST_F(LuaWaitTest, TimeSpentWaitingDoesNotCountToTheLimit)
{
    scene().setScriptTimeLimit(std::chrono::duration<double>(0.05));
    const auto messages = errorsOf("while true do wait() for i = 1, 20000 do end end", 400);
    EXPECT_TRUE(messages.empty());
}

TEST_F(LuaWaitTest, AnEndlessLoopAfterAWaitIsStopped)
{
    scene().setScriptTimeLimit(std::chrono::duration<double>(0.05));
    const auto messages = errorsOf("script.onUpdate:connect(function() note('x') end) wait(0.25) while true do end", 3);
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_EQ(m_node->name(), "-");
}

/**
 * @brief Scripts sharing code, with the test's own folder as the content folder
 */
class LuaRequireTest : public LuaScriptRunTest {
  protected:
    void SetUp() override
    {
        LuaScriptRunTest::SetUp();
        m_node = root().add<Rapture::Node3D>("Node");
        m_previousFolder = std::filesystem::current_path();
        m_folder = std::filesystem::temp_directory_path() / "rapture_tests" / "LuaRequire";
        std::filesystem::remove_all(m_folder);
        std::filesystem::create_directories(m_folder / "content/scripts");
        std::filesystem::current_path(m_folder);
    }

    void TearDown() override
    {
        std::filesystem::current_path(m_previousFolder);
        std::filesystem::remove_all(m_folder);
        LuaScriptRunTest::TearDown();
    }

    Rapture::AssetHandle addModule(const std::string &name, std::string_view source)
    {
        const std::filesystem::path folder = m_folder / "content/scripts";
        writeModule(name, source);
        m_modules.push_back(Rapture::AssetManager::importAsset(
            Rapture::AssetImportFileRequest{.source = folder / (name + ".lua"), .output = folder, .name = name}));
        return m_modules.back()->handle();
    }

    void writeModule(const std::string &name, std::string_view source)
    {
        std::ofstream(m_folder / "content/scripts" / (name + ".lua"), std::ios::binary) << source;
    }

    std::vector<Rapture::LoggedMessage> play(std::string_view source)
    {
        addScript(*m_node, source);
        const uint64_t before = Rapture::MessageLog::revision();
        m_world->play();
        return Rapture::MessageLog::messagesSince(before);
    }

  protected:
    Rapture::Node3D *m_node = nullptr;

  private:
    std::filesystem::path m_folder;
    std::filesystem::path m_previousFolder;
    std::vector<Rapture::AssetRef> m_modules;
};

TEST_F(LuaRequireTest, EveryScriptGetsTheSameTableFromOneRun)
{
    addModule("counter", "local counter = {value = 0} log('loaded') return counter");
    auto *other = root().add<Rapture::Node3D>("Other");
    const std::string source = R"(
        local counter = require("scripts/counter")
        counter.value = counter.value + 1
        script.owner.name = "Count" .. counter.value
    )";
    addScript(*other, source);
    const auto messages = play(source);

    ASSERT_EQ(messages.size(), 1u);
    EXPECT_EQ(messages[0].count, 1u);
    EXPECT_NE(m_node->name(), other->name());
    EXPECT_TRUE(m_node->name() == "Count2" || other->name() == "Count2");
}

TEST_F(LuaRequireTest, AModuleKeepsItsGlobalsAndSeesNoScript)
{
    addModule("own", "leaked = 1 return {script = script}");
    play("local own = require('scripts/own') script.owner.name = tostring(leaked) .. tostring(own.script)");
    EXPECT_EQ(m_node->name(), "nilnil");
}

TEST_F(LuaRequireTest, AFunctionOfAModuleMayWait)
{
    addModule("slow", "return {rename = function(object) wait(0.25) object.name = 'Waited' end}");
    play("require('scripts/slow').rename(script.owner)");
    EXPECT_EQ(m_node->name(), "Node");
    update();
    EXPECT_EQ(m_node->name(), "Waited");
}

TEST_F(LuaRequireTest, AnErrorOrLogInAModuleNamesItsOwnLine)
{
    const Rapture::AssetHandle module = addModule("broken", "local broken = {}\nfunction broken.go()\nlog('here')\nerror('bad')\nend\nreturn broken");
    const auto messages = play("require('scripts/broken').go()");

    ASSERT_EQ(messages.size(), 2u);
    const Rapture::ScriptLocation logged{.script = module, .line = 3, .object = m_node->id()};
    const Rapture::ScriptLocation failed{.script = module, .line = 4, .object = m_node->id()};
    EXPECT_EQ(messages[0].location.location, decltype(Rapture::MessageLocation::location)(logged));
    EXPECT_EQ(messages[1].text, "bad");
    EXPECT_EQ(messages[1].location.location, decltype(Rapture::MessageLocation::location)(failed));
    ASSERT_EQ(messages[1].callStack.size(), 2u);
}

TEST_F(LuaRequireTest, AModuleThatDoesNotCompileNamesItsOwnLine)
{
    const Rapture::AssetHandle module = addModule("typo", "local x = 1\nlocal = 2\nreturn x");
    const auto messages = play("require('scripts/typo')");
    ASSERT_EQ(messages.size(), 1u);
    const Rapture::ScriptLocation failed{.script = module, .line = 2, .object = m_node->id()};
    EXPECT_EQ(messages[0].location.location, decltype(Rapture::MessageLocation::location)(failed));
}

TEST_F(LuaRequireTest, ModulesRequiringEachOtherAreNamed)
{
    addModule("first", "return {other = require('scripts/second')}");
    addModule("second", "return {other = require('scripts/first')}");
    const auto messages = play("require('scripts/first')");
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_NE(messages[0].text.find("scripts/first"), std::string::npos) << messages[0].text;
    EXPECT_NE(messages[0].text.find("scripts/second"), std::string::npos) << messages[0].text;
}

TEST_F(LuaRequireTest, WhatCannotBeRequiredSaysWhy)
{
    addModule("empty", "local nothing = 1");
    addModule("failing", "error('first time')");
    addModule("waiting", "wait(1) return {}");
    play(R"(
        local notes = {}
        for _, name in ipairs({"missing", "scripts/empty", "scripts/failing", "scripts/failing", "scripts/waiting"}) do
            notes[#notes + 1] = select(2, pcall(require, name))
        end
        script.owner.name = table.concat(notes, "|")
    )");
    const std::string notes(m_node->name());
    EXPECT_NE(notes.find("no script 'missing'"), std::string::npos) << notes;
    EXPECT_NE(notes.find("'scripts/empty' has to return something"), std::string::npos) << notes;
    EXPECT_NE(notes.find("first time"), std::string::npos) << notes;
    EXPECT_NE(notes.find("'scripts/failing' did not load"), std::string::npos) << notes;
    EXPECT_NE(notes.find("while a script loads"), std::string::npos) << notes;
}

TEST_F(LuaRequireTest, AFileChangedDuringPlayCountsFromTheNextPlay)
{
    const Rapture::AssetHandle module = addModule("version", "return 'Old'");
    addScript(*m_node, "wait(0.25) script.owner.name = require('scripts/version')");
    m_world->play();
    writeModule("version", "return 'New'");
    Rapture::AssetManager::markSourceChanged(Rapture::AssetManager::getAssetMetadata(module).getSourcePath());
    update();
    EXPECT_EQ(m_node->name(), "Old");

    m_world->stop();
    m_world->play();
    update();
    EXPECT_EQ(m_node->name(), "New");
}
