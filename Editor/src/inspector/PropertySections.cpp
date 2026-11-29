#include "PropertySections.h"

#include "Icons.h"
#include "ui/ControlTooltip.h"
#include "ui/chrome/HeaderLayouts.h"
#include "ui/controls/IconButton.h"

#include <components/checkbox.h>
#include <components/context_menu_item.h>
#include <components/common.h>
#include <components/text_input.h>

#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <string_view>

static constexpr float ROW_HEIGHT = 30.0f;
static constexpr float PICKER_ROW_HEIGHT = 80.0f;
static constexpr float PICKER_PREVIEW_SIZE = 56.0f;
static constexpr float INSTANCE_PICKER_ROW_HEIGHT = 52.0f;
static constexpr float LABEL_FRAC = 0.4f;
static constexpr float LABEL_PAD = 30.0f;
static constexpr float CONTROL_VPAD = 4.0f;
static constexpr float CONTROL_HPAD = 10.0f;
static constexpr float CONTROL_GAP = 6.0f;
static constexpr float SINGLE_FIELD_WIDTH = 190.0f;
static constexpr float AXIS_BAR_WIDTH = 3.0f;
static constexpr float REMOVE_BUTTON_SIZE = 20.0f;
static constexpr float REMOVE_ICON_SIZE = 10.0f;
static constexpr std::string_view REMOVE_BUTTON_CLASS = "property-remove-button";
static constexpr float RESET_COLUMN_WIDTH = 26.0f;
static constexpr float OPTIONAL_CHECKBOX_SIZE = 18.0f;
static constexpr float RESET_BUTTON_SIZE = 20.0f;
static constexpr float RESET_ICON_SIZE = 12.0f;
static constexpr std::string_view RESET_BUTTON_CLASS = "property-reset-button";
static constexpr ControlTooltip RESET_TOOLTIP = {.name = "Reset", .description = "Goes back to the default value"};

static constexpr std::array<std::string_view, 3> AXIS_BAR_CLASSES = {"axis-bar-x", "axis-bar-y", "axis-bar-z"};

static constexpr float HEADER_HEIGHT = PropertySection::HEADER_HEIGHT;
static constexpr float SECTION_SPACING = PropertySection::SECTION_SPACING;
static constexpr float SECTION_TOP_PAD = 4.0f;

static void s_labelCell(Amethyst::UIScope &cell, std::string_view label)
{
    cell.textLabel({
        .classes = {"property-label"},
        .base = {.position = Amethyst::UDim2(0.0f, LABEL_PAD, 0.0f, 0.0f), .size = Amethyst::UDim2(1.0f, -LABEL_PAD, 1.0f, 0.0f)},
        .label = std::string(label),
    });
}

static void s_removableLabelCell(Amethyst::UIScope &cell, std::string_view label, const std::function<void()> &onRemove)
{
    cell.textLabel({
        .classes = {"property-label"},
        .base = {.position = Amethyst::UDim2(0.0f, LABEL_PAD, 0.0f, 0.0f),
                 .size = Amethyst::UDim2(1.0f, -(LABEL_PAD + REMOVE_BUTTON_SIZE + CONTROL_HPAD), 1.0f, 0.0f)},
        .text = {.textTruncate = Amethyst::TextTruncate::ELLIPSIS},
        .label = std::string(label),
    });
    auto *remove = cell.get().add<IconButton>(Icons::SVG_X, REMOVE_ICON_SIZE, std::vector<std::string>{std::string(REMOVE_BUTTON_CLASS)});
    remove->setBaseProperties({
        .anchorPoint = Amethyst::vec2(1.0f, 0.5f),
        .position = Amethyst::UDim2(1.0f, -CONTROL_HPAD, 0.5f, 0.0f),
        .size = Amethyst::UDim2::fromOffset(REMOVE_BUTTON_SIZE, REMOVE_BUTTON_SIZE),
    });
    remove->track(remove->onMouseButton1ClickCb.connect([onRemove]() { onRemove(); }));
}

