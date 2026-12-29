#ifndef RAPTURE__TEXT_SEARCH_H
#define RAPTURE__TEXT_SEARCH_H

#include <modules/text_source.h>

#include <string_view>
#include <vector>

/**
 * @brief Looks for text on the lines of a source
 */
class TextSearch {
  public:
    /**
     * @brief Every place a text appears, regardless of case
     * @param source Where to look
     * @param searched What to look for, which matches nothing when it is empty
     * @return The places in order, none overlapping another
     */
    static std::vector<Amethyst::TextRange> findAll(const Amethyst::TextSourceBase &source, std::string_view searched);
};

#endif // RAPTURE__TEXT_SEARCH_H
