#include "MaterialDetailsPanel.h"

#include "Icons.h"
#include "inspector/AssetEditors.h"
#include "panels/NodeEditorPanel.h"
#include "ui/GraphVisuals.h"

#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/assets/asset_manager/AssetManager.h>

#include <components/text_input.h>
#include <components/ui_scope.h>

#include <array>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <vector>

static constexpr float CONTENT_TOP = 4.0f;

static std::string s_formatValues(std::span<const float> values, bool wholeNumbers)
{
    std::string text;
    for (size_t i = 0; i < values.size(); ++i) {
        if (i > 0) {
            text += ", ";
        }
        text += wholeNumbers ? std::to_string(static_cast<int64_t>(values[i])) : std::format("{:.3f}", values[i]);
    }
    return text;
}

static void s_readPinValueIntoFields(const Rapture::PinValue &value, Rapture::PinType type, std::array<float, 4> &fields)
{
    if (type == Rapture::PinType::INT) {
        fields = {static_cast<float>(value.i), 0.0f, 0.0f, 0.0f};
        return;
    }
    fields = {value.v4.x, value.v4.y, value.v4.z, value.v4.w};
}

static Rapture::PinValue s_pinValueFromFields(Rapture::PinType type, const std::array<float, 4> &fields)
{
    switch (type) {
    case Rapture::PinType::INT:
        return Rapture::PinValue(static_cast<int32_t>(fields[0]));
    case Rapture::PinType::VEC2:
        return Rapture::PinValue(glm::vec2(fields[0], fields[1]));
    case Rapture::PinType::VEC3:
        return Rapture::PinValue(glm::vec3(fields[0], fields[1], fields[2]));
    case Rapture::PinType::VEC4:
        return Rapture::PinValue(glm::vec4(fields[0], fields[1], fields[2], fields[3]));
    case Rapture::PinType::FLOAT:
    case Rapture::PinType::TEXTURE:
        break;
    }
    return Rapture::PinValue(fields[0]);
}

static std::string s_formatBound(const std::optional<Rapture::PinValue> &bound, Rapture::PinType type)
{
    if (!bound.has_value()) {
        return "None";
    }
    std::array<float, 4> values = {};
    s_readPinValueIntoFields(*bound, type, values);
    return s_formatValues(std::span<const float>(values.data(), Rapture::Graph_pinTypeComponents(type)), type == Rapture::PinType::INT);
}

/**
 * @brief The section showing one graph node: its variant, its texture and its values
 */
class GraphNodeSection : public PropertySection {
  public:
    GraphNodeSection(NodeEditorPanel &graph, uint32_t nodeId)
        : m_graph(graph), m_nodeId(nodeId), m_title(graph.getGraphEditor().getNodeTitle(nodeId)),
          m_icon(MaterialNodeCategory_getVisuals()[graph.getGraphEditor().getNodeCategory(nodeId)].iconSvg)
    {
    }

    const char *title() const override { return m_title.c_str(); }
    const char *icon() const override { return m_icon; }

    void buildBody(Amethyst::CollapsibleHeaderScope &ch) override
    {
        if (m_graph.isReadOnly()) {
            buildReadOnlyBody(ch);
            return;
        }

        fieldTable(ch, [this](Amethyst::TableScope &t) {
            bool anyRow = false;

            const std::vector<std::string> variants = m_graph.getGraphEditor().getNodeVariantLabels(m_nodeId);
            if (!variants.empty()) {
                rowDropdown(t, "Type", m_graph.getGraphEditor().getNodeVariantLabel(m_nodeId), variants,
                            [this](int index) { m_graph.getGraphEditor().setNodeVariant(m_nodeId, static_cast<size_t>(index)); });
                anyRow = true;
            }

            if (m_graph.samplesTextureAsset(m_nodeId)) {
                rowAssetPicker(t, "Texture", m_texturePicker, AssetPickerConfig{.types = {Rapture::ASSET_TEXTURE}},
                               [this](Rapture::AssetHandle handle) { m_graph.setNodeTexture(m_nodeId, handle); });
                m_texturePicker->setAsset(m_graph.getNodeTexture(m_nodeId));
                anyRow = true;
            }

            for (const PinGraphEditor::NodeValueRow &row : m_graph.getGraphEditor().getNodeValueRows(m_nodeId)) {
                const bool bounded = row.bounds.min.has_value() && row.bounds.max.has_value();
                if (row.connected) {
                    rowText(t, row.label, "Connected");
                } else if (row.integerValue != nullptr) {
                    rowIntField(t, row.label, row.integerValue, row.bounds,
                                [this]() { m_graph.getGraphEditor().refreshNodeFields(m_nodeId); });
                } else if (bounded && row.values.size() == 1) {
                    rowSlider(
                        t, row.label, &row.values[0], row.bounds.min->x, row.bounds.max->x,
                        [this](float) { m_graph.getGraphEditor().refreshNodeFields(m_nodeId); }, "%.3f");
                } else {
                    rowFloatFields(
                        t, row.label, row.values, false, [this]() { m_graph.getGraphEditor().refreshNodeFields(m_nodeId); }, {},
                        row.bounds);
                }
                anyRow = true;
            }

            if (!anyRow) {
                rowText(t, "Category", m_graph.getGraphEditor().getNodeCategoryName(m_nodeId));
            }
        });
    }

