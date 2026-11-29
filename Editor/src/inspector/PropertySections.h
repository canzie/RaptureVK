#ifndef RAPTURE__PROPERTY_SECTIONS_H
#define RAPTURE__PROPERTY_SECTIONS_H

#include <amethyst/Amethyst.h>
#include <components/context_menu.h>
#include <components/table.h>
#include <components/ui_scope.h>

#include "inspector/FieldBounds.h"
#include "ui/fields/AssetPicker.h"
#include "ui/fields/ColorField.h"
#include "ui/fields/InstancePicker.h"

#include <concepts>
#include <functional>
#include <glm/glm.hpp>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

/**
 * @brief A single collapsible section in a property list, editing one facet of a subject.
 *
 * Each section owns its own widgets and scratch value buffers. The list creates one per facet the
 * subject has, reuses it while that facet stays present, and destroys it when the facet is gone.
 */
class PropertySection {
  public:
    virtual ~PropertySection() = default;

    /**
     * @brief Section title shown in the collapsible header.
     */
    virtual const char *title() const = 0;

    /**
     * @brief SVG icon shown next to the title, or empty for none.
     */
    virtual const char *icon() const = 0;

    /**
     * @brief Current expanded body height in pixels, may vary with state.
     */
    virtual float bodyHeight() const { return m_bodyHeight; }

    /**
     * @brief Builds the widgets into the section body once, on creation.
     * @param ch Scope of the collapsible header this section fills.
     */
    virtual void buildBody(Amethyst::CollapsibleHeaderScope &ch) = 0;

    /**
     * @brief Pushes the subject's data into the bound widget buffers.
     */
    virtual void sync() = 0;

    /**
     * @brief Whether the facet this section edits can be taken off the subject.
     */
    virtual bool isRemovable() const { return false; }

    /**
     * @brief Takes the facet this section edits off the subject.
     */
    virtual void remove() {}

  protected:
    /**
     * @brief Builds the two-column table this section's rows live in, and takes its body height from it.
     * @param ch Scope of the collapsible header the table fills.
     * @param fn Callback that adds the rows.
     */
    void fieldTable(Amethyst::CollapsibleHeaderScope &ch, const std::function<void(Amethyst::TableScope &)> &fn);

    /**
     * @brief Builds the table this section's rows live in, with a thin third column holding each row's reset button, and
     * takes its body height from it.
     * @param ch Scope of the collapsible header the table fills.
     * @param fn Callback that adds the rows.
     */
    void fieldTableWithResetColumn(Amethyst::CollapsibleHeaderScope &ch, const std::function<void(Amethyst::TableScope &)> &fn);

    /**
     * @brief Adds a row of three drag fields, one per axis.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param values The three values the fields are bound to.
     * @param speed Units moved per pixel dragged.
     * @param min Lower bound of every axis.
     * @param max Upper bound of every axis.
     * @param onChanged Called after any axis changes.
     */
    void rowVec3(Amethyst::TableScope &t, std::string_view label, double (&values)[3], double speed, double min, double max,
                 const std::function<void(void)> &onChanged);

    /**
     * @brief Adds a row of three drag fields for the X, Y and Z axes, each field edged in its axis color.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param values The three values the fields are bound to.
     * @param speed Units moved per pixel dragged.
     * @param min Lower bound of every axis.
     * @param max Upper bound of every axis.
     * @param onChanged Called after any axis changes.
     */
    void rowAxesVec3(Amethyst::TableScope &t, std::string_view label, double (&values)[3], double speed, double min, double max,
                     const std::function<void(void)> &onChanged);

    /**
     * @brief Adds a row holding a single slider.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param value The value the slider is bound to.
     * @param min Lower bound of the slider.
     * @param max Upper bound of the slider.
     * @param onChanged Called with the new value on change.
     * @param format printf-style format for the readout, empty for the slider's default.
     * @param onReset Called when the row's reset button is pressed, empty for a row without one; only in a table with a reset column.
     */
    void rowSlider(Amethyst::TableScope &t, std::string_view label, float *value, float min, float max,
                   const std::function<void(float)> &onChanged, std::string format = {}, const std::function<void()> &onReset = {});

    /**
     * @brief Adds a row holding a single checkbox.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param value The value the checkbox is bound to.
     * @param onChanged Called with the new value on change.
     */
    void rowCheckbox(Amethyst::TableScope &t, std::string_view label, bool *value, const std::function<void(bool)> &onChanged);

