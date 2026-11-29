#ifndef RAPTURE__FIELD_BOUNDS_H
#define RAPTURE__FIELD_BOUNDS_H

#include <glm/glm.hpp>

#include <optional>

/**
 * @brief The lowest and highest value each field of a row accepts, field by field, either left open
 */
struct FieldBounds {
    std::optional<glm::vec4> min = std::nullopt;
    std::optional<glm::vec4> max = std::nullopt;
};

#endif // RAPTURE__FIELD_BOUNDS_H
