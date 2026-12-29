#include "TextEditorPanel.h"

#include "Icons.h"
#include "app/EditorConfig.h"
#include "text/TextSearch.h"
#include "ui/code/FindBar.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/core/events/AssetEvents.h>
#include <rapture/core/utils/Log.h>
#include <rapture/core/utils/TracyProfiler.h>
#include <rapture/input/InputCodes.h>

#include <components/extensions/ui_list_layout.h>
#include <components/ui_scope.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <utility>

static constexpr float STATUS_LINE_HEIGHT = 24.0f;
static constexpr float STATUS_BORDER_HEIGHT = 2.0f;
static constexpr float STATUS_PADDING = 12.0f;
static constexpr float STATUS_GAP = 18.0f;
static constexpr float ERROR_DOT_SIZE = 7.0f;
static constexpr float ERROR_DOT_GAP = 6.0f;

static constexpr float FIND_BAR_RIGHT = 12.0f;
static constexpr float FIND_BAR_TOP = 8.0f;
static constexpr int32_t FIND_BAR_Z_INDEX = 1;

static constexpr std::string_view STATUS_LINE_CLASS = "code-status-line";
static constexpr std::string_view STATUS_BORDER_CLASS = "code-status-border";
static constexpr std::string_view STATUS_TEXT_CLASS = "code-status-text";
static constexpr std::string_view ERROR_DOT_CLASS = "code-view-error-dot";

static bool s_readFile(const std::filesystem::path &path, std::string &out)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

static bool s_writeFile(const std::filesystem::path &path, std::string_view text)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        return false;
    }
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    return file.good();
}

static Amethyst::TextLabel *s_addStatusText(Amethyst::UIScope &row, uint32_t layoutOrder, std::string text = {})
{
    Amethyst::TextLabel *added = nullptr;
    row.textLabel(
        {
            .classes = {std::string(STATUS_TEXT_CLASS)},
            .base = {.automaticSize = Amethyst::AutomaticSize::X, .layoutOrder = layoutOrder, .size = Amethyst::UDim2::fromScale(0.0f, 1.0f)},
            .label = std::move(text),
        },
        [&added](Amethyst::TextLabelScope &label) { added = &label.component; });
    return added;
}

static void s_layOutInRow(Amethyst::Frame &frame, float gap)
{
    auto *layout = frame.addExtension<Amethyst::UIListLayout>();
    layout->fillDirection = Amethyst::FillDirection::FILL_HORIZONTAL;
    layout->verticalAlignment = Amethyst::VerticalAlignment::ALIGN_CENTER_V;
    layout->innerPadding = Amethyst::UDim::fromOffset(gap);
}

TextEditorPanel::TextEditorPanel(const WorkspaceContext &context, std::string title) : Panel(std::move(title), context)
{
    m_icon = Icons::SVG_SCRIPT;
    m_assetRenamedListener = Rapture::AssetEvents::onAssetRenamed().addListener([this](Rapture::AssetHandle asset) {
        if (asset == m_script) {
            rename(getPath().filename().string());
        }
    });
}

TextEditorPanel::~TextEditorPanel()
{
    // The view outlives this panel when the tab tree is torn down after it, and the text it
    // reads from is a member here.
    if (m_root != nullptr && m_view != nullptr) {
        m_view->getTextArea().setSource(nullptr);
    }
}

void TextEditorPanel::build(Amethyst::UIScope &scope)
{
    m_view = m_root->add<CodeView>(m_code);
    m_view->setBaseProperties({.size = Amethyst::UDim2(1.0f, 0.0f, 1.0f, -STATUS_LINE_HEIGHT)});
    m_view->getTextArea().interceptKey = [this](const Amethyst::KeyEvent &event) { return onEditorKey(event); };

    m_findBar = m_root->add<FindBar>();
    m_findBar->setBaseProperties({
        .anchorPoint = Amethyst::vec2(1.0f, 0.0f),
        .position = Amethyst::UDim2(1.0f, -FIND_BAR_RIGHT, 0.0f, FIND_BAR_TOP),
        .visible = false,
        .zIndex = FIND_BAR_Z_INDEX,
    });
    m_findBar->onSearchedTextChanged = [this]() {
        findMatches();
        showMatchFromCursor();
    };
    m_findBar->onNextRequested = [this]() { stepToMatch(1); };
    m_findBar->onPreviousRequested = [this]() { stepToMatch(-1); };
    m_findBar->onCloseRequested = [this]() { closeFindBar(); };

    buildStatusLine(scope);
    refreshIndentation();

    m_context.editor->shortcuts->registerShortcut(EDITOR_COMMAND_SAVE, {Rapture::KEY_S, SHORTCUT_MOD_CONTROL}, m_root,
                                                  [this] { save(); });
    m_context.editor->shortcuts->registerShortcut(EDITOR_COMMAND_FIND, {Rapture::KEY_F, SHORTCUT_MOD_CONTROL}, m_root,
                                                  [this] { openFindBar(); });
}

