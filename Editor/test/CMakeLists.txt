file(GLOB_RECURSE EDITOR_TEST_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/*_test.cpp
)

# The editor is an executable, so a test compiles the units it covers rather than linking it.
# Splitting the editor into a library plus a thin main would let this be a glob like the engine's.
set(EDITOR_TEST_UNITS
    ${CMAKE_SOURCE_DIR}/Editor/src/text/TextBuffer.cpp
    ${CMAKE_SOURCE_DIR}/Editor/src/text/LuaHighlightedText.cpp
    ${CMAKE_SOURCE_DIR}/Editor/src/text/TextSearch.cpp
    ${CMAKE_SOURCE_DIR}/Editor/src/undo/UndoHistory.cpp
    ${CMAKE_SOURCE_DIR}/Editor/src/app/EditorConfig.cpp
    ${CMAKE_SOURCE_DIR}/Editor/src/ShortcutRegistry.cpp
    ${CMAKE_SOURCE_DIR}/Editor/src/ui/EditorSettingsWindow.cpp
    ${CMAKE_SOURCE_DIR}/Editor/src/ui/ControlTooltip.cpp
    ${CMAKE_SOURCE_DIR}/Editor/src/ui/controls/IconButton.cpp
    ${CMAKE_SOURCE_DIR}/Editor/src/ui/controls/IconLabelButton.cpp
    ${CMAKE_SOURCE_DIR}/Editor/src/ui/controls/SearchField.cpp
    ${CMAKE_SOURCE_DIR}/Editor/src/ui/controls/WindowTitleBar.cpp
)

rapture_add_tests(RaptureEditorTests
    SOURCES ${EDITOR_TEST_SOURCES} ${EDITOR_TEST_UNITS}
    LIBRARIES RaptureVK amethyst tree_sitter_lua
    INCLUDES
        ${CMAKE_SOURCE_DIR}/Editor/src
        ${CMAKE_SOURCE_DIR}/Engine/vendor/Amethyst/libamethyst/src
        ${CMAKE_SOURCE_DIR}/Engine/vendor/Amethyst/libamethyst/tests
)