    void sync() override {}

  private:
    void buildReadOnlyBody(Amethyst::CollapsibleHeaderScope &ch)
    {
        fieldTable(ch, [this](Amethyst::TableScope &t) {
            if (!m_graph.getGraphEditor().getNodeVariantLabels(m_nodeId).empty()) {
                rowText(t, "Type", m_graph.getGraphEditor().getNodeVariantLabel(m_nodeId));
            }
            if (m_graph.samplesTextureAsset(m_nodeId)) {
                const Rapture::AssetHandle texture = m_graph.getNodeTexture(m_nodeId);
                rowText(t, "Texture",
                        texture != Rapture::INVALID_ASSET_HANDLE ? Rapture::AssetManager::getAssetMetadata(texture).getName() : "None");
            }
            for (const PinGraphEditor::NodeValueRow &row : m_graph.getGraphEditor().getNodeValueRows(m_nodeId)) {
                std::string shown = row.integerValue != nullptr ? std::to_string(*row.integerValue) : s_formatValues(row.values, false);
                rowText(t, row.label, row.connected ? std::string("Connected") : shown);
            }
            rowText(t, "Category", m_graph.getGraphEditor().getNodeCategoryName(m_nodeId));
        });
    }

  private:
    NodeEditorPanel &m_graph;
    uint32_t m_nodeId;
    std::string m_title;
    const char *m_icon;
    std::optional<AssetPicker> m_texturePicker;
};

/**
 * @brief The section showing one parameter of the graph: its name, type, default and whether instances may override it
 */
class GraphParameterSection : public PropertySection {
  public:
    GraphParameterSection(NodeEditorPanel &graph, uint32_t parameterId) : m_graph(graph), m_parameterId(parameterId)
    {
        if (const Rapture::GraphParameter *parameter = graph.findParameter(parameterId)) {
            m_title = parameter->name;
        }
    }

    const char *title() const override { return m_title.c_str(); }
    const char *icon() const override { return Icons::SVG_TAG; }

    void buildBody(Amethyst::CollapsibleHeaderScope &ch) override
    {
        const Rapture::GraphParameter *parameter = m_graph.findParameter(m_parameterId);
        if (parameter == nullptr) {
            return;
        }
        m_type = parameter->type;
        if (m_graph.isReadOnly()) {
            buildReadOnlyBody(ch, *parameter);
            return;
        }

        fieldTable(ch, [this, parameter](Amethyst::TableScope &t) {
            m_nameInput = rowTextInput(t, "Name", parameter->name, [this](const std::string &name) {
                m_graph.renameParameter(m_parameterId, name);
                requestRefresh();
            });

            std::vector<std::string> typeNames;
            for (Rapture::PinType type : PIN_TYPES) {
                typeNames.emplace_back(PinType_name(type));
            }
            rowDropdown(t, "Type", PinType_name(parameter->type), typeNames, [this](int index) {
                m_graph.setParameterType(m_parameterId, PIN_TYPES[static_cast<size_t>(index)]);
                requestRefresh();
            });

            if (parameter->type == Rapture::PinType::TEXTURE) {
                rowAssetPicker(t, "Default", m_texturePicker, AssetPickerConfig{.types = {Rapture::ASSET_TEXTURE}, .allowsEmpty = true},
                               [this](Rapture::AssetHandle texture) { m_graph.setParameterDefault(m_parameterId, Rapture::PinValue(texture)); });
                m_texturePicker->setAsset(parameter->defaultValue.texture);
            } else {
                buildDefaultRow(t, *parameter);

                m_hasMin = parameter->min.has_value();
                m_hasMax = parameter->max.has_value();
                s_readPinValueIntoFields(parameter->min.value_or(parameter->defaultValue), m_type, m_minValues);
                s_readPinValueIntoFields(parameter->max.value_or(parameter->defaultValue), m_type, m_maxValues);
                const uint32_t components = Rapture::Graph_pinTypeComponents(m_type);
                const bool wholeNumbers = m_type == Rapture::PinType::INT;
                rowOptionalFloatFields(t, "Min", &m_hasMin, std::span<float>(m_minValues.data(), components), wholeNumbers,
                                       [this](bool) { toggleRangeBound(); }, [this]() { applyRange(); });
                rowOptionalFloatFields(t, "Max", &m_hasMax, std::span<float>(m_maxValues.data(), components), wholeNumbers,
                                       [this](bool) { toggleRangeBound(); }, [this]() { applyRange(); });
            }

            m_locked = parameter->locked;
            rowCheckbox(t, "Locked", &m_locked, [this](bool locked) { m_graph.setParameterLocked(m_parameterId, locked); });
        });
    }