    /**
     * @brief Adds a row that shows a value without offering a way to change it.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param value Text shown in the row's value column.
     * @return The value label, so its text can be updated as the subject changes.
     */
    Amethyst::TextLabel *rowText(Amethyst::TableScope &t, std::string_view label, std::string_view value);

    /**
     * @brief Adds a row holding a single line text field.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param text Text the field opens on.
     * @param onCommitted Called with the field's text when enter is pressed or the field loses focus.
     * @return The field, so its text can be updated as the subject changes.
     */
    Amethyst::TextInput *rowTextInput(Amethyst::TableScope &t, std::string_view label, std::string_view text,
                                      const std::function<void(const std::string &)> &onCommitted);

    /**
     * @brief Adds a row holding a colour swatch and its picker.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param out Receives the field, which stays alive for as long as this section does.
     * @param initial Colour the field opens on.
     * @param onChanged Called with the new colour on change.
     */
    void rowColor(Amethyst::TableScope &t, std::string_view label, std::optional<ColorField> &out, const glm::vec3 &initial,
                  const std::function<void(const glm::vec3 &)> &onChanged);

    /**
     * @brief Adds a row holding an asset picker.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param out Receives the picker, which stays alive for as long as this section does.
     * @param config What the picker may select and how it presents it.
     * @param onSelected Called with the picked asset, or with no asset when the picker's remove button unselects it.
     * @param onReset Called when the row's reset button is pressed, empty for a row without one; only in a table with a reset column.
     */
    void rowAssetPicker(Amethyst::TableScope &t, std::string_view label, std::optional<AssetPicker> &out, AssetPickerConfig config,
                        const std::function<void(Rapture::AssetHandle)> &onSelected, const std::function<void()> &onReset = {});

    /**
     * @brief Adds a row holding a scene object field.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param out Receives the field, so the subject it shows can be updated.
     * @param type The class the field accepts.
     * @param onSelected Called with the picked object, nullptr when the field is emptied.
     */
    void rowInstancePicker(Amethyst::TableScope &t, std::string_view label, std::optional<InstancePicker> &out,
                           const Rapture::TypeInfo &type, const std::function<void(Rapture::SceneObject *)> &onSelected);

    /**
     * @brief Adds a row holding a dropdown.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param current Text the dropdown opens on.
     * @param options The selectable entries, in order.
     * @param onSelect Called with the index of the picked entry.
     * @return The dropdown, so its text can be updated as the subject changes.
     */
    Amethyst::Dropdown *rowDropdown(Amethyst::TableScope &t, std::string_view label, std::string_view current,
                                    const std::vector<std::string> &options, const std::function<void(int)> &onSelect);

    /**
     * @brief Adds a row holding a single drag field.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param value The value the field is bound to.
     * @param speed Units moved per pixel dragged.
     * @param min Lower bound of the field.
     * @param max Upper bound of the field.
     * @param format printf-style format for the readout, empty for the field's default.
     * @param onChanged Called with the new value on change.
     */
    void rowDragFloat(Amethyst::TableScope &t, std::string_view label, double *value, double speed, double min, double max,
                      std::string format, const std::function<void(double)> &onChanged);

    /**
     * @brief Adds a row of drag fields side by side, one per value.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param values The values the fields are bound to.
     * @param wholeNumbers True to edit the values as whole numbers.
     * @param onChanged Called after any value changes.
     * @param onReset Called when the row's reset button is pressed, empty for a row without one; only in a table with a reset column.
     * @param bounds The lowest and highest value every field accepts.
     */
    void rowFloatFields(Amethyst::TableScope &t, std::string_view label, std::span<float> values, bool wholeNumbers,
                        const std::function<void(void)> &onChanged, const std::function<void()> &onReset = {}, FieldBounds bounds = {});

    /**
     * @brief Adds a row holding a single whole number field.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param value The value the field is bound to.
     * @param bounds The lowest and highest value the field accepts.
     * @param onChanged Called after the value changes.
     */
    void rowIntField(Amethyst::TableScope &t, std::string_view label, int32_t *value, FieldBounds bounds,
                     const std::function<void(void)> &onChanged);

