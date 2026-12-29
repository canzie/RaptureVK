#include <rapture/core/utils/StringUtils.h>

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace Rapture {

std::string StringUtils::bytesToUnitString(uintmax_t bytes)
{
    static constexpr const char *UNITS[] = {"B", "KB", "MB", "GB", "TB"};
    static constexpr int LAST_UNIT = 4;

    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < LAST_UNIT) {
        value /= 1024.0;
        unit++;
    }

    char buffer[32];
    if (unit == 0) {
        std::snprintf(buffer, sizeof(buffer), "%llu %s", static_cast<unsigned long long>(bytes), UNITS[unit]);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.1f %s", value, UNITS[unit]);
    }
    return buffer;
}

std::string StringUtils::timeOfDayToString(std::chrono::system_clock::time_point time)
{
    const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &seconds);
#else
    localtime_r(&seconds, &local);
#endif

    char buffer[16];
    std::strftime(buffer, sizeof(buffer), "%H:%M:%S", &local);
    return buffer;
}

std::string StringUtils::toLowercase(std::string_view text)
{
    std::string lowered(text);
    std::ranges::transform(lowered, lowered.begin(), [](char character) {
        return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a') : character;
    });
    return lowered;
}

} // namespace Rapture