static void s_resetCell(Amethyst::UIScope &cell, const std::function<void()> &onReset)
{
    auto *reset = cell.get().add<IconButton>(Icons::SVG_REVERT, RESET_ICON_SIZE, std::vector<std::string>{std::string(RESET_BUTTON_CLASS)});
    reset->setBaseProperties({
        .anchorPoint = Amethyst::vec2(0.5f, 0.5f),
        .position = Amethyst::UDim2::fromScale(0.5f, 0.5f),
        .size = Amethyst::UDim2::fromOffset(RESET_BUTTON_SIZE, RESET_BUTTON_SIZE),
    });
    reset->track(reset->onMouseButton1ClickCb.connect([onReset]() { onReset(); }));
    ControlTooltip_attach(*reset, RESET_TOOLTIP);
}

static void s_assetPickerCell(Amethyst::UIScope &cell, std::optional<AssetPicker> &out, AssetPickerConfig config,
                              const std::function<void(Rapture::AssetHandle)> &onSelected)
{
    config.previewSize = PICKER_PREVIEW_SIZE;

    cell.frame(
        {
            .base = {.anchorPoint = glm::vec2(0.0f, 0.5f),
                     .position = Amethyst::UDim2(0.0f, CONTROL_HPAD, 0.5f, 0.0f),
                     .size = Amethyst::UDim2(1.0f, -2.0f * CONTROL_HPAD, 1.0f, -2.0f * CONTROL_VPAD)},
            .style = {.backgroundTransparency = 1.0f},
        },
        [&](Amethyst::FrameScope &wrap) {
            out.emplace(wrap, std::move(config), std::vector<std::string>{"property-input-field"});
            out->onAssetSelected = onSelected;
        });
}

void PropertySection::fieldTable(Amethyst::CollapsibleHeaderScope &ch, const std::function<void(Amethyst::TableScope &)> &fn)
{
    buildFieldTable(ch, [](Amethyst::TableScope &t) {
        t.column("", LABEL_FRAC, Amethyst::TableColumnSizing::FIXED);
        t.column("", 1.0f - LABEL_FRAC);
    }, fn);
}

void PropertySection::fieldTableWithResetColumn(Amethyst::CollapsibleHeaderScope &ch, const std::function<void(Amethyst::TableScope &)> &fn)
{
    buildFieldTable(ch, [](Amethyst::TableScope &t) {
        t.column("", LABEL_FRAC, Amethyst::TableColumnSizing::FIXED);
        t.column("", 1.0f - LABEL_FRAC);
        t.column({.sizing = Amethyst::TableColumnSizing::FIXED, .weight = 0.0f, .minWidth = RESET_COLUMN_WIDTH, .maxWidth = RESET_COLUMN_WIDTH});
    }, fn);
}

void PropertySection::buildFieldTable(Amethyst::CollapsibleHeaderScope &ch, const std::function<void(Amethyst::TableScope &)> &addColumns,
                                      const std::function<void(Amethyst::TableScope &)> &fn)
{
    ch.table(
        {
            .table =
                {
                    .rowHeight = ROW_HEIGHT,
                    .separatorMode = Amethyst::TableSeparatorMode::BOTH,
                    .separatorColor = Amethyst::Color4::fromHex(0x181818),
                    .showHeader = false,
                    .rowBackgroundColor = Amethyst::Color4(0.0f, 0.0f, 0.0f, 0.0f),
                    .rowAlternateColor = Amethyst::Color4(0.0f, 0.0f, 0.0f, 0.0f),
                    .selectedRowColor = Amethyst::Color4(0.0f, 0.0f, 0.0f, 0.0f),
                    .scrollBarVisibility = Amethyst::ScrollBarVisibility::NEVER,
                },
        },
        [&](Amethyst::TableScope &t) {
            addColumns(t);
            fn(t);
            m_bodyHeight = t.component.contentHeight();
            t.component.setBaseProperties({.size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, m_bodyHeight)});
        });
}