    /**
     * @brief Adds a row for a value that may be left unset: a checkbox that sets it, followed by its fields while it is set.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param enabled Whether the value is set, bound to the checkbox.
     * @param values The value's components, bound to the fields.
     * @param wholeNumbers True to edit the components as whole numbers.
     * @param onToggled Called with whether the value is now set.
     * @param onChanged Called after any component changes.
     */
    void rowOptionalFloatFields(Amethyst::TableScope &t, std::string_view label, bool *enabled, std::span<float> values, bool wholeNumbers,
                                const std::function<void(bool)> &onToggled, const std::function<void(void)> &onChanged);

    /**
     * @brief Adds a row whose label carries a button that removes what the row shows.
     * @param t Scope of the table the row is added to.
     * @param label Text shown in the row's label column.
     * @param onRemove Called when the remove button is pressed.
     * @param fillField Fills the row's value column.
     */
    void rowRemovable(Amethyst::TableScope &t, std::string_view label, const std::function<void()> &onRemove,
                      const std::function<void(Amethyst::UIScope &)> &fillField);

    /**
     * @brief Fills a value column with a single drag field.
     * @param cell Scope of the value column.
     * @param value The value the field is bound to.
     * @param speed Units moved per pixel dragged.
     * @param min Lower bound of the field.
     * @param max Upper bound of the field.
     * @param format printf-style format for the readout, empty for the field's default.
     * @param onChanged Called with the new value on change.
     */
    void fieldDragFloat(Amethyst::UIScope &cell, double *value, double speed, double min, double max, std::string format,
                               const std::function<void(double)> &onChanged);

    /**
     * @brief Fills a value column with a single checkbox.
     * @param cell Scope of the value column.
     * @param value The value the checkbox is bound to.
     * @param onChanged Called with the new value on change.
     */
    void fieldCheckbox(Amethyst::UIScope &cell, bool *value, const std::function<void(bool)> &onChanged);

    /**
     * @brief Fills a value column with three drag fields for the X, Y and Z axes, each edged in its axis color.
     * @param cell Scope of the value column.
     * @param values The three values the fields are bound to.
     * @param speed Units moved per pixel dragged.
     * @param min Lower bound of every axis.
     * @param max Upper bound of every axis.
     * @param onChanged Called after any axis changes.
     */
    void fieldVec3(Amethyst::UIScope &cell, double (&values)[3], double speed, double min, double max,
                          const std::function<void(void)> &onChanged);

    /**
     * @brief Wraps a field's callback so the subject is announced as about to change before it runs
     * @param onChanged The callback the field runs on change
     * @return The callback to hand the field
     */
    template <typename... Args>
    std::function<void(Args...)> callBeforeEditFirst(const std::function<void(Args...)> &onChanged)
    {
        return [this, onChanged](Args... args) {
            if (onBeforeEdit) {
                onBeforeEdit();
            }
            if (onChanged) {
                onChanged(args...);
            }
        };
    }

  public:
    /// Height of the bar a section is collapsed down to
    static constexpr float HEADER_HEIGHT = 28.0f;

    /// Gap left between one section and the next
    static constexpr float SECTION_SPACING = 6.0f;

  public:
    Amethyst::CollapsibleHeader *header = nullptr;

    /**
     * @brief Asks the list to work out which sections the subject has again and to build this section's
     * body anew, for a control that adds or removes a facet or a body whose rows follow the subject.
     */
    std::function<void()> requestRefresh;

    /**
     * @brief Asks the list to stack its sections again, for a section whose height changed.
     */
    std::function<void()> requestRelayout;

    /**
     * @brief Asks the list to open the menu that removes a section, below the button it was asked from, for a
     * section holding another section's header.
     */
    std::function<void(PropertySection &, Amethyst::UIObject &)> requestRemoveMenu;

    /**
     * @brief Called before any field of this section, or its removal, changes the subject
     */
    std::function<void()> onBeforeEdit;

  private:
    /**
     * @brief Builds a field table with the given columns, and takes this section's body height from it.
     * @param ch Scope of the collapsible header the table fills.
     * @param addColumns Callback that declares the table's columns.
     * @param fn Callback that adds the rows.
     */
    void buildFieldTable(Amethyst::CollapsibleHeaderScope &ch, const std::function<void(Amethyst::TableScope &)> &addColumns,
                         const std::function<void(Amethyst::TableScope &)> &fn);

