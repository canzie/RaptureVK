#include "ImportPanel.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/asset_manager/ReservedAssets.h>
#include <rapture/assets/loaders/gltf/glTFLoader.h>
#include <rapture/assets/terrains/Terrain.h>
#include <rapture/core/utils/Log.h>

#include <components/checkbox.h>
#include <components/extensions/ui_drag_detector.h>
#include <components/text_input.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <string_view>

#define COL_BG         Amethyst::Color3::fromHex(0x282828)
#define COL_TITLE      Amethyst::Color3::fromHex(0x202020)
#define COL_BORDER     Amethyst::Color3::fromHex(0x3a3a3a)
#define COL_BTN        Amethyst::Color3::fromHex(0x2e2e2e)
#define COL_TEXT       Amethyst::Color4(0.92f, 0.92f, 0.92f, 1.0f)
#define COL_TEXT_MUTED Amethyst::Color4(1.0f, 1.0f, 1.0f, 0.62f)

static constexpr float PANEL_WIDTH = 380.0f;
static constexpr float PANEL_HEIGHT = 210.0f;
static constexpr float TITLE_HEIGHT = 36.0f;
static constexpr float BTN_WIDTH = 92.0f;
static constexpr float BTN_HEIGHT = 32.0f;
static constexpr float TERRAIN_ROWS_HEIGHT = 84.0f;
static constexpr float TERRAIN_ROWS_TOP = TITLE_HEIGHT + 128.0f;
static constexpr float NUMBER_FIELD_GAP = 8.0f;

static constexpr uint32_t HEIGHTMAP_TILE_QUADS = 256;
static constexpr float DEFAULT_SAMPLE_SPACING = 1.0f;
static constexpr float DEFAULT_MIN_HEIGHT = 0.0f;
static constexpr float DEFAULT_MAX_HEIGHT = 256.0f;

static constexpr std::array<std::string_view, 5> HEIGHTMAP_EXTENSIONS = {".png", ".tga", ".bmp", ".jpg", ".jpeg"};

static std::string s_lowercaseExtension(const std::filesystem::path &path)
{
    std::string extension = path.extension().string();
    for (char &c : extension) {
        c = static_cast<char>(std::tolower(c));
    }
    return extension;
}

static bool s_isHeightmapImage(const std::filesystem::path &path)
{
    std::string extension = s_lowercaseExtension(path);
    return std::find(HEIGHTMAP_EXTENSIONS.begin(), HEIGHTMAP_EXTENSIONS.end(), extension) != HEIGHTMAP_EXTENSIONS.end();
}

static float s_parseFloatOr(const Amethyst::TextInput *input, float fallback)
{
    if (input == nullptr) {
        return fallback;
    }
    std::string text = input->getText();
    float value = fallback;
    std::from_chars_result result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc() ? value : fallback;
}

static std::string s_formatNumberFieldValue(float value)
{
    std::array<char, 32> buffer{};
    std::to_chars_result result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    return std::string(buffer.data(), result.ptr);
}

ImportPanel::ImportPanel(Amethyst::Window &window, const std::filesystem::path &path, const std::filesystem::path &outputFolder)
    : m_path(path), m_outputFolder(outputFolder), m_sourceIsImage(s_isHeightmapImage(path))
{
    m_popup = window.add<Amethyst::Popup>();
    m_popupDestroyConn = m_popup->onDestroy.connect([this](Amethyst::Instance *) { m_popup = nullptr; });

    build();

    Amethyst::vec2 size(PANEL_WIDTH, PANEL_HEIGHT + (m_sourceIsImage ? TERRAIN_ROWS_HEIGHT : 0.0f));
    m_popup->openAt((window.absoluteSize - size) * 0.5f);

    m_tick = window.registerTick([this](float) {
        if (m_importRequested) {
            m_importRequested = false;
            doImport();
            m_closeRequested = true;
        }
        if (m_closeRequested) {
            close();
        }
    });
}

ImportPanel::~ImportPanel()
{
    m_tick.unregister();
    if (m_popup != nullptr && m_popup->parent != nullptr) {
        m_popup->parent->removeChild(m_popup);
    }
}

