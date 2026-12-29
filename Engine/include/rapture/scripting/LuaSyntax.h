#ifndef RAPTURE__LUA_SYNTAX_H
#define RAPTURE__LUA_SYNTAX_H

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Rapture::scripting {

/**
 * @brief What keeps text from being valid Lua
 */
struct LuaSyntaxError {
    /// Counted from 1
    uint32_t line = 1;
    std::string message;
};

struct LuaSyntax {
    /**
     * @brief Checks whether text is valid Lua, without running it
     * @param source The text
     * @return The first thing wrong with it, or nothing if it is valid
     */
    static std::optional<LuaSyntaxError> findError(std::string_view source);
};

} // namespace Rapture::scripting

#endif // RAPTURE__LUA_SYNTAX_H