static void s_vec3Fields(Amethyst::UIScope &cell, double (&values)[3], double speed, double min, double max,
                         const std::function<void(void)> &onChanged, std::span<const std::string_view> axisBarClasses)
{
    const float w = 1.0f / 3.0f;
    for (int axis = 0; axis < 3; ++axis) {
        // the outer edges take the control padding, the inner ones half the gutter each
        float leftInset = axis == 0 ? CONTROL_HPAD : CONTROL_GAP * 0.5f;
        float rightInset = axis == 2 ? CONTROL_HPAD : CONTROL_GAP * 0.5f;

        cell.dragFloat(
            {
                .classes = {"property-input-field"},
                .base = {.anchorPoint = glm::vec2(0.0f, 0.5f),
                         .position = Amethyst::UDim2(axis * w, leftInset, 0.5f, 0.0f),
                         .size = Amethyst::UDim2(w, -(leftInset + rightInset), 1.0f, -2.0f * CONTROL_VPAD)},
                .speed = speed,
                .min = min,
                .max = max,
                .value = &values[axis],
            },
            [onChanged, axis, axisBarClasses](Amethyst::DragFloatScope &d) {
                if (!axisBarClasses.empty()) {
                    d.frame({
                        .classes = {std::string(axisBarClasses[axis])},
                        .base =
                            {
                                .interactable = false,
                                .size = Amethyst::UDim2(0.0f, AXIS_BAR_WIDTH, 1.0f, 0.0f),
                            },
                    });
                }
                d.component.onValueChanged = [onChanged](double) {
                    if (onChanged) {
                        onChanged();
                    }
                };
            });
    }
}

static void s_rowVec3(Amethyst::TableScope &t, std::string_view label, double (&values)[3], double speed, double min, double max,
                      const std::function<void(void)> &onChanged, std::span<const std::string_view> axisBarClasses)
{
    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([&values, speed, min, max, onChanged, axisBarClasses](Amethyst::UIScope &cell) {
            s_vec3Fields(cell, values, speed, min, max, onChanged, axisBarClasses);
        });
    });
}

void PropertySection::rowVec3(Amethyst::TableScope &t, std::string_view label, double (&values)[3], double speed, double min,
                              double max, const std::function<void(void)> &onChanged)
{
    s_rowVec3(t, label, values, speed, min, max, callBeforeEditFirst(onChanged), {});
}

void PropertySection::rowAxesVec3(Amethyst::TableScope &t, std::string_view label, double (&values)[3], double speed, double min,
                                  double max, const std::function<void(void)> &onChanged)
{
    s_rowVec3(t, label, values, speed, min, max, callBeforeEditFirst(onChanged), AXIS_BAR_CLASSES);
}

void PropertySection::rowSlider(Amethyst::TableScope &t, std::string_view label, float *value, float min, float max,
                                const std::function<void(float)> &onChanged, std::string format, const std::function<void()> &onReset)
{
    const std::function<void(float)> edit = callBeforeEditFirst(onChanged);
    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([value, min, max, edit, format](Amethyst::UIScope &cell) {
            cell.sliderFloat(
                {
                    .classes = {"property-input-field", "property-slider"},
                    .base = {.anchorPoint = glm::vec2(0.0f, 0.5f),
                             .position = Amethyst::UDim2(0.0f, CONTROL_HPAD, 0.5f, 0.0f),
                             .size = Amethyst::UDim2(0.0f, SINGLE_FIELD_WIDTH, 1.0f, -2.0f * CONTROL_VPAD)},
                    .format = format,
                    .min = min,
                    .max = max,
                    .value = value,
                },
                [edit](Amethyst::SliderFloatScope &s) { s.component.onValueChanged = edit; });
        });
        if (onReset) {
            tr.cell([reset = callBeforeEditFirst(onReset)](Amethyst::UIScope &cell) { s_resetCell(cell, reset); });
        }
    });
}