  protected:
    float m_bodyHeight = 0.0f;
};

/**
 * @brief A scrolling stack of collapsible property sections.
 *
 * The list owns the scroll view its sections are built into, and takes which sections are live from
 * a run of ensure calls between beginRefresh and relayout.
 */
class PropertySectionList {
  public:
    /**
     * @brief Builds the scroll view the sections stack into.
     * @param parent Frame the view is added to.
     * @param props Placement and scroll behaviour of the view.
     */
    PropertySectionList(Amethyst::Frame &parent, Amethyst::ScrollingFrameProperties props);

    PropertySectionList(const PropertySectionList &) = delete;
    PropertySectionList &operator=(const PropertySectionList &) = delete;

    /**
     * @brief Rebuilds which sections are live from the subject, then stacks them.
     * @param fn Callback that ensures one section per facet the subject has.
     */
    void refresh(const std::function<void()> &fn);

    /**
     * @brief Creates the section for T if its facet is present and it is missing, reuses it if it
     * already exists, or destroys it if present is false. Live sections stack in the order they are
     * ensured, so a base facet's section sits above the ones its derived facets add.
     * @tparam T A PropertySection-derived type.
     * @param present Whether the subject has the facet this section edits.
     * @param args Passed to the section's constructor when it is created.
     * @return The live section, or nullptr when present is false.
     */
    template <std::derived_from<PropertySection> T, typename... Args>
    T *ensure(bool present, Args &&...args)
    {
        return ensurePrepared<T>(present, [](T &) {}, std::forward<Args>(args)...);
    }

    /**
     * @brief Does what ensure does, running prepare on the section before its body is first built and on
     * every later ensure, so a body built against the subject sees the subject it is for.
     * @tparam T A PropertySection-derived type.
     * @param present Whether the subject has the facet this section edits.
     * @param prepare Called with the live section, before any body of it is built.
     * @param args Passed to the section's constructor when it is created.
     * @return The live section, or nullptr when present is false.
     */
    template <std::derived_from<PropertySection> T, typename Prepare, typename... Args>
    T *ensurePrepared(bool present, Prepare &&prepare, Args &&...args)
    {
        std::type_index key(typeid(T));
        auto it = m_sections.find(key);

        if (!present) {
            if (it != m_sections.end()) {
                destroySection(*it->second);
                m_sections.erase(it);
            }
            return nullptr;
        }

        if (it == m_sections.end()) {
            auto section = std::make_unique<T>(std::forward<Args>(args)...);
            prepare(*section);
            buildSection(*section);
            it = m_sections.emplace(key, std::move(section)).first;
        } else {
            prepare(static_cast<T &>(*it->second));
        }
        m_active.push_back(it->second.get());
        return static_cast<T *>(it->second.get());
    }

    /**
     * @brief Stacks the live sections top to bottom and fits the scroll canvas around them.
     */
    void relayout();

    /**
     * @brief Pushes the subject's data into every live section.
     */
    void sync();

    void setVisible(bool visible);

    bool empty() const { return m_active.empty(); }

    /**
     * @brief Takes the pending refresh request, if a section made one since this was last called.
     *
     * A section cannot refresh the list from inside its own widget's callback, because that would
     * destroy the widget mid event, so the request is picked up on the next update instead.
     * @return True if a refresh was asked for
     */
    bool consumeRefreshRequest();

  private:
    void buildSection(PropertySection &section);
    void destroySection(PropertySection &section);

    /**
     * @brief Opens the menu that removes a section's facet from the subject
     * @param section The section whose facet is removed
     * @param anchor The button the menu opens below
     */
    void showRemoveMenu(PropertySection &section, Amethyst::UIObject &anchor);

    /**
     * @brief Builds every live section that asked for it anew, against the subject it now holds
     */
    void rebuildRequestedSections();

  private:
    Amethyst::ScrollingFrame *m_view = nullptr;
    Amethyst::ContextMenu *m_removeMenu = nullptr;
    Amethyst::EventConnection m_viewDestroyConn;
    std::unordered_map<std::type_index, std::unique_ptr<PropertySection>> m_sections;
    std::vector<PropertySection *> m_active;
    std::unordered_set<PropertySection *> m_rebuildRequested;
    bool m_refreshRequested = false;
};

#endif // RAPTURE__PROPERTY_SECTIONS_H
