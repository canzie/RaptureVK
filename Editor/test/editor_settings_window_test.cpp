#include "ui/EditorSettingsWindow.h"

#include "common/ui_test_helpers.h"

#include <components/checkbox.h>
#include <components/drag.h>
#include <components/dropdown.h>
#include <components/overlay_layer.h>
#include <components/text_button.h>
#include <components/text_input.h>
#include <components/text_label.h>

#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <string_view>

using namespace Amethyst;

struct EditorSettingsWindowTest : ::testing::Test {
    AmethystTest::TestWindow window{1600.0f, 900.0f};
    EditorConfig config;
    int appliedCount = 0;
    std::unique_ptr<EditorSettingsWindow> settings;

    void SetUp() override
    {
        auto *editor = window->add<Frame>();
        editor->setBaseProperties({.size = UDim2::fromScale(1.0f, 1.0f)});
        settings = std::make_unique<EditorSettingsWindow>(*editor, config);
        settings->onApplied = [this]() { appliedCount++; };
        settings->open();
        window.layout();
    }

    static UIObject *findShown(Instance &parent, const std::function<bool(UIObject &)> &matches)
    {
        for (const auto &child : parent.getChildren()) {
            UIObject *object = child->asUiObject();
            if (object == nullptr || !static_cast<bool>(object->getBaseProperties().visible)) {
                continue;
            }
            if (matches(*object)) {
                return object;
            }
            if (UIObject *found = findShown(*object, matches)) {
                return found;
            }
        }
        return nullptr;
    }

    UIObject *findText(std::string_view text)
    {
        return findShown(*window->getOverlayLayer(), [text](UIObject &object) {
            if (auto *label = dynamic_cast<TextLabel *>(&object)) {
                return label->getText() == text;
            }
            auto *button = dynamic_cast<TextButton *>(&object);
            return button != nullptr && button->getText() == text;
        });
    }

    template <typename T> T *findControl()
    {
        return static_cast<T *>(findShown(*window->getOverlayLayer(), [](UIObject &object) { return dynamic_cast<T *>(&object) != nullptr; }));
    }

    void click(UIObject *object)
    {
        ASSERT_NE(object, nullptr);
        const vec2 center = object->absolutePosition + object->absoluteSize * 0.5f;
        window.click(static_cast<int32_t>(center.x), static_cast<int32_t>(center.y));
        window.layout();
    }
};

TEST_F(EditorSettingsWindowTest, EditsReachTheConfigOnlyOnceApplied)
{
    click(findText("System"));
    EXPECT_EQ(findText("Apply"), nullptr);

    click(findControl<Checkbox>());
    EXPECT_TRUE(config.getBool(EDITOR_CONFIG_COMMAND_SOCKET));

    click(findText("Apply"));
    EXPECT_FALSE(config.getBool(EDITOR_CONFIG_COMMAND_SOCKET));
    EXPECT_EQ(appliedCount, 1);
    EXPECT_EQ(findText("Apply"), nullptr);
}

TEST_F(EditorSettingsWindowTest, CancelPutsBackWhatIsApplied)
{
    click(findText("System"));
    Checkbox *checkbox = findControl<Checkbox>();
    click(checkbox);
    EXPECT_FALSE(*checkbox->value);

    click(findText("Cancel"));
    EXPECT_TRUE(*checkbox->value);
    EXPECT_EQ(findText("Cancel"), nullptr);
    EXPECT_EQ(appliedCount, 0);
}

TEST_F(EditorSettingsWindowTest, ClosingDropsEdits)
{
    click(findText("System"));
    click(findControl<Checkbox>());
    settings->close();
    window.layout();
    EXPECT_EQ(findText("System"), nullptr);

    settings->open();
    window.layout();
    EXPECT_TRUE(*findControl<Checkbox>()->value);
    EXPECT_EQ(findText("Apply"), nullptr);
    EXPECT_TRUE(config.getBool(EDITOR_CONFIG_COMMAND_SOCKET));
}

TEST_F(EditorSettingsWindowTest, MovesWithItsTitleBar)
{
    UIObject *title = findText("Editor Settings");
    ASSERT_NE(title, nullptr);
    const vec2 before = title->absolutePosition;
    const vec2 grabbed = before + vec2(5.0f, 5.0f);
    window.press(static_cast<int32_t>(grabbed.x), static_cast<int32_t>(grabbed.y));
    window.move(static_cast<int32_t>(grabbed.x) + 40, static_cast<int32_t>(grabbed.y) + 30);
    window.release(static_cast<int32_t>(grabbed.x) + 40, static_cast<int32_t>(grabbed.y) + 30);
    window.layout();
    EXPECT_FLOAT_EQ(title->absolutePosition.x, before.x + 40.0f);
    EXPECT_FLOAT_EQ(title->absolutePosition.y, before.y + 30.0f);
}

TEST_F(EditorSettingsWindowTest, CustomLimitIsLockedUntilItIsChosen)
{
    click(findText("System"));
    EXPECT_NE(findText("fps"), nullptr);
    DragInt *customLimit = findControl<DragInt>();
    ASSERT_NE(customLimit, nullptr);
    EXPECT_FALSE(static_cast<bool>(customLimit->getBaseProperties().interactable));

    click(findControl<Dropdown>());
    click(findText("Custom"));
    EXPECT_TRUE(static_cast<bool>(customLimit->getBaseProperties().interactable));

    click(findText("Apply"));
    EXPECT_EQ(config.getInt(EDITOR_CONFIG_FRAMERATE_LIMIT_MODE), FRAMERATE_LIMIT_CUSTOM);
    EXPECT_EQ(config.getInt(EDITOR_CONFIG_FRAMERATE_LIMIT), 60);
}

TEST_F(EditorSettingsWindowTest, SearchLooksThroughEveryCategory)
{
    EXPECT_EQ(findText("Indent width"), nullptr);
    findControl<TextInput>()->setText("INDENT");
    window.layout();
    EXPECT_NE(findText("Indent width"), nullptr);
    EXPECT_EQ(findText("Memory limit"), nullptr);

    findControl<TextInput>()->setText("nothing like this");
    window.layout();
    EXPECT_NE(findText("No settings found"), nullptr);
}

TEST_F(EditorSettingsWindowTest, CategoryWithoutSettingsSaysSo)
{
    click(findText("Viewport"));
    EXPECT_NE(findText("There is nothing to set here yet"), nullptr);
    EXPECT_EQ(findText("Memory limit"), nullptr);

    click(findText("All"));
    EXPECT_EQ(findText("There is nothing to set here yet"), nullptr);
    EXPECT_NE(findText("Memory limit"), nullptr);
    EXPECT_NE(findText("Indent width"), nullptr);
}

TEST_F(EditorSettingsWindowTest, EditingDoesNotMoveTheRowsSideways)
{
    click(findText("All"));
    UIObject *name = findText("Steps to keep");
    ASSERT_NE(name, nullptr);
    const float widthBefore = name->absoluteSize.x;
    click(findControl<Checkbox>());
    ASSERT_NE(findText("Apply"), nullptr);
    EXPECT_FLOAT_EQ(name->absoluteSize.x, widthBefore);
}
