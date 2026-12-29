#pragma once

#include <rapture/platform/PlatformContext.h>

namespace Rapture {

class GlfwContext : public PlatformContext {
  public:
    GlfwContext();
    ~GlfwContext() override;

    uint32_t getHighestRefreshRate() const override;

    GlfwContext(const GlfwContext &) = delete;
    GlfwContext &operator=(const GlfwContext &) = delete;
};

} // namespace Rapture
