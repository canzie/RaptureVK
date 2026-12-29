#ifndef RAPTURE__FRAMERATE_LIMITER_H
#define RAPTURE__FRAMERATE_LIMITER_H

#include <chrono>
#include <cstdint>

namespace Rapture {

/**
 * @brief Spaces frames out so no more than a set number of them start each second
 */
class FramerateLimiter {
  public:
    /**
     * @brief Changes how many frames may start each second
     * @param framesPerSecond The number of frames, 0 for no limit
     */
    void setLimit(uint32_t framesPerSecond) { m_framesPerSecond = framesPerSecond; }

    /**
     * @brief Blocks until the next frame may start, not at all if it is already late
     */
    void waitForNextFrame();

  private:
    uint32_t m_framesPerSecond = 0;
    std::chrono::steady_clock::time_point m_nextFrameStart;
};

} // namespace Rapture

#endif // RAPTURE__FRAMERATE_LIMITER_H
