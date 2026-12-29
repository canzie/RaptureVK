#pragma once

#include <cstdint>
#include <memory>

namespace Rapture {

class PlatformContext {
  public:
    virtual ~PlatformContext() {}

    /**
     * @brief The refresh rate of the fastest monitor connected
     * @return The rate in hertz, 0 if no monitor tells its rate
     */
    virtual uint32_t getHighestRefreshRate() const = 0;

    static std::unique_ptr<PlatformContext> create();
};

} // namespace Rapture