Amethyst::TextInput *PropertySection::rowTextInput(Amethyst::TableScope &t, std::string_view label, std::string_view text,
                                                  const std::function<void(const std::string &)> &onCommitted)
{
    Amethyst::TextInput *input = nullptr;
    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([&](Amethyst::UIScope &cell) {
            input = cell.get().add<Amethyst::TextInput>();
            input->addClass("property-input-field");
            input->setText(std::string(text));
            input->setBaseProperties({
                .anchorPoint = Amethyst::vec2(0.0f, 0.5f),
                .position = Amethyst::UDim2(0.0f, CONTROL_HPAD, 0.5f, 0.0f),
                .size = Amethyst::UDim2(1.0f, -2.0f * CONTROL_HPAD, 1.0f, -2.0f * CONTROL_VPAD),
            });
            input->setTextInputProperties({.text = {.textYAlignment = Amethyst::TextYAlignment::CENTER}});
        });
    });

    const std::function<void(const std::string &)> commit = callBeforeEditFirst(onCommitted);
    input->onEnterPressed = [input, commit]() { commit(input->getText()); };
    input->onFocusLost = [input, commit]() { commit(input->getText()); };
    return input;
}

Amethyst::TextLabel *PropertySection::rowText(Amethyst::TableScope &t, std::string_view label, std::string_view value)
{
    Amethyst::TextLabel *result = nullptr;

    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([value, &result](Amethyst::UIScope &cell) {
            cell.textLabel(
                {
                    .classes = {"property-label"},
                    .base = {.position = Amethyst::UDim2(0.0f, CONTROL_HPAD, 0.0f, 0.0f),
                             .size = Amethyst::UDim2(1.0f, -CONTROL_HPAD, 1.0f, 0.0f)},
                    .label = std::string(value),
                },
                [&result](Amethyst::TextLabelScope &tl) { result = &tl.component; });
        });
    });

    return result;
}

void PropertySection::fieldCheckbox(Amethyst::UIScope &cell, bool *value, const std::function<void(bool)> &onChanged)
{
    cell.checkbox({.base = {.anchorPoint = glm::vec2(0.0f, 0.5f),
                            .position = Amethyst::UDim2(0.0f, CONTROL_HPAD, 0.5f, 0.0f),
                            .size = Amethyst::UDim2::fromOffset(18.0f, 18.0f)},
                   .value = value},
                  [edit = callBeforeEditFirst(onChanged)](Amethyst::CheckboxScope &c) { c.component.onValueChanged = edit; });
}

void PropertySection::rowIntField(Amethyst::TableScope &t, std::string_view label, int32_t *value, FieldBounds bounds,
                                  const std::function<void(void)> &onChanged)
{
    const int64_t min = bounds.min.has_value() ? static_cast<int64_t>(std::ceil(bounds.min->x)) : std::numeric_limits<int64_t>::min();
    const int64_t max = bounds.max.has_value() ? static_cast<int64_t>(std::floor(bounds.max->x)) : std::numeric_limits<int64_t>::max();
    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([value, min, max, edit = callBeforeEditFirst(onChanged)](Amethyst::UIScope &cell) {
            cell.dragInt(
                {
                    .classes = {"property-input-field"},
                    .base = {.anchorPoint = glm::vec2(0.0f, 0.5f),
                             .position = Amethyst::UDim2(0.0f, CONTROL_HPAD, 0.5f, 0.0f),
                             .size = Amethyst::UDim2(0.0f, SINGLE_FIELD_WIDTH, 1.0f, -2.0f * CONTROL_VPAD)},
                    .min = min,
                    .max = max,
                },
                [value, edit](Amethyst::DragIntScope &d) {
                    d.component.valueI = value;
                    d.component.onValueChanged = [edit](int64_t) { edit(); };
                });
        });
    });
}

