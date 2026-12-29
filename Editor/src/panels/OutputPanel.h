#ifndef RAPTURE__OUTPUT_PANEL_H
#define RAPTURE__OUTPUT_PANEL_H

#include "panels/Panel.h"

#include <components/context_menu.h>
#include <rapture/messages/MessageLog.h>

#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * @brief Shows the message log, one line per message
 */
class OutputPanel : public Panel {
  public:
    std::string_view typeName() const override { return "OutputPanel"; }
    explicit OutputPanel(const WorkspaceContext &context);

    void onUpdate(float dt) override;

  protected:
    void build(Amethyst::UIScope &scope) override;
    void onRootDestroyed() override;

  private:
    struct MessageRow {
        Amethyst::TextButton *button = nullptr;
        Amethyst::TextLabel *time = nullptr;
        Amethyst::TextLabel *text = nullptr;
        Amethyst::TextLabel *repeatCount = nullptr;
        Amethyst::TextButton *source = nullptr;

        /// The message shown, 0 while the row is empty
        uint64_t messageId = 0;
        uint64_t revision = 0;
        Rapture::MessageLevel level = Rapture::MESSAGE_LEVEL_INFO;
        Rapture::MessageLocation location;
    };

    /**
     * @brief Copies over what the message log gained since the last call
     * @return Whether there was anything new
     */
    bool takeNewMessages();

    /**
     * @brief Drops the oldest messages past what the log itself keeps, holding the view on the same lines
     */
    void dropOldestMessages();

    /**
     * @brief Adds rows until there are enough to cover the panel at its current height
     */
    void addRowsToCoverPanel();
    void addRow();

    /**
     * @brief Puts the messages in view on the rows
     */
    void showMessagesInView();
    void showMessage(MessageRow &row, const Rapture::LoggedMessage &message);
    void showRowBackground(MessageRow &row);

    /**
     * @brief Underlines the text of the row under the mouse while Control is held, if clicking it opens something
     */
    void underlineRowControlClickOpens();

    void onRowPressed(size_t rowIndex);
    bool isControlHeld() const;
    void onSourceClicked(size_t rowIndex);
    void showRowMenu(size_t rowIndex, Amethyst::vec2 position);

    void selectMessage(uint64_t messageId);
    void copySelectedMessage() const;

    bool isScrolledToNewest() const;

  private:
    Amethyst::ScrollingFrame *m_list = nullptr;
    Amethyst::ContextMenu *m_rowMenu = nullptr;
    std::vector<MessageRow> m_rows;

    /// In id order
    std::vector<Rapture::LoggedMessage> m_messages;
    uint64_t m_takenRevision = 0;
    /// 0 when no message is selected
    uint64_t m_selectedMessageId = 0;

    float m_viewHeight = 0.0f;
    bool m_followsNewest = true;
};

#endif // RAPTURE__OUTPUT_PANEL_H
