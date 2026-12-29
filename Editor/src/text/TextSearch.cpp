#include "text/TextSearch.h"

#include <rapture/core/utils/StringUtils.h>

std::vector<Amethyst::TextRange> TextSearch::findAll(const Amethyst::TextSourceBase &source, std::string_view searched)
{
    std::vector<Amethyst::TextRange> found;
    if (searched.empty()) {
        return found;
    }

    const std::string lowered = Rapture::StringUtils::toLowercase(searched);
    for (uint64_t line = 0; line < source.lineCount(); line++) {
        const std::string text = Rapture::StringUtils::toLowercase(source.line(line));
        for (size_t at = text.find(lowered); at != std::string::npos; at = text.find(lowered, at + lowered.size())) {
            found.push_back({{line, at}, {line, at + lowered.size()}});
        }
    }
    return found;
}
