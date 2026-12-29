#include <rapture/scripting/LuaSyntax.h>

#include "scripting/lua/LuaErrorReport.h"

#include <sol/sol.hpp>

namespace Rapture::scripting {

static constexpr std::string_view SOURCE_NAME = "source";

std::optional<LuaSyntaxError> LuaSyntax::findError(std::string_view source)
{
    sol::state lua;
    const sol::load_result body = lua.load(source, "=" + std::string(SOURCE_NAME), sol::load_mode::text);
    if (body.valid()) {
        return std::nullopt;
    }

    const sol::error failure = body;
    LuaSyntaxError error{.message = failure.what()};
    error.line = takeLuaLinePrefix(error.message, SOURCE_NAME).value_or(1);
    return error;
}

} // namespace Rapture::scripting