void PropertySection::rowCheckbox(Amethyst::TableScope &t, std::string_view label, bool *value,
                                  const std::function<void(bool)> &onChanged)
{
    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([this, value, onChanged](Amethyst::UIScope &cell) { fieldCheckbox(cell, value, onChanged); });
    });
}

void PropertySection::rowColor(Amethyst::TableScope &t, std::string_view label, std::optional<ColorField> &out,
                               const glm::vec3 &initial, const std::function<void(const glm::vec3 &)> &onChanged)
{
    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([&](Amethyst::UIScope &cell) {
            cell.frame(
                {
                    .base = {.anchorPoint = glm::vec2(0.0f, 0.5f),
                             .position = Amethyst::UDim2(0.0f, CONTROL_HPAD, 0.5f, 0.0f),
                             .size = Amethyst::UDim2(1.0f, -2.0f * CONTROL_HPAD, 1.0f, -2.0f * CONTROL_VPAD)},
                    .style = {.backgroundTransparency = 1.0f},
                },
                [&](Amethyst::FrameScope &wrap) {
                    out.emplace(wrap, Amethyst::Color3(initial.x, initial.y, initial.z),
                                std::vector<std::string>{"property-input-field"});
                    out->onColorChanged = [this, onChanged](const Amethyst::Color4 &c) {
                        if (onBeforeEdit) {
                            onBeforeEdit();
                        }
                        if (onChanged) {
                            onChanged(glm::vec3(c.r, c.g, c.b));
                        }
                    };
                });
        });
    });
}

void PropertySection::rowAssetPicker(Amethyst::TableScope &t, std::string_view label, std::optional<AssetPicker> &out,
                                     AssetPickerConfig config, const std::function<void(Rapture::AssetHandle)> &onSelected,
                                     const std::function<void()> &onReset)
{
    t.row(PICKER_ROW_HEIGHT, [&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([&](Amethyst::UIScope &cell) { s_assetPickerCell(cell, out, std::move(config), callBeforeEditFirst(onSelected)); });
        if (onReset) {
            tr.cell([reset = callBeforeEditFirst(onReset)](Amethyst::UIScope &cell) { s_resetCell(cell, reset); });
        }
    });
}

void PropertySection::rowInstancePicker(Amethyst::TableScope &t, std::string_view label, std::optional<InstancePicker> &out,
                                        const Rapture::TypeInfo &type,
                                        const std::function<void(Rapture::SceneObject *)> &onSelected)
{
    t.row(INSTANCE_PICKER_ROW_HEIGHT, [&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([&](Amethyst::UIScope &cell) {
            cell.frame(
                {
                    .base = {.anchorPoint = glm::vec2(0.0f, 0.5f),
                             .position = Amethyst::UDim2(0.0f, CONTROL_HPAD, 0.5f, 0.0f),
                             .size = Amethyst::UDim2(1.0f, -2.0f * CONTROL_HPAD, 1.0f, -2.0f * CONTROL_VPAD)},
                    .style = {.backgroundTransparency = 1.0f},
                },
                [&](Amethyst::FrameScope &wrap) {
                    out.emplace(wrap, type);
                    out->onInstanceSelected = callBeforeEditFirst(onSelected);
                });
        });
    });
}

Amethyst::Dropdown *PropertySection::rowDropdown(Amethyst::TableScope &t, std::string_view label, std::string_view current,
                                                 const std::vector<std::string> &options, const std::function<void(int)> &onSelect)
{
    Amethyst::Dropdown *dropdown = nullptr;
    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([&](Amethyst::UIScope &cell) {
            cell.dropdown(
                {
                    .classes = {"property-input-field", "property-dropdown"},
                    .base = {.anchorPoint = glm::vec2(0.0f, 0.5f),
                             .position = Amethyst::UDim2(0.0f, CONTROL_HPAD, 0.5f, 0.0f),
                             .size = Amethyst::UDim2(0.0f, SINGLE_FIELD_WIDTH, 1.0f, -2.0f * CONTROL_VPAD)},
                    .text = {.textXAlignment = Amethyst::TextXAlignment::LEFT, .textYAlignment = Amethyst::TextYAlignment::CENTER},
                    .label = std::string(current),
                },
                [&](Amethyst::DropdownScope &d) {
                    dropdown = &d.component;
                    for (size_t i = 0; i < options.size(); ++i) {
                        d.action(options[i], [this, onSelect, i]() {
                            if (onBeforeEdit) {
                                onBeforeEdit();
                            }
                            if (onSelect) {
                                onSelect(static_cast<int>(i));
                            }
                        });
                    }
                });
        });
    });
    return dropdown;
}