void TextEditorPanel::onRootDestroyed()
{
    m_view = nullptr;
}

void TextEditorPanel::buildStatusLine(Amethyst::UIScope &scope)
{
    scope.frame(
        {
            .classes = {std::string(STATUS_LINE_CLASS)},
            .base = {.anchorPoint = Amethyst::vec2(0.0f, 1.0f),
                     .position = Amethyst::UDim2::fromScale(0.0f, 1.0f),
                     .size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, STATUS_LINE_HEIGHT)},
        },
        [this](Amethyst::FrameScope &line) {
            line.frame({.classes = {std::string(STATUS_BORDER_CLASS)}, .base = {.size = Amethyst::UDim2(1.0f, 0.0f, 0.0f, STATUS_BORDER_HEIGHT)}});

            line.frame(
                {
                    .base = {.automaticSize = Amethyst::AutomaticSize::X,
                             .position = Amethyst::UDim2::fromOffset(STATUS_PADDING, STATUS_BORDER_HEIGHT),
                             .size = Amethyst::UDim2(0.0f, 0.0f, 1.0f, -STATUS_BORDER_HEIGHT)},
                    .style = {.backgroundTransparency = 1.0f},
                },
                [this](Amethyst::FrameScope &left) {
                    s_layOutInRow(left.component, ERROR_DOT_GAP);
                    left.frame(
                        {
                            .classes = {std::string(ERROR_DOT_CLASS)},
                            .base = {.layoutOrder = 0, .size = Amethyst::UDim2::fromOffset(ERROR_DOT_SIZE, ERROR_DOT_SIZE)},
                        },
                        [this](Amethyst::FrameScope &dot) { m_errorDot = &dot.component; });
                    m_errorLabel = s_addStatusText(left, 1);
                    m_unsavedLabel = s_addStatusText(left, 2, "Unsaved changes");
                    m_unsavedLabel->setBaseProperties({.margin = Amethyst::UDim4{.left = Amethyst::UDim::fromOffset(STATUS_GAP)}});
                });

            line.frame(
                {
                    .base = {.anchorPoint = Amethyst::vec2(1.0f, 0.0f),
                             .automaticSize = Amethyst::AutomaticSize::X,
                             .position = Amethyst::UDim2(1.0f, -STATUS_PADDING, 0.0f, STATUS_BORDER_HEIGHT),
                             .size = Amethyst::UDim2(0.0f, 0.0f, 1.0f, -STATUS_BORDER_HEIGHT)},
                    .style = {.backgroundTransparency = 1.0f},
                },
                [this](Amethyst::FrameScope &right) {
                    s_layOutInRow(right.component, STATUS_GAP);
                    m_cursorLabel = s_addStatusText(right, 0);
                    m_indentationLabel = s_addStatusText(right, 1);
                    m_lineEndingLabel = s_addStatusText(right, 2);
                    s_addStatusText(right, 3, "Lua");
                });
        });
}

bool TextEditorPanel::openScript(Rapture::AssetHandle handle)
{
    const std::filesystem::path source = Rapture::AssetManager::getAssetMetadata(handle).getSourcePath();
    if (source.empty()) {
        RP_ERROR("script {} names no Lua file", handle);
        return false;
    }

    std::string contents;
    if (!s_readFile(source, contents)) {
        RP_ERROR("Could not read {}", source.string());
        return false;
    }

    m_script = handle;
    m_buffer.load(contents);
    m_code.reparse();
    m_savedRevision = m_buffer.revision();

    Amethyst::TextArea &text = m_view->getTextArea();
    text.setCursorPosition({0, 0});
    text.scrollToLine(0);
    refreshAfterEdit();
    return true;
}

void TextEditorPanel::showLine(uint32_t line)
{
    if (m_view != nullptr && line > 0) {
        m_view->showPosition({line - 1, 0});
    }
}

std::filesystem::path TextEditorPanel::getPath() const
{
    return m_script != Rapture::INVALID_ASSET_HANDLE ? Rapture::AssetManager::getAssetMetadata(m_script).getSourcePath()
                                                     : std::filesystem::path();
}

bool TextEditorPanel::save()
{
    const std::filesystem::path path = getPath();
    if (path.empty()) {
        RP_WARN("Nothing to save, no script is open");
        return false;
    }

    const std::string text = m_buffer.text();
    if (!s_writeFile(path, text)) {
        RP_ERROR("Could not write {}", path.string());
        return false;
    }

    m_savedRevision = m_buffer.revision();
    if (onSaved != nullptr) {
        onSaved(text);
    }
    return true;
}

