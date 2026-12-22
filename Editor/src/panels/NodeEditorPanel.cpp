#include "NodeEditorPanel.h"

#include "Icons.h"
#include "ShortcutRegistry.h"
#include "ui/AssetVisuals.h"

#include <rapture/assets/asset_manager/Asset.h>
#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/materials/AMaterial.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/MaterialInstance.h>
#include <rapture/assets/materials/graph/MaterialGraphCompiler.h>
#include <rapture/assets/materials/graph/MaterialNodeRegistry.h>
#include <rapture/assets/materials/graph/NoiseNodeTexture.h>
#include <rapture/assets/materials/graph/SurfaceGraphManager.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/core/utils/rp_assert.h>
#include <rapture/gpu/textures/Texture.h>

#include <components/extensions/ui_list_layout.h>
#include <components/image_label.h>
#include <components/text_label.h>
#include <components/ui_scope.h>

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

static constexpr float NODE_PREVIEW_INSET = 10.0f;
static constexpr float CRUMB_PADDING = 8.0f;
static constexpr float CRUMB_ICON_SIZE = 14.0f;
static constexpr float CRUMB_SEPARATOR_SIZE = 9.0f;
static constexpr std::string_view SURFACE_CRUMB = "Surface";
static constexpr std::string_view NEW_PARAMETER_NAME = "parameter";

NodeEditorPanel::NodeEditorPanel(const WorkspaceContext &context, Rapture::AssetHandle baseMaterial)
    : Panel("Surface Graph", context), m_baseMaterialHandle(baseMaterial)
{
    m_icon = Icons::SVG_MATERIAL;
    Rapture::GraphDomainRegistry::registerBuiltins();
}

NodeEditorPanel::~NodeEditorPanel()
{
    releaseAllNodeTextures();
}

void NodeEditorPanel::onRootDestroyed()
{
    m_graphEditor.reset();
    releaseAllNodeTextures();
}

void NodeEditorPanel::build(Amethyst::UIScope &scope)
{
    (void)scope;

    m_baseMaterial = Rapture::AssetManager::getAsset<Rapture::AMaterial>(m_baseMaterialHandle);
    if (m_baseMaterial) {
        m_readOnly = Rapture::AssetManager::getAssetMetadata(m_baseMaterialHandle).readOnly;
    } else {
        RP_ERROR("Asset {} holds no base material", static_cast<uint64_t>(m_baseMaterialHandle));
    }

    m_graphEditor = std::make_unique<PinGraphEditor>(*m_root, PinGraphEditorConfig{
                                                                  .nodeSet = Rapture::MaterialNodeRegistry::getNodeSet(),
                                                                  .categoryVisuals = MaterialNodeCategory_getVisuals(),
                                                                  .readOnly = m_readOnly,
                                                              });
    m_graphEditor->onBuildNodeContent = [this](uint32_t nodeId) { addTexturePreview(nodeId); };
    m_graphEditor->onNodeValuesSet = [this](uint32_t nodeId) { refreshNodeTexture(nodeId); };
    m_graphEditor->onNodeRemoved = [this](uint32_t nodeId) { releaseNodeTexture(nodeId); };
    m_primaryNodeConn = m_graphEditor->onPrimaryNodeChanged().connect([this](uint32_t nodeId) {
        // a parameter node has nothing of its own to show, so selecting one selects the parameter it reads
        setSelectedParameter(m_graphEditor->getNodeParameter(nodeId));
    });
    setupBreadcrumb();

    m_context.editor->shortcuts->registerShortcut(EDITOR_COMMAND_DELETE_SELECTION, {Rapture::KEY_DELETE}, m_root,
                                                  [this]() { m_graphEditor->deleteSelection(); });

    if (m_baseMaterial) {
        loadBaseMaterial();
    }
}