void ImportPanel::build()
{
    m_popup->name = "Import Panel";
    m_popup->closeOnClickOutside = false;
    m_popup->setBaseProperties(
        {.size = Amethyst::UDim2::fromOffset(PANEL_WIDTH, PANEL_HEIGHT + (m_sourceIsImage ? TERRAIN_ROWS_HEIGHT : 0.0f))});
    m_popup->setBaseStyleProperties(
        {.backgroundColor = COL_BG, .borderPixelSize = 1.0f, .borderColor = COL_BORDER, .cornerRadius = 6.0f});

    Amethyst::UIScope root(*m_popup);

    // Title bar is non-interactable so presses fall through to the popup's drag detector.
    root.frame(
        {
            .base = {.interactable = false, .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, TITLE_HEIGHT)},
            .style = {.backgroundColor = COL_TITLE, .cornerRadius = 6.0f},
        },
        [this](Amethyst::FrameScope &bar) {
            m_titleBar = &bar.component;
            bar.textLabel({
                .base =
                    {
                        .interactable = false,
                        .position = Amethyst::UDim2(0.0f, 14.0f, 0.0f, 0.0f),
                        .size = Amethyst::UDim2(1.0f, -28.0f, 1.0f, 0.0f),
                    },
                .style = {.backgroundTransparency = 1.0f},
                .text =
                    {
                        .fontSize = 13.0f,
                        .textColor = COL_TEXT,
                        .textXAlignment = Amethyst::TextXAlignment::LEFT,
                        .textYAlignment = Amethyst::TextYAlignment::CENTER,
                        .textTruncate = Amethyst::TextTruncate::ELLIPSIS,
                    },
                .label = "Import: " + m_path.filename().string(),
            });
        });

    const float contentX = 14.0f;

    const Amethyst::TextStylePropertiesArgs sectionText{
        .fontSize = 10.0f,
        .textColor = COL_TEXT_MUTED,
        .textXAlignment = Amethyst::TextXAlignment::LEFT,
        .textYAlignment = Amethyst::TextYAlignment::CENTER,
    };

    // Source file (read-only)
    root.textLabel({
        .base = {.interactable = false,
                 .position = Amethyst::UDim2(0.0f, contentX, 0.0f, TITLE_HEIGHT + 12.0f),
                 .size = Amethyst::UDim2(1.0f, -2.0f * contentX, 0.0f, 12.0f)},
        .style = {.backgroundTransparency = 1.0f},
        .text = sectionText,
        .label = "Source",
    });
    root.textLabel({
        .base = {.interactable = false,
                 .position = Amethyst::UDim2(0.0f, contentX, 0.0f, TITLE_HEIGHT + 26.0f),
                 .size = Amethyst::UDim2(1.0f, -2.0f * contentX, 0.0f, 16.0f)},
        .style = {.backgroundTransparency = 1.0f},
        .text = {.fontSize = 12.0f,
                 .textColor = COL_TEXT,
                 .textXAlignment = Amethyst::TextXAlignment::LEFT,
                 .textYAlignment = Amethyst::TextYAlignment::CENTER,
                 .textTruncate = Amethyst::TextTruncate::ELLIPSIS},
        .label = m_path.string(),
    });

    // Output location + name (editable)
    root.textLabel({
        .base = {.interactable = false,
                 .position = Amethyst::UDim2(0.0f, contentX, 0.0f, TITLE_HEIGHT + 52.0f),
                 .size = Amethyst::UDim2(1.0f, -2.0f * contentX, 0.0f, 12.0f)},
        .style = {.backgroundTransparency = 1.0f},
        .text = sectionText,
        .label = "Output",
    });
    root.frame(
        {
            .base = {.position = Amethyst::UDim2(0.0f, contentX, 0.0f, TITLE_HEIGHT + 66.0f),
                     .size = Amethyst::UDim2(1.0f, -2.0f * contentX, 0.0f, 26.0f)},
            .style = {.backgroundColor = COL_BTN, .borderPixelSize = 1.0f, .borderColor = COL_BORDER, .cornerRadius = 4.0f},
        },
        [this](Amethyst::FrameScope &field) {
            field.textInput(
                {
                    .base = {.position = Amethyst::UDim2(0.0f, 8.0f, 0.0f, 0.0f),
                             .size = Amethyst::UDim2(1.0f, -16.0f, 1.0f, 0.0f)},
                    .style = {.backgroundTransparency = 1.0f},
                    .textInput = {.text = {.fontSize = 12.0f,
                                           .textColor = COL_TEXT,
                                           .textYAlignment = Amethyst::TextYAlignment::CENTER}},
                    .placeholder = "name",
                },
                [this](Amethyst::TextInputScope &ti) {
                    m_outputInput = &ti.component;
                    m_outputInput->setText(m_path.stem().string());
                });
        });

    root.checkbox(
        {
            .base = {.position = Amethyst::UDim2(0.0f, contentX, 0.0f, TITLE_HEIGHT + 102.0f),
                     .size = Amethyst::UDim2::fromOffset(16.0f, 16.0f)},
            .value = &m_createSubfolder,
        },
        [](Amethyst::CheckboxScope &) {});
    root.textLabel({
        .base = {.interactable = false,
                 .position = Amethyst::UDim2(0.0f, contentX + 24.0f, 0.0f, TITLE_HEIGHT + 100.0f),
                 .size = Amethyst::UDim2(1.0f, -(2.0f * contentX + 24.0f), 0.0f, 20.0f)},
        .style = {.backgroundTransparency = 1.0f},
        .text = {.fontSize = 11.0f,
                 .textColor = COL_TEXT,
                 .textXAlignment = Amethyst::TextXAlignment::LEFT,
                 .textYAlignment = Amethyst::TextYAlignment::CENTER},
        .label = "Place in its own subfolder",
    });

    if (m_sourceIsImage) {
        buildTerrainRows(root);
    }

    const Amethyst::TextStylePropertiesArgs btnText{
        .fontSize = 12.0f,
        .textColor = COL_TEXT,
        .textXAlignment = Amethyst::TextXAlignment::CENTER,
        .textYAlignment = Amethyst::TextYAlignment::CENTER,
    };

    root.textButton(
        {
            .base =
                {
                    .anchorPoint = Amethyst::vec2(1.0f, 1.0f),
                    .position = Amethyst::UDim2(1.0f, -(12.0f + BTN_WIDTH + 8.0f), 1.0f, -12.0f),
                    .size = Amethyst::UDim2::fromOffset(BTN_WIDTH, BTN_HEIGHT),
                },
            .style = {.backgroundColor = COL_BTN, .cornerRadius = 4.0f},
            .text = {.fontSize = 12.0f,
                     .textColor = COL_TEXT_MUTED,
                     .textXAlignment = Amethyst::TextXAlignment::CENTER,
                     .textYAlignment = Amethyst::TextYAlignment::CENTER},
            .label = "Cancel",
        },
        [this](Amethyst::TextButtonScope &b) {
            b.component.track(b.component.onMouseButton1ClickCb.connect([this]() { m_closeRequested = true; }));
        });

    root.textButton(
        {
            .classes = {"primary"},
            .base =
                {
                    .anchorPoint = Amethyst::vec2(1.0f, 1.0f),
                    .position = Amethyst::UDim2(1.0f, -12.0f, 1.0f, -12.0f),
                    .size = Amethyst::UDim2::fromOffset(BTN_WIDTH, BTN_HEIGHT),
                },
            .style = {.cornerRadius = 4.0f},
            .text = btnText,
            .label = "Import",
        },
        [this](Amethyst::TextButtonScope &b) {
            b.component.track(b.component.onMouseButton1ClickCb.connect([this]() { m_importRequested = true; }));
        });

    m_popup->addExtension<Amethyst::UIDragDetector>(m_titleBar);
}

