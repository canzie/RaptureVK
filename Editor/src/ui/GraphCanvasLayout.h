#ifndef RAPTURE__GRAPH_CANVAS_LAYOUT_H
#define RAPTURE__GRAPH_CANVAS_LAYOUT_H

#include <amethyst/Amethyst.h>

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

/**
 * @brief How a graph is laid out on its canvas: where every node sits and which part is in view
 */
struct GraphCanvasLayout {
    Amethyst::vec2 pan{0.0f};
    float zoom = 1.0f;
    std::unordered_map<uint32_t, Amethyst::vec2> nodePositions; // by node id

    /**
     * @brief Serializes the layout into a self-contained blob
     * @return The serialized bytes
     */
    std::vector<uint8_t> serialize() const;

    /**
     * @brief Rebuilds a layout from a blob
     * @param blob The serialized bytes
     * @return The layout, or empty if there is none or it cannot be read
     */
    static std::optional<GraphCanvasLayout> deserialize(std::span<const uint8_t> blob);
};

#endif // RAPTURE__GRAPH_CANVAS_LAYOUT_H
