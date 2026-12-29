#ifndef RAPTURE__FIND_BAR_H
#define RAPTURE__FIND_BAR_H

#include <amethyst/Amethyst.h>
#include <components/frame.h>

#include <cstddef>
#include <functional>
#include <string>

namespace Amethyst {
class TextLabel;
} // namespace Amethyst

class SearchField;

/**
 * @brief A bar to type what to look for in a text and step through where it was found
 */
class FindBar : public Amethyst::Frame {
  public:
    static constexpr float WIDTH = 380.0f;
    static constexpr float HEIGHT = 36.0f;

    FindBar();

    /**
     * @brief Shows how much was found
     * @param current Which place is shown, counted from 0
     * @param count How many places there are
     */
    void showMatchCount(size_t current, size_t count);

    /**
     * @brief Puts the keyboard in the field
     */
    void focusField();

    const std::string &getSearchedText() const { return m_searchedText; }

  public:
    std::function<void()> onSearchedTextChanged;
    std::function<void()> onNextRequested;
    std::function<void()> onPreviousRequested;
    std::function<void()> onCloseRequested;

  private:
    void addButton(std::string_view icon, std::function<void()> onPressed);

  private:
    SearchField *m_field = nullptr;
    Amethyst::TextLabel *m_matchCount = nullptr;
    std::string m_searchedText;
};

#endif // RAPTURE__FIND_BAR_H