// TODO stopgap until the import panel overhaul, heightmap import gets its own options there
void ImportPanel::buildTerrainRows(Amethyst::UIScope &root)
{
    const float contentX = 14.0f;

    root.checkbox(
        {
            .base = {.position = Amethyst::UDim2(0.0f, contentX, 0.0f, TERRAIN_ROWS_TOP + 2.0f),
                     .size = Amethyst::UDim2::fromOffset(16.0f, 16.0f)},
            .value = &m_importAsTerrain,
        },
        [](Amethyst::CheckboxScope &) {});
    root.textLabel({
        .base = {.interactable = false,
                 .position = Amethyst::UDim2(0.0f, contentX + 24.0f, 0.0f, TERRAIN_ROWS_TOP),
                 .size = Amethyst::UDim2(1.0f, -(2.0f * contentX + 24.0f), 0.0f, 20.0f)},
        .style = {.backgroundTransparency = 1.0f},
        .text = {.fontSize = 11.0f,
                 .textColor = COL_TEXT,
                 .textXAlignment = Amethyst::TextXAlignment::LEFT,
                 .textYAlignment = Amethyst::TextYAlignment::CENTER},
        .label = "Import as a terrain heightmap",
    });

    struct NumberField {
        std::string_view label;
        float initial;
        Amethyst::TextInput **input;
    };
    const std::array<NumberField, 3> fields = {{
        {"Sample spacing", DEFAULT_SAMPLE_SPACING, &m_sampleSpacingInput},
        {"Lowest height", DEFAULT_MIN_HEIGHT, &m_minHeightInput},
        {"Highest height", DEFAULT_MAX_HEIGHT, &m_maxHeightInput},
    }};

    const float fieldWidth = (PANEL_WIDTH - 2.0f * contentX - 2.0f * NUMBER_FIELD_GAP) / static_cast<float>(fields.size());
    for (size_t i = 0; i < fields.size(); i++) {
        const NumberField &field = fields[i];
        const float x = contentX + static_cast<float>(i) * (fieldWidth + NUMBER_FIELD_GAP);

        root.textLabel({
            .base = {.interactable = false,
                     .position = Amethyst::UDim2(0.0f, x, 0.0f, TERRAIN_ROWS_TOP + 28.0f),
                     .size = Amethyst::UDim2::fromOffset(fieldWidth, 12.0f)},
            .style = {.backgroundTransparency = 1.0f},
            .text = {.fontSize = 10.0f,
                     .textColor = COL_TEXT_MUTED,
                     .textXAlignment = Amethyst::TextXAlignment::LEFT,
                     .textYAlignment = Amethyst::TextYAlignment::CENTER},
            .label = std::string(field.label),
        });
        root.frame(
            {
                .base = {.position = Amethyst::UDim2(0.0f, x, 0.0f, TERRAIN_ROWS_TOP + 42.0f),
                         .size = Amethyst::UDim2::fromOffset(fieldWidth, 26.0f)},
                .style = {.backgroundColor = COL_BTN, .borderPixelSize = 1.0f, .borderColor = COL_BORDER, .cornerRadius = 4.0f},
            },
            [&field](Amethyst::FrameScope &frame) {
                frame.textInput(
                    {
                        .base = {.position = Amethyst::UDim2(0.0f, 8.0f, 0.0f, 0.0f),
                                 .size = Amethyst::UDim2(1.0f, -16.0f, 1.0f, 0.0f)},
                        .style = {.backgroundTransparency = 1.0f},
                        .textInput = {.text = {.fontSize = 12.0f,
                                               .textColor = COL_TEXT,
                                               .textYAlignment = Amethyst::TextYAlignment::CENTER}},
                    },
                    [&field](Amethyst::TextInputScope &ti) {
                        *field.input = &ti.component;
                        ti.component.setText(s_formatNumberFieldValue(field.initial));
                    });
            });
    }
}

