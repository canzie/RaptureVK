#ifndef RAPTURE__STRING_FORMAT_H
#define RAPTURE__STRING_FORMAT_H

#include <chrono>
#include <cstdint>
#include <string>

namespace Rapture {

/**
 * @brief Converts a byte count to text carrying the largest unit that leaves it above one
 * @param bytes The count to convert
 * @return The count and its unit, so 1468006 becomes "1.4 MB"
 */
std::string StringFormat_bytesToUnitString(uintmax_t bytes);

/**
 * @brief Converts a point in time to the local time of day
 * @param time The point in time
 * @return Hours, minutes and seconds, such as "14:03:27"
 */
std::string StringFormat_timeOfDay(std::chrono::system_clock::time_point time);

} // namespace Rapture

#endif // RAPTURE__STRING_FORMAT_H