void PropertySection::fieldDragFloat(Amethyst::UIScope &cell, double *value, double speed, double min, double max, std::string format,
                                     const std::function<void(double)> &onChanged)
{
    cell.dragFloat(
        {
            .classes = {"property-input-field"},
            .base = {.anchorPoint = glm::vec2(0.0f, 0.5f),
                     .position = Amethyst::UDim2(0.0f, CONTROL_HPAD, 0.5f, 0.0f),
                     .size = Amethyst::UDim2(0.0f, SINGLE_FIELD_WIDTH, 1.0f, -2.0f * CONTROL_VPAD)},
            .format = std::move(format),
            .speed = speed,
            .min = min,
            .max = max,
            .value = value,
        },
        [edit = callBeforeEditFirst(onChanged)](Amethyst::DragFloatScope &d) { d.component.onValueChanged = edit; });
}

void PropertySection::fieldVec3(Amethyst::UIScope &cell, double (&values)[3], double speed, double min, double max,
                                const std::function<void(void)> &onChanged)
{
    s_vec3Fields(cell, values, speed, min, max, callBeforeEditFirst(onChanged), AXIS_BAR_CLASSES);
}

void PropertySection::rowDragFloat(Amethyst::TableScope &t, std::string_view label, double *value, double speed, double min,
                                   double max, std::string format, const std::function<void(double)> &onChanged)
{
    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([this, value, speed, min, max, format, onChanged](Amethyst::UIScope &cell) {
            fieldDragFloat(cell, value, speed, min, max, format, onChanged);
        });
    });
}

void PropertySection::rowRemovable(Amethyst::TableScope &t, std::string_view label, const std::function<void()> &onRemove,
                                   const std::function<void(Amethyst::UIScope &)> &fillField)
{
    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label, remove = callBeforeEditFirst(onRemove)](Amethyst::UIScope &cell) { s_removableLabelCell(cell, label, remove); });
        tr.cell([fillField](Amethyst::UIScope &cell) { fillField(cell); });
    });
}

static void s_floatFieldsCell(Amethyst::UIScope &cell, std::span<float> values, bool wholeNumbers, const FieldBounds &bounds,
                              const std::function<void(void)> &edit)
{
    const size_t count = values.size();
    const float share = 1.0f / static_cast<float>(count);
    for (size_t i = 0; i < count; ++i) {
        const auto component = static_cast<glm::length_t>(i);
        const double min = bounds.min.has_value() ? static_cast<double>((*bounds.min)[component]) : std::numeric_limits<double>::lowest();
        const double max = bounds.max.has_value() ? static_cast<double>((*bounds.max)[component]) : std::numeric_limits<double>::max();
        // the outer edges take the control padding, the inner ones half the gutter each
        const float leftInset = i == 0 ? CONTROL_HPAD : CONTROL_GAP * 0.5f;
        const float rightInset = i + 1 == count ? CONTROL_HPAD : CONTROL_GAP * 0.5f;

        cell.dragFloat(
            {
                .classes = {"property-input-field"},
                .base = {.anchorPoint = glm::vec2(0.0f, 0.5f),
                         .position = Amethyst::UDim2(static_cast<float>(i) * share, leftInset, 0.5f, 0.0f),
                         .size = Amethyst::UDim2(share, -(leftInset + rightInset), 1.0f, -2.0f * CONTROL_VPAD)},
                .format = wholeNumbers ? "%.0f" : "%.3f",
                .speed = wholeNumbers ? 1.0 : 0.01,
                .min = min,
                .max = max,
            },
            [&values, i, edit](Amethyst::DragFloatScope &d) {
                d.component.valueF = &values[i];
                d.component.onValueChanged = [edit](double) { edit(); };
            });
    }
}