void TextEditorPanel::setErrorLines(std::vector<uint64_t> lines)
{
    m_errorCount = lines.size();
    if (m_view != nullptr) {
        m_view->setErrorLines(std::move(lines));
    }
}

void TextEditorPanel::onUpdate(float dt)
{
    RAPTURE_PROFILE_FUNCTION();

    (void)dt;
    if (m_view == nullptr || !isShown()) {
        return;
    }

    if (m_buffer.revision() != m_refreshedRevision) {
        refreshAfterEdit();
    }
    m_view->updateMarks();
    refreshStatusLine();
}

void TextEditorPanel::refreshAfterEdit()
{
    m_refreshedRevision = m_buffer.revision();
    if (m_isFindBarOpen) {
        findMatches();
    }
}

void TextEditorPanel::refreshStatusLine()
{
    m_errorDot->setBaseProperties({.visible = m_errorCount > 0});
    m_errorLabel->setBaseProperties({.visible = m_errorCount > 0});
    m_errorLabel->setText(std::to_string(m_errorCount) + (m_errorCount == 1 ? " error" : " errors"));
    m_unsavedLabel->setBaseProperties({.visible = isModified()});

    const Amethyst::TextPosition cursor = m_view->getTextArea().getCursorPosition();
    m_cursorLabel->setText("Ln " + std::to_string(cursor.line + 1) + ", Col " + std::to_string(cursor.column + 1));
    m_lineEndingLabel->setText(m_buffer.lineEnding() == LineEnding::CRLF ? "CRLF" : "LF");
}

bool TextEditorPanel::onEditorKey(const Amethyst::KeyEvent &event)
{
    if (event.key == Amethyst::KEY_ESCAPE && m_isFindBarOpen) {
        closeFindBar();
        return true;
    }
    if (event.key == Amethyst::KEY_TAB) {
        insertIndent();
        return true;
    }
    return false;
}

uint32_t TextEditorPanel::getIndentWidth() const
{
    return static_cast<uint32_t>(std::max<int64_t>(1, config().getInt(EDITOR_CONFIG_INDENT_WIDTH)));
}

void TextEditorPanel::refreshIndentation()
{
    m_view->setIndentWidth(getIndentWidth());
    m_indentationLabel->setText(config().getBool(EDITOR_CONFIG_INDENT_WITH_TABS) ? "Tabs" : "Spaces: " + std::to_string(getIndentWidth()));
}

void TextEditorPanel::onConfigChanged()
{
    if (m_view != nullptr) {
        refreshIndentation();
    }
}

void TextEditorPanel::insertIndent()
{
    Amethyst::TextArea &text = m_view->getTextArea();
    const Amethyst::TextRange selection = text.getSelection();
    const uint32_t width = getIndentWidth();
    const std::string spaces(width - selection.start.column % width, ' ');
    text.replaceText(selection, config().getBool(EDITOR_CONFIG_INDENT_WITH_TABS) ? "\t" : spaces);
}

void TextEditorPanel::openFindBar()
{
    m_isFindBarOpen = true;
    m_findBar->setBaseProperties({.visible = true});
    m_findBar->focusField();
    findMatches();
}

void TextEditorPanel::closeFindBar()
{
    m_isFindBarOpen = false;
    m_findBar->setBaseProperties({.visible = false});
    m_matches.clear();
    m_view->setMatches({}, 0);
    m_view->getTextArea().focus();
}

void TextEditorPanel::findMatches()
{
    m_matches = TextSearch::findAll(m_code, m_findBar->getSearchedText());
    m_currentMatch = m_matches.empty() ? 0 : std::min(m_currentMatch, m_matches.size() - 1);
    m_view->setMatches(m_matches, m_currentMatch);
    m_findBar->showMatchCount(m_currentMatch, m_matches.size());
}

void TextEditorPanel::showMatchFromCursor()
{
    const Amethyst::TextPosition cursor = m_view->getTextArea().getCursorPosition();
    const auto match = std::ranges::lower_bound(m_matches, cursor, {}, &Amethyst::TextRange::start);
    m_currentMatch = match != m_matches.end() ? static_cast<size_t>(match - m_matches.begin()) : 0;
    stepToMatch(0);
}

void TextEditorPanel::stepToMatch(int64_t count)
{
    const auto matchCount = static_cast<int64_t>(m_matches.size());
    if (matchCount > 0) {
        m_currentMatch = static_cast<size_t>((static_cast<int64_t>(m_currentMatch) + count + matchCount) % matchCount);
        m_view->showPosition(m_matches[m_currentMatch].start);
    }
    m_view->setMatches(m_matches, m_currentMatch);
    m_findBar->showMatchCount(m_currentMatch, m_matches.size());
}