    void sync() override
    {
        const Rapture::GraphParameter *parameter = m_graph.findParameter(m_parameterId);
        if (parameter != nullptr && parameter->type != m_type) {
            requestRefresh();
            return;
        }
        if (parameter != nullptr && m_nameInput != nullptr && !m_nameInput->isFocused() && m_nameInput->getText() != parameter->name) {
            m_nameInput->setText(parameter->name);
        }
        // a range can clamp the default, so the default's fields follow the parameter rather than holding what was typed
        if (parameter != nullptr && parameter->type != Rapture::PinType::TEXTURE) {
            s_readPinValueIntoFields(parameter->defaultValue, m_type, m_defaultValues);
        }
    }

  private:
    void buildDefaultRow(Amethyst::TableScope &t, const Rapture::GraphParameter &parameter)
    {
        s_readPinValueIntoFields(parameter.defaultValue, m_type, m_defaultValues);
        const auto writeDefault = [this]() { m_graph.setParameterDefault(m_parameterId, s_pinValueFromFields(m_type, m_defaultValues)); };

        const bool bounded = parameter.min.has_value() && parameter.max.has_value();
        if (m_type == Rapture::PinType::FLOAT && bounded) {
            rowSlider(t, "Default", &m_defaultValues[0], parameter.min->f, parameter.max->f, [writeDefault](float) { writeDefault(); },
                      "%.3f");
            return;
        }
        const std::span<float> values(m_defaultValues.data(), Rapture::Graph_pinTypeComponents(m_type));
        rowFloatFields(t, "Default", values, m_type == Rapture::PinType::INT, writeDefault, {},
                       PinType_fieldBounds(m_type, parameter.min, parameter.max));
    }

    void applyRange()
    {
        m_graph.setParameterRange(m_parameterId,
                                  m_hasMin ? std::optional<Rapture::PinValue>(s_pinValueFromFields(m_type, m_minValues)) : std::nullopt,
                                  m_hasMax ? std::optional<Rapture::PinValue>(s_pinValueFromFields(m_type, m_maxValues)) : std::nullopt);
    }

    // a bound coming or going changes which fields its row and the default show, so the section is built anew
    void toggleRangeBound()
    {
        applyRange();
        requestRefresh();
    }

    void buildReadOnlyBody(Amethyst::CollapsibleHeaderScope &ch, const Rapture::GraphParameter &parameter)
    {
        fieldTable(ch, [this, &parameter](Amethyst::TableScope &t) {
            rowText(t, "Name", parameter.name);
            rowText(t, "Type", PinType_name(parameter.type));
            if (parameter.type == Rapture::PinType::TEXTURE) {
                const Rapture::AssetHandle texture = parameter.defaultValue.texture;
                rowText(t, "Default",
                        texture != Rapture::INVALID_ASSET_HANDLE ? Rapture::AssetManager::getAssetMetadata(texture).getName() : "None");
            } else {
                std::array<float, 4> values = {};
                s_readPinValueIntoFields(parameter.defaultValue, parameter.type, values);
                const std::span<const float> shown(values.data(), Rapture::Graph_pinTypeComponents(parameter.type));
                rowText(t, "Default", s_formatValues(shown, parameter.type == Rapture::PinType::INT));
                rowText(t, "Min", s_formatBound(parameter.min, parameter.type));
                rowText(t, "Max", s_formatBound(parameter.max, parameter.type));
            }
            rowText(t, "Locked", parameter.locked ? "Yes" : "No");
        });
    }