void PropertySection::rowFloatFields(Amethyst::TableScope &t, std::string_view label, std::span<float> values, bool wholeNumbers,
                                     const std::function<void(void)> &onChanged, const std::function<void()> &onReset, FieldBounds bounds)
{
    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([values, wholeNumbers, bounds, edit = callBeforeEditFirst(onChanged)](Amethyst::UIScope &cell) {
            s_floatFieldsCell(cell, values, wholeNumbers, bounds, edit);
        });
        if (onReset) {
            tr.cell([reset = callBeforeEditFirst(onReset)](Amethyst::UIScope &cell) { s_resetCell(cell, reset); });
        }
    });
}

void PropertySection::rowOptionalFloatFields(Amethyst::TableScope &t, std::string_view label, bool *enabled, std::span<float> values,
                                             bool wholeNumbers, const std::function<void(bool)> &onToggled,
                                             const std::function<void(void)> &onChanged)
{
    t.row([&](Amethyst::TableRowScope &tr) {
        tr.cell([label](Amethyst::UIScope &cell) { s_labelCell(cell, label); });
        tr.cell([values, wholeNumbers, enabled, toggle = callBeforeEditFirst(onToggled), edit = callBeforeEditFirst(onChanged)](
                    Amethyst::UIScope &cell) {
            const float fieldsLeft = CONTROL_HPAD + OPTIONAL_CHECKBOX_SIZE;
            Amethyst::Frame *fields = nullptr;
            cell.frame(
                {
                    .base = {.position = Amethyst::UDim2::fromOffset(fieldsLeft, 0.0f),
                             .size = Amethyst::UDim2(1.0f, -fieldsLeft, 1.0f, 0.0f),
                             .visible = *enabled},
                    .style = {.backgroundTransparency = 1.0f},
                },
                [&](Amethyst::FrameScope &frame) {
                    fields = &frame.component;
                    s_floatFieldsCell(frame, values, wholeNumbers, FieldBounds{}, edit);
                });
            cell.checkbox({.base = {.anchorPoint = glm::vec2(0.0f, 0.5f),
                                    .position = Amethyst::UDim2(0.0f, CONTROL_HPAD, 0.5f, 0.0f),
                                    .size = Amethyst::UDim2::fromOffset(OPTIONAL_CHECKBOX_SIZE, OPTIONAL_CHECKBOX_SIZE)},
                           .value = enabled},
                          [fields, toggle](Amethyst::CheckboxScope &c) {
                              c.component.onValueChanged = [fields, toggle](bool on) {
                                  fields->setBaseProperties({.visible = on});
                                  toggle(on);
                              };
                          });
        });
    });
}

PropertySectionList::PropertySectionList(Amethyst::Frame &parent, Amethyst::ScrollingFrameProperties props)
{
    Amethyst::UIScope(parent).scrollingFrame(std::move(props), [this](Amethyst::ScrollingFrameScope &sf) {
        m_view = &sf.component;
        m_viewDestroyConn = m_view->onDestroy.connect([this](Amethyst::Instance *) {
            m_view = nullptr;
            m_removeMenu = nullptr;
            m_active.clear();
            m_sections.clear();
        });
    });

    m_removeMenu = parent.add<Amethyst::ContextMenu>();
}

