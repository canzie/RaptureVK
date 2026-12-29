#include "platform/glfw/GlfwContext.h"

#include <rapture/core/utils/rp_assert.h>

#include <GLFW/glfw3.h>

#include <algorithm>

namespace Rapture {

GlfwContext::GlfwContext()
{
    bool initialized = glfwInit();
    RP_ASSERT(initialized, "Failed to initialize GLFW!");
}

GlfwContext::~GlfwContext()
{
    glfwTerminate();
}

uint32_t GlfwContext::getHighestRefreshRate() const
{
    int monitorCount = 0;
    GLFWmonitor **monitors = glfwGetMonitors(&monitorCount);

    int highest = 0;
    for (int i = 0; i < monitorCount; i++) {
        const GLFWvidmode *mode = glfwGetVideoMode(monitors[i]);
        if (mode != nullptr) {
            highest = std::max(highest, mode->refreshRate);
        }
    }
    return static_cast<uint32_t>(highest);
}

std::unique_ptr<PlatformContext> PlatformContext::create()
{
    return std::make_unique<GlfwContext>();
}

} // namespace Rapture
