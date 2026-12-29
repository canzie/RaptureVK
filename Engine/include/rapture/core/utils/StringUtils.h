#ifndef RAPTURE__STRING_UTILS_H
#define RAPTURE__STRING_UTILS_H

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

namespace Rapture {

/**
 * @brief Makes and converts text
 */
struct StringUtils {
    /**
     * @brief Converts a byte count to text carrying the largest unit that leaves it above one
     * @param bytes The count to convert
     * @return The count and its unit, so 1468006 becomes "1.4 MB"
     */
    static std::string bytesToUnitString(uintmax_t bytes);

    /**
     * @brief Converts a point in time to the local time of day
     * @param time The point in time
     * @return Hours, minutes and seconds, such as "14:03:27"
     */
    static std::string timeOfDayToString(std::chrono::system_clock::time_point time);

    /**
     * @brief Converts A to Z to lower case
     * @param text The text to convert
     * @return A copy of the text, every other character left as it is
     */
    static std::string toLowercase(std::string_view text);
};

} // namespace Rapture

#endif // RAPTURE__STRING_UTILS_H