void NodeEditorPanel::setupBreadcrumb()
{
    Amethyst::Frame *breadcrumb = &m_graphEditor->getCanvas().addToolbar(GraphToolbarCorner::TOP_LEFT, CRUMB_PADDING);
    auto *crumbs = breadcrumb->addExtension<Amethyst::UIListLayout>();
    crumbs->fillDirection = Amethyst::FillDirection::FILL_HORIZONTAL;
    crumbs->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_CENTER_V;
    crumbs->innerPadding = Amethyst::UDim::fromOffset(CRUMB_PADDING);

    const std::string materialName = Rapture::AssetManager::getAssetMetadata(m_baseMaterialHandle).getName();
    Amethyst::UIScope crumbScope(*breadcrumb);
    crumbScope.imageLabel({
        .classes = {"graph-crumb-icon"},
        .base = {.layoutOrder = 0, .size = Amethyst::UDim2::fromOffset(CRUMB_ICON_SIZE, CRUMB_ICON_SIZE)},
        .image = {.imageColor = Amethyst::Color4(Asset_colorForType(Rapture::ASSET_MATERIAL), 1.0f)},
        .svg = Icons::SVG_BASE_MATERIAL,
    });
    crumbScope.textLabel({
        .classes = {"graph-crumb"},
        .base = {.automaticSize = Amethyst::AutomaticSize::X, .layoutOrder = 1, .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
        .label = materialName,
    });
    crumbScope.imageLabel({
        .classes = {"graph-crumb-separator"},
        .base = {.layoutOrder = 2, .size = Amethyst::UDim2::fromOffset(CRUMB_SEPARATOR_SIZE, CRUMB_SEPARATOR_SIZE)},
        .svg = Icons::SVG_CARET_RIGHT,
    });
    crumbScope.textLabel({
        .classes = {"graph-crumb-current"},
        .base = {.automaticSize = Amethyst::AutomaticSize::X, .layoutOrder = 3, .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
        .label = std::string(SURFACE_CRUMB),
    });
    for (const auto &child : breadcrumb->getChildren()) {
        if (auto *object = child->asUiObject()) {
            object->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
        }
    }
}

void NodeEditorPanel::loadBaseMaterial()
{
    const Rapture::MaterialGraph &graph = m_baseMaterial->getGraph();
    m_parameters = graph.parameters;
    m_nextParameterId = 1;
    for (const Rapture::GraphParameter &parameter : m_parameters) {
        m_nextParameterId = std::max(m_nextParameterId, parameter.id + 1);
    }

    const std::optional<GraphCanvasLayout> layout =
        GraphCanvasLayout::deserialize(Rapture::AssetManager::readToolData(m_baseMaterialHandle));
    m_graphEditor->loadGraph(graph, layout.value_or(GraphCanvasLayout{}));
    if (layout.has_value()) {
        m_graphEditor->getCanvas().setView(*layout);
    } else {
        m_graphEditor->getCanvas().frameAllBoxesWhenLaidOut();
    }
}

void NodeEditorPanel::onUpdate(float dt)
{
    RAPTURE_PROFILE_FUNCTION();

    (void)dt;
    if (m_graphEditor != nullptr) {
        m_graphEditor->getCanvas().onUpdate();
    }
}

PinGraphEditor &NodeEditorPanel::getGraphEditor() const
{
    RP_ASSERT(m_graphEditor != nullptr, "the panel has no graph editor before it is attached and after it is closed");
    return *m_graphEditor;
}

void NodeEditorPanel::addTexturePreview(uint32_t nodeId)
{
    const Rapture::NodeTypeId type = m_graphEditor->getNodeType(nodeId);
    const bool noise = Rapture::NoiseNodeTexture::isNoiseNode(type);
    if (!noise && type != Rapture::MNT_IMAGE && type != Rapture::MNT_TEXTURE_SAMPLE) {
        return;
    }

    NodeTexture &nodeTexture = m_nodeTextures[nodeId];
    if (noise && nodeTexture.noise == nullptr) {
        nodeTexture.noise = std::make_unique<Rapture::NoiseNodeTexture>(type);
    }

    const float side = PinGraphEditor::NODE_WIDTH - 2.0f * NODE_PREVIEW_INSET;
    Amethyst::UIScope(*m_graphEditor->addNodeRow(nodeId, side))
        .imageLabel(
            {
                .classes = {"graph-node-preview"},
                .base =
                    {
                        .anchorPoint = Amethyst::vec2(0.5f, 0.0f),
                        .position = Amethyst::UDim2::fromScale(0.5f, 0.0f),
                        .size = Amethyst::UDim2::fromOffset(side, side),
                    },
            },
            [&nodeTexture](Amethyst::ImageLabelScope &image) { nodeTexture.preview = &image.component; });
    nodeTexture.preview->ignore(Amethyst::INTERACTION_CATEGORY_ALL);
}

void NodeEditorPanel::refreshNodeTexture(uint32_t nodeId)
{
    auto it = m_nodeTextures.find(nodeId);
    if (it == m_nodeTextures.end()) {
        return;
    }
    if (it->second.noise != nullptr) {
        const std::span<const Rapture::PinValue> settings = m_graphEditor->getSettingValues(nodeId);
        const std::vector<std::optional<Rapture::PinValue>> settingValues(settings.begin(), settings.end());
        if (it->second.noise->generate(settingValues)) {
            showNodeTexture(nodeId, it->second.noise->getTexture());
        }
        return;
    }

    const Rapture::AssetHandle picked = findPickedTexture(nodeId).texture;
    if (picked != Rapture::INVALID_ASSET_HANDLE && picked != getNodeTexture(nodeId)) {
        showNodeTexture(nodeId, Rapture::AssetManager::getAsset<Rapture::ATexture>(picked));
    }
}

Rapture::PinValue &NodeEditorPanel::findPickedTexture(uint32_t nodeId) const
{
    if (m_graphEditor->getNodeType(nodeId) == Rapture::MNT_TEXTURE_SAMPLE) {
        return *m_graphEditor->findInputValue(nodeId, 0);
    }
    return m_graphEditor->getSettingValues(nodeId)[0];
}

void NodeEditorPanel::showNodeTexture(uint32_t nodeId, Rapture::Ref<Rapture::ATexture> texture)
{
    NodeTexture &nodeTexture = m_nodeTextures.at(nodeId);
    Rapture::Texture *gpuTexture = texture.operator->();
    // a noise node draws new settings into the texture it already has, so its image is kept
    if (gpuTexture != nodeTexture.texture.operator->()) {
        m_context.editor->textures->unregisterTexture(nodeTexture.previewImage);
        nodeTexture.previewImage = m_context.editor->textures->registerTexture(gpuTexture);
    }
    nodeTexture.texture = std::move(texture);
    nodeTexture.preview->setImage(nodeTexture.previewImage);
}

void NodeEditorPanel::releaseNodeTexture(uint32_t nodeId)
{
    auto it = m_nodeTextures.find(nodeId);
    if (it == m_nodeTextures.end()) {
        return;
    }
    m_context.editor->textures->unregisterTexture(it->second.previewImage);
    m_nodeTextures.erase(it);
}

void NodeEditorPanel::releaseAllNodeTextures()
{
    while (!m_nodeTextures.empty()) {
        releaseNodeTexture(m_nodeTextures.begin()->first);
    }
}

bool NodeEditorPanel::samplesTextureAsset(uint32_t nodeId) const
{
    auto it = m_nodeTextures.find(nodeId);
    return it != m_nodeTextures.end() && it->second.noise == nullptr;
}

Rapture::AssetHandle NodeEditorPanel::getNodeTexture(uint32_t nodeId) const
{
    auto it = m_nodeTextures.find(nodeId);
    if (it == m_nodeTextures.end() || !it->second.texture) {
        return Rapture::INVALID_ASSET_HANDLE;
    }
    return it->second.texture.get()->handle();
}

void NodeEditorPanel::setNodeTexture(uint32_t nodeId, Rapture::AssetHandle handle)
{
    if (m_readOnly || !samplesTextureAsset(nodeId)) {
        return;
    }
    Rapture::Ref<Rapture::ATexture> texture = Rapture::AssetManager::getAsset<Rapture::ATexture>(handle);
    if (!texture) {
        return;
    }
    findPickedTexture(nodeId) = Rapture::PinValue(handle);
    showNodeTexture(nodeId, std::move(texture));
    m_graphEditor->onNodeEdited().fire(nodeId);
}

Rapture::MaterialGraph NodeEditorPanel::buildGraph() const
{
    Rapture::MaterialGraph graph{m_graphEditor->buildGraph()};
    graph.name = m_baseMaterial->getGraph().name;
    graph.domain = m_baseMaterial->getGraph().domain;
    graph.parameters = m_parameters;
    for (const Rapture::GraphNode &node : graph.nodes) {
        if (node.type == Rapture::MNT_SURFACE_OUTPUT) {
            graph.outputNodeId = node.id;
            break;
        }
    }
    return graph;
}

void NodeEditorPanel::storeGraph()
{
    if (m_readOnly || !m_baseMaterial || m_graphEditor == nullptr) {
        RP_WARN("No editable base material is open to hold the graph");
        return;
    }
    m_baseMaterial->setGraph(buildGraph());
}

void NodeEditorPanel::compileGraph()
{
    if (m_readOnly || !m_baseMaterial || m_graphEditor == nullptr) {
        RP_WARN("No editable base material is open to compile into");
        m_onCompiled.fire(false);
        return;
    }

    storeGraph();
    const bool compiled = m_baseMaterial->compileGraph();
    if (!compiled) {
        RP_ERROR("Graph compile failed");
    }
    m_onCompiled.fire(compiled);
}

GraphCanvasLayout NodeEditorPanel::getCanvasLayout() const
{
    return m_graphEditor != nullptr ? m_graphEditor->getCanvas().getLayout() : GraphCanvasLayout{};
}

const Rapture::GraphParameter *NodeEditorPanel::findParameter(uint32_t parameterId) const
{
    auto it = std::find_if(m_parameters.begin(), m_parameters.end(),
                           [parameterId](const Rapture::GraphParameter &parameter) { return parameter.id == parameterId; });
    return it != m_parameters.end() ? &*it : nullptr;
}

Rapture::GraphParameter *NodeEditorPanel::findEditableParameter(uint32_t parameterId)
{
    if (m_readOnly || m_graphEditor == nullptr) {
        return nullptr;
    }
    auto it = std::find_if(m_parameters.begin(), m_parameters.end(),
                           [parameterId](const Rapture::GraphParameter &parameter) { return parameter.id == parameterId; });
    return it != m_parameters.end() ? &*it : nullptr;
}

static bool s_isParameterNameTaken(const std::vector<Rapture::GraphParameter> &parameters, std::string_view name)
{
    return std::any_of(parameters.begin(), parameters.end(), [name](const Rapture::GraphParameter &parameter) { return parameter.name == name; });
}

uint32_t NodeEditorPanel::addParameter(Rapture::PinType type)
{
    if (m_readOnly) {
        return 0;
    }

    std::string name(NEW_PARAMETER_NAME);
    for (uint32_t suffix = 1; s_isParameterNameTaken(m_parameters, name); ++suffix) {
        name = std::string(NEW_PARAMETER_NAME) + "_" + std::to_string(suffix);
    }

    const uint32_t parameterId = m_nextParameterId++;
    m_parameters.push_back({.id = parameterId, .name = std::move(name), .type = type});
    m_onParametersChanged.fire();
    selectParameter(parameterId);
    return parameterId;
}

void NodeEditorPanel::renameParameter(uint32_t parameterId, std::string_view name)
{
    Rapture::GraphParameter *parameter = findEditableParameter(parameterId);
    if (parameter == nullptr || parameter->name == name) {
        return;
    }
    if (name.empty() || s_isParameterNameTaken(m_parameters, name)) {
        RP_WARN("A parameter needs a name no other parameter of the graph uses, '{}' keeps its name", parameter->name);
        m_onParametersChanged.fire();
        return;
    }

    parameter->name = std::string(name);
    for (uint32_t nodeId : m_graphEditor->findNodesReadingParameter(parameterId)) {
        m_graphEditor->setNodeTitle(nodeId, parameter->name);
    }
    m_onParametersChanged.fire();
}

void NodeEditorPanel::setParameterType(uint32_t parameterId, Rapture::PinType type)
{
    Rapture::GraphParameter *parameter = findEditableParameter(parameterId);
    if (parameter == nullptr || parameter->type == type) {
        return;
    }

    parameter->type = type;
    parameter->defaultValue = {};
    parameter->min = std::nullopt;
    parameter->max = std::nullopt;

    for (uint32_t nodeId : m_graphEditor->findNodesReadingParameter(parameterId)) {
        m_graphEditor->changeNodeType(nodeId, Rapture::MaterialNode_parameterType(type));
    }
    m_onParametersChanged.fire();
}

void NodeEditorPanel::setParameterDefault(uint32_t parameterId, const Rapture::PinValue &value)
{
    Rapture::GraphParameter *parameter = findEditableParameter(parameterId);
    if (parameter == nullptr) {
        return;
    }
    parameter->defaultValue = Rapture::Graph_clampPinValue(value, parameter->type, parameter->min, parameter->max);
    m_onParametersChanged.fire();
}

void NodeEditorPanel::setParameterRange(uint32_t parameterId, std::optional<Rapture::PinValue> min, std::optional<Rapture::PinValue> max)
{
    Rapture::GraphParameter *parameter = findEditableParameter(parameterId);
    if (parameter == nullptr) {
        return;
    }
    // a minimum the maximum would clamp lies above it in at least one component
    if (min.has_value() && max.has_value() &&
        !Rapture::Graph_pinValuesEqual(Rapture::Graph_clampPinValue(*min, parameter->type, std::nullopt, max), *min, parameter->type)) {
        RP_WARN("'{}' needs a minimum no higher than its maximum, its range is left as it was", parameter->name);
        m_onParametersChanged.fire();
        return;
    }

    parameter->min = min;
    parameter->max = max;
    parameter->defaultValue = Rapture::Graph_clampPinValue(parameter->defaultValue, parameter->type, min, max);
    m_onParametersChanged.fire();
}

void NodeEditorPanel::setParameterLocked(uint32_t parameterId, bool locked)
{
    Rapture::GraphParameter *parameter = findEditableParameter(parameterId);
    if (parameter == nullptr || parameter->locked == locked) {
        return;
    }
    parameter->locked = locked;
    m_onParametersChanged.fire();
}

void NodeEditorPanel::removeParameter(uint32_t parameterId)
{
    if (findEditableParameter(parameterId) == nullptr) {
        return;
    }

    for (uint32_t nodeId : m_graphEditor->findNodesReadingParameter(parameterId)) {
        m_graphEditor->deleteNode(nodeId);
    }

    std::erase_if(m_parameters, [parameterId](const Rapture::GraphParameter &parameter) { return parameter.id == parameterId; });
    if (m_selectedParameterId == parameterId) {
        setSelectedParameter(0);
    }
    m_onParametersChanged.fire();
    m_graphEditor->onNodeEdited().fire(0);
}

void NodeEditorPanel::dropParameterNode(uint32_t parameterId, Amethyst::vec2 screenPoint)
{
    const Rapture::GraphParameter *parameter = findEditableParameter(parameterId);
    if (parameter == nullptr || !m_graphEditor->getCanvas().containsScreenPoint(screenPoint)) {
        return;
    }

    GraphCanvas &canvas = m_graphEditor->getCanvas();
    const uint32_t nodeId =
        m_graphEditor->addNode(Rapture::MaterialNode_parameterType(parameter->type), canvas.toCanvasPoint(screenPoint));
    if (nodeId == Rapture::INVALID_GRAPH_NODE_ID) {
        return;
    }
    m_graphEditor->setNodeParameter(nodeId, parameterId, parameter->name);
    canvas.selectBox(nodeId, false);
    m_graphEditor->onNodeEdited().fire(nodeId);
}

void NodeEditorPanel::selectParameter(uint32_t parameterId)
{
    if (m_graphEditor != nullptr) {
        m_graphEditor->getCanvas().clearSelection();
    }
    setSelectedParameter(parameterId);
}

void NodeEditorPanel::setSelectedParameter(uint32_t parameterId)
{
    if (m_selectedParameterId == parameterId) {
        return;
    }
    m_selectedParameterId = parameterId;
    m_onParameterSelected.fire(parameterId);
}
