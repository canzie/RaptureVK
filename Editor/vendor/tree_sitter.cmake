include(FetchContent)

set(FETCHCONTENT_BASE_DIR ${CMAKE_CURRENT_LIST_DIR}/_deps)

# SOURCE_SUBDIR names a folder without a CMakeLists, so both are only downloaded. The grammar's own
# build needs the tree-sitter command line tool.
FetchContent_Declare(
    tree_sitter
    GIT_REPOSITORY https://github.com/tree-sitter/tree-sitter.git
    GIT_TAG v0.27.3
    GIT_SHALLOW TRUE
    GIT_PROGRESS TRUE
    SOURCE_SUBDIR lib
)
FetchContent_Declare(
    tree_sitter_lua
    GIT_REPOSITORY https://github.com/tree-sitter-grammars/tree-sitter-lua.git
    GIT_TAG v0.5.0
    GIT_SHALLOW TRUE
    GIT_PROGRESS TRUE
    SOURCE_SUBDIR src
)
FetchContent_MakeAvailable(tree_sitter tree_sitter_lua)

add_library(tree_sitter STATIC ${tree_sitter_SOURCE_DIR}/lib/src/lib.c)
target_include_directories(tree_sitter SYSTEM PUBLIC ${tree_sitter_SOURCE_DIR}/lib/include)
target_include_directories(tree_sitter PRIVATE ${tree_sitter_SOURCE_DIR}/lib/src)
target_compile_definitions(tree_sitter PRIVATE _POSIX_C_SOURCE=200112L _DEFAULT_SOURCE)

add_library(tree_sitter_lua STATIC
    ${tree_sitter_lua_SOURCE_DIR}/src/parser.c
    ${tree_sitter_lua_SOURCE_DIR}/src/scanner.c
)
target_include_directories(tree_sitter_lua SYSTEM PUBLIC ${tree_sitter_lua_SOURCE_DIR}/bindings/c)
target_include_directories(tree_sitter_lua PRIVATE ${tree_sitter_lua_SOURCE_DIR}/src)
target_link_libraries(tree_sitter_lua PUBLIC tree_sitter)

foreach(TREE_SITTER_TARGET tree_sitter tree_sitter_lua)
    set_target_properties(${TREE_SITTER_TARGET} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_compile_options(${TREE_SITTER_TARGET} PRIVATE
        $<$<C_COMPILER_ID:GNU,Clang,AppleClang>:-w>
        $<$<C_COMPILER_ID:MSVC>:/w>
    )
endforeach()