  private:
    NodeEditorPanel &m_graph;
    uint32_t m_parameterId;
    std::string m_title;
    Amethyst::TextInput *m_nameInput = nullptr;
    Rapture::PinType m_type = Rapture::PinType::FLOAT;
    std::array<float, 4> m_defaultValues = {};
    std::optional<AssetPicker> m_texturePicker;
    bool m_locked = false;
    bool m_hasMin = false;
    bool m_hasMax = false;
    std::array<float, 4> m_minValues = {};
    std::array<float, 4> m_maxValues = {};
};

MaterialDetailsPanel::MaterialDetailsPanel(const WorkspaceContext &context, Rapture::AssetHandle previewMaterial, NodeEditorPanel &graph)
    : Panel("Details", context), m_previewMaterial(previewMaterial), m_graph(graph)
{
    m_icon = Icons::SVG_PROPERTIES;
}

void MaterialDetailsPanel::build(Amethyst::UIScope &scope)
{
    (void)scope;

    m_sections.emplace(*m_root, Amethyst::ScrollingFrameProperties{
                                    .classes = {"panel"},
                                    .base =
                                        {
                                            .clipsDescendants = true,
                                            .position = Amethyst::UDim2::fromOffset(0.0f, CONTENT_TOP),
                                            .size = Amethyst::UDim2(1.0f, 0.0f, 1.0f, -CONTENT_TOP),
                                        },
                                    .scroll =
                                        {
                                            .scrollAxis = Amethyst::ScrollAxis::Y,
                                            .scrollBarVisibility = Amethyst::ScrollBarVisibility::AUTO,
                                            .canvasSize = Amethyst::UDim2(glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 0.0f)),
                                        },
                                });

    m_parameterSelectedConn = m_graph.onParameterSelected().connect([this](uint32_t parameterId) {
        (void)parameterId;
        m_rebuildPending = true;
    });
    m_primaryNodeConn = m_graph.getGraphEditor().onPrimaryNodeChanged().connect([this](uint32_t nodeId) {
        m_shownNode = nodeId;
        m_rebuildPending = true;
    });
    // a section cannot be rebuilt from inside its own widget's callback, so the rebuild waits for the next update
    m_nodeEditedConn = m_graph.getGraphEditor().onNodeEdited().connect([this](uint32_t nodeId) {
        if (nodeId == m_shownNode && nodeId != 0) {
            m_rebuildPending = true;
        }
    });
    m_nodeValuesConn = m_graph.getGraphEditor().onNodeValuesChanged().connect([this](uint32_t nodeId) {
        if (nodeId == m_shownNode && m_root != nullptr) {
            m_root->markSubtreeDirty();
        }
    });

    showNode(m_graph.getGraphEditor().getPrimaryNode());
}

void MaterialDetailsPanel::onUpdate(float dt)
{
    RAPTURE_PROFILE_FUNCTION();

    (void)dt;
    if (m_sections->consumeRefreshRequest() || m_rebuildPending) {
        m_rebuildPending = false;
        showNode(m_shownNode);
    }
    m_sections->sync();
}

void MaterialDetailsPanel::showNode(uint32_t nodeId)
{
    m_shownNode = nodeId;

    const uint32_t parameterId = m_graph.getSelectedParameter();
    m_sections->refresh([this, nodeId, parameterId]() {
        // a node's rows depend on its type and wires, and a parameter's on its type, so their sections are built anew
        m_sections->ensure<GraphNodeSection>(false, m_graph, nodeId);
        m_sections->ensure<GraphNodeSection>(parameterId == 0 && nodeId != 0, m_graph, nodeId);
        m_sections->ensure<GraphParameterSection>(false, m_graph, parameterId);
        m_sections->ensure<GraphParameterSection>(parameterId != 0, m_graph, parameterId);
        m_sections->ensurePrepared<MaterialInstanceAssetEditor>(
            nodeId == 0 && parameterId == 0 && m_previewMaterial != Rapture::INVALID_ASSET_HANDLE,
            [this](MaterialInstanceAssetEditor &editor) { editor.setSubject(m_previewMaterial); });
    });
}
