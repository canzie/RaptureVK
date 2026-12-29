#ifndef RAPTURE__WINDOW_TITLE_BAR_H
#define RAPTURE__WINDOW_TITLE_BAR_H

#include <amethyst/Amethyst.h>
#include <components/frame.h>

#include <functional>
#include <string>
#include <string_view>

/**
 * @brief The bar along the top of a window floating over the editor, with its title and a button that closes it
 */
class WindowTitleBar : public Amethyst::Frame {
  public:
    static constexpr float HEIGHT = 38.0f;

    WindowTitleBar(std::string_view title, std::function<void()> onClose);

    /**
     * @brief Sets the fainter text behind the title
     * @param subtitle The text, empty for none
     */
    void setSubtitle(std::string subtitle);

  private:
    Amethyst::TextLabel *m_subtitle = nullptr;
};

#endif // RAPTURE__WINDOW_TITLE_BAR_H