bool ImportPanel::importTerrain(const std::filesystem::path &output, const std::string &name)
{
    Rapture::TerrainHeightmap heightmap = Rapture::Terrain::loadHeightmap(m_path);
    if (heightmap.samples.empty()) {
        return false;
    }

    float sampleSpacing = s_parseFloatOr(m_sampleSpacingInput, DEFAULT_SAMPLE_SPACING);
    if (sampleSpacing <= 0.0f) {
        RP_WARN("Sample spacing has to be above zero, using {}", DEFAULT_SAMPLE_SPACING);
        sampleSpacing = DEFAULT_SAMPLE_SPACING;
    }
    float minHeight = s_parseFloatOr(m_minHeightInput, DEFAULT_MIN_HEIGHT);
    float maxHeight = s_parseFloatOr(m_maxHeightInput, DEFAULT_MAX_HEIGHT);

    std::unique_ptr<Rapture::Terrain> terrain = Rapture::Terrain::createFromHeightmap(
        heightmap, HEIGHTMAP_TILE_QUADS, sampleSpacing, minHeight, maxHeight, Rapture::RE_TERRAIN_MATERIAL_INSTANCE);
    if (terrain == nullptr) {
        return false;
    }

    Rapture::AssetImportDataRequest request;
    request.data = Rapture::TerrainImportData{std::move(terrain)};
    request.output = output;
    request.name = name;
    request.provenance = Rapture::AssetProvenance{.sourcePath = m_path};
    return static_cast<bool>(Rapture::AssetManager::importAsset(std::move(request)));
}

void ImportPanel::doImport()
{
    std::string name = m_outputInput != nullptr ? m_outputInput->getText() : std::string{};
    if (name.empty()) {
        name = m_path.stem().string();
    }

    std::string extension = s_lowercaseExtension(m_path);

    std::filesystem::path output = m_createSubfolder ? m_outputFolder / name : m_outputFolder;

    if (m_sourceIsImage && m_importAsTerrain) {
        if (!importTerrain(output, name)) {
            RP_WARN("Failed to import '{}' as a terrain", m_path.string());
            return;
        }
    } else if (extension == ".gltf" || extension == ".glb") {
        Rapture::glTF2Loader loader(m_path, output, name);
        if (!loader.load()) {
            RP_WARN("Failed to import: {}", m_path.string());
            return;
        }
    } else {
        Rapture::AssetImportFileRequest request{.source = m_path, .output = output, .name = name};
        if (!Rapture::AssetManager::importAsset(request)) {
            RP_WARN("Failed to import: {}", m_path.string());
            return;
        }
    }

    RP_INFO("Imported '{}'", name);
}

void ImportPanel::close()
{
    m_tick.unregister();
    if (m_popup != nullptr && m_popup->parent != nullptr) {
        m_popup->parent->removeChild(m_popup);
    }
    if (onClose) {
        onClose();
    }
}
