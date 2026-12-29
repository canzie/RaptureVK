#ifndef RAPTURE__SCRIPT_ERRORS_PANEL_H
#define RAPTURE__SCRIPT_ERRORS_PANEL_H

#include "panels/Panel.h"
#include "scripting/ScriptErrorList.h"

#include <functional>
#include <vector>

/**
 * @brief Lists what is wrong with the project's scripts, with the number of errors on its tab
 */
class ScriptErrorsPanel : public Panel {
  public:
    std::string_view typeName() const override { return "ScriptErrorsPanel"; }
    explicit ScriptErrorsPanel(const WorkspaceContext &context);

    /**
     * @brief Lists errors in place of those shown before
     * @param errors The errors
     */
    void showErrors(const std::vector<ScriptError> &errors);

  public:
    /// Called with the error that was clicked
    std::function<void(const ScriptError &)> onErrorClicked;

  protected:
    void build(Amethyst::UIScope &scope) override;
    void onRootDestroyed() override;

  private:
    void addRow(const ScriptError &error, uint32_t layoutOrder);

  private:
    Amethyst::Frame *m_rows = nullptr;
};

#endif // RAPTURE__SCRIPT_ERRORS_PANEL_H
