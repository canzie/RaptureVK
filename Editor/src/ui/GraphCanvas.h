#ifndef RAPTURE__GRAPH_CANVAS_H
#define RAPTURE__GRAPH_CANVAS_H

#include "ui/GraphCanvasLayout.h"

#include <amethyst/Amethyst.h>

#include <cstdint>
#include <functional>
#include <unordered_map>
#include <unordered_set>

/**
 * @brief The corner of the canvas a toolbar floats in
 */
enum class GraphToolbarCorner {
    TOP_LEFT,
    TOP_RIGHT,
};

/**
 * @brief Where a curve starts or ends
 */
struct GraphCurveEnd {
    Amethyst::UIObject *anchor;
    Amethyst::vec2 bend; ///< how far and which way the curve runs out of the anchor before it turns
};

/**
 * @brief A dotted canvas that pans and zooms, holding boxes that can be moved and selected and curves between them
 *
 * What a box holds and what a curve means is up to the owner. Boxes are known by ids the owner picks, 0 is no box.
 */
class GraphCanvas {
  public:
    /**
     * @brief Builds the canvas, filling a frame
     * @param parent The frame, which has to outlive every call made on the canvas
     */
    explicit GraphCanvas(Amethyst::Frame &parent);

    GraphCanvas(const GraphCanvas &) = delete;
    GraphCanvas &operator=(const GraphCanvas &) = delete;

    void onUpdate(void);

    /**
     * @brief Adds an empty toolbar floating above the graph, as wide as what it holds
     * @param corner The corner it floats in
     * @param sidePadding Space left and right of what it holds
     * @return The toolbar
     */
    Amethyst::Frame &addToolbar(GraphToolbarCorner corner, float sidePadding);

    /**
     * @brief Moves and zooms the view to where a layout has it
     * @param layout The layout, its node positions are not applied
     */
    void setView(const GraphCanvasLayout &layout);

    /**
     * @brief Centres the view on every box
     */
    void frameAllBoxes(void);

    /**
     * @brief Centres the view on every box once all of them have their size
     */
    void frameAllBoxesWhenLaidOut(void) { m_framePending = true; }

    /**
     * @brief The view and the position of every box
     * @return The layout, its positions by box id
     */
    GraphCanvasLayout getLayout(void) const;

    /**
     * @brief Converts a point on screen to the space boxes are placed in
     * @param screenPoint The point on screen
     * @return The point on the canvas
     */
    Amethyst::vec2 toCanvasPoint(Amethyst::vec2 screenPoint) const;

    /**
     * @brief Whether a point on screen lies on the visible part of the canvas
     * @param screenPoint The point on screen
     * @return True if it does
     */
    bool containsScreenPoint(Amethyst::vec2 screenPoint) const;

    /**
     * @brief Adds an empty box, as tall as what it holds
     * @param boxId The id the box is known by
     * @param position Its top left corner on the canvas
     * @param width Its width
     * @return The box
     */
    Amethyst::Frame &addBox(uint32_t boxId, Amethyst::vec2 position, float width);

    /**
     * @brief Removes a box and everything in it
     * @param boxId The box
     */
    void removeBox(uint32_t boxId);

    /**
     * @brief Selects a box, which becomes the primary one
     * @param boxId The box
     * @param additive Whether the boxes already selected stay selected
     */
    void selectBox(uint32_t boxId, bool additive);

    void clearSelection(void);

    const std::unordered_set<uint32_t> &getSelectedBoxes(void) const { return m_selectedBoxes; }

    /**
     * @brief The box selected last
     * @return Its id, or 0 if none is selected
     */
    uint32_t getPrimaryBox(void) const { return m_primaryBoxId; }

    /**
     * @brief Adds a curve that follows both of its ends
     * @param from Where it starts
     * @param to Where it ends
     * @param color Its color
     * @return The curve
     */
    Amethyst::Spline *addCurve(const GraphCurveEnd &from, const GraphCurveEnd &to, const Amethyst::Color3 &color);

    /**
     * @brief Removes a curve
     * @param curve The curve, as addCurve returned it
     */
    void removeCurve(Amethyst::Spline *curve);

    /**
     * @brief Starts dragging a curve from an anchor to the mouse, until the left button is released
     * @param from Where it starts
     * @param color Its color
     * @param screenPoint Where the mouse is on screen
     */
    void beginCurveDrag(const GraphCurveEnd &from, const Amethyst::Color3 &color, Amethyst::vec2 screenPoint);

  public:
    std::function<void(Amethyst::vec2 screenPoint)> onCanvasRightClicked;
    std::function<void(uint32_t boxId, Amethyst::vec2 screenPoint)> onBoxRightClicked;
    std::function<void(uint32_t boxId)> onPrimaryBoxChanged;        // 0 when nothing is selected
    std::function<void(Amethyst::vec2 screenPoint)> onCurveDragged; // also as the drag begins
    std::function<void(Amethyst::vec2 screenPoint)> onCurveDropped; // once the dragged curve is gone

  private:
    void setupLayers(Amethyst::Frame &parent);
    void setupViewTools(void);

    void onInputBegan(const Amethyst::InputObject &io);
    void onInputChanged(const Amethyst::InputObject &io);
    void onInputEnded(const Amethyst::InputObject &io);
    void onMouseWheel(const Amethyst::InputObject &io);

    /**
     * @brief Moves the view
     * @param pan Where the origin of the boxes' space sits on the canvas
     */
    void setPan(Amethyst::vec2 pan);

    /**
     * @brief Zooms while keeping what is under a point where it is
     * @param canvasPoint The point, from the canvas's top left corner
     * @param zoom The zoom to go to
     */
    void zoomAt(Amethyst::vec2 canvasPoint, float zoom);

    void updateDotSpacing(void);

    void setPrimaryBox(uint32_t boxId);

    /**
     * @brief Moves the loose end of the dragged curve
     * @param screenPoint Where the mouse is on screen
     */
    void dragCurveTo(Amethyst::vec2 screenPoint);

    /**
     * @brief Adds a curve whose first end follows an anchor
     * @param from Where it starts
     * @param color Its color
     * @return The curve
     */
    Amethyst::Spline *addCurveFrom(const GraphCurveEnd &from, const Amethyst::Color3 &color);

  private:
    Amethyst::Frame *m_canvas = nullptr;
    Amethyst::Frame *m_fineDots = nullptr;
    Amethyst::Frame *m_coarseDots = nullptr;
    Amethyst::Frame *m_content = nullptr;
    Amethyst::Frame *m_curveLayer = nullptr;

    Amethyst::EventConnection m_inputBeganConn;
    Amethyst::EventConnection m_inputChangedConn;
    Amethyst::EventConnection m_inputEndedConn;
    Amethyst::EventConnection m_mouseWheelConn;

    bool m_panning = false;
    Amethyst::vec2 m_pan{0.0f};
    Amethyst::vec2 m_panLastMouse{0.0f};
    float m_zoom = 1.0f;
    Amethyst::vec2 m_dotStep{0.0f};
    bool m_framePending = false;

    std::unordered_map<uint32_t, Amethyst::Frame *> m_boxes;
    std::unordered_set<uint32_t> m_selectedBoxes;
    uint32_t m_primaryBoxId = 0;

    Amethyst::Spline *m_dragCurve = nullptr;
    Amethyst::vec2 m_dragCurveBend{0.0f};
};

#endif // RAPTURE__GRAPH_CANVAS_H