void PropertySectionList::showRemoveMenu(PropertySection &section, Amethyst::UIObject &anchor)
{
    if (m_removeMenu == nullptr) {
        return;
    }

    std::vector<std::unique_ptr<Amethyst::ContextMenu::ItemData>> items;
    items.push_back(Amethyst::makeActionItem("Delete", [this, &section]() {
        if (section.onBeforeEdit) {
            section.onBeforeEdit();
        }
        section.remove();
        m_refreshRequested = true;
    }));
    m_removeMenu->setItems(std::move(items));
    m_removeMenu->show(&anchor);
}

void PropertySectionList::refresh(const std::function<void()> &fn)
{
    m_active.clear();
    if (fn) {
        fn();
    }
    rebuildRequestedSections();
    relayout();
}

bool PropertySectionList::consumeRefreshRequest()
{
    const bool requested = m_refreshRequested;
    m_refreshRequested = false;
    return requested;
}

void PropertySectionList::buildSection(PropertySection &section)
{
    if (m_view == nullptr) {
        return;
    }

    section.requestRefresh = [this, &section]() {
        m_refreshRequested = true;
        m_rebuildRequested.insert(&section);
    };
    section.requestRelayout = [this]() { relayout(); };
    section.requestRemoveMenu = [this](PropertySection &removed, Amethyst::UIObject &anchor) { showRemoveMenu(removed, anchor); };

    Amethyst::UIScope(*m_view).collapsibleHeader(
        {
            .classes = {"component-header"},
            .base =
                {
                    .position = Amethyst::UDim2::fromOffset(0.0f, SECTION_TOP_PAD),
                    .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, HEADER_HEIGHT),
                },
            .style = {.backgroundTransparency = 1.0f},
            .header =
                {
                    .titleStyle = {.fontSize = 13.0f},
                    .headerHeight = HEADER_HEIGHT,
                },
        },
        [&](Amethyst::CollapsibleHeaderScope &ch) {
            section.header = &ch.component;
            std::function<void(Amethyst::UIObject &)> onMenuClicked;
            if (section.isRemovable()) {
                onMenuClicked = [this, &section](Amethyst::UIObject &button) { showRemoveMenu(section, button); };
            }
            ch.header(componentHeaderLayout(section.title(), section.icon(), std::move(onMenuClicked)));
            section.buildBody(ch);
            section.header->setBaseProperties({.size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, HEADER_HEIGHT + section.bodyHeight())});
        });

    section.header->onToggled = [this](bool) { relayout(); };
}

void PropertySectionList::destroySection(PropertySection &section)
{
    if (m_view != nullptr && section.header != nullptr) {
        m_view->removeChild(section.header);
    }
    std::erase(m_active, &section);
    m_rebuildRequested.erase(&section);
}

void PropertySectionList::rebuildRequestedSections()
{
    for (PropertySection *section : m_active) {
        if (!m_rebuildRequested.contains(section)) {
            continue;
        }

        if (m_view != nullptr && section->header != nullptr) {
            m_view->removeChild(section->header);
            section->header = nullptr;
        }
        buildSection(*section);
    }
    m_rebuildRequested.clear();
}

void PropertySectionList::relayout()
{
    if (m_view == nullptr) {
        return;
    }

    float y = SECTION_TOP_PAD;
    for (PropertySection *section : m_active) {
        bool expanded = static_cast<bool>(section->header->getCollapsibleHeaderProperties().expanded);
        float bodyHeight = expanded ? section->bodyHeight() : 0.0f;

        section->header->setBaseProperties({
            .position = Amethyst::UDim2::fromOffset(0.0f, y),
            .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, HEADER_HEIGHT + bodyHeight),
        });

        y += HEADER_HEIGHT + bodyHeight + SECTION_SPACING;
    }

    m_view->setScrollingFrameProperties({.canvasSize = Amethyst::UDim2(glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, y))});
}

void PropertySectionList::sync()
{
    for (PropertySection *section : m_active) {
        section->sync();
    }
}

void PropertySectionList::setVisible(bool visible)
{
    if (m_view != nullptr) {
        m_view->setBaseProperties({.visible = visible});
    }
}
