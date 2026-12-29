#include <rapture/core/utils/FramerateLimiter.h>

#include <thread>

namespace Rapture {

void FramerateLimiter::waitForNextFrame()
{
    if (m_framesPerSecond == 0) {
        return;
    }

    // counted from the previous start rather than from now, so waking up late does not add up
    m_nextFrameStart += std::chrono::nanoseconds(std::chrono::seconds(1)) / m_framesPerSecond;

    const auto now = std::chrono::steady_clock::now();
    if (m_nextFrameStart <= now) {
        m_nextFrameStart = now;
        return;
    }
    std::this_thread::sleep_until(m_nextFrameStart);
}

} // namespace Rapture
