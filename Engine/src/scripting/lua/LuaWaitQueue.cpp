#include "scripting/lua/LuaWaitQueue.h"

#include <algorithm>
#include <utility>

namespace Rapture::scripting {

static bool s_wakesLater(const LuaWaitingFunction &a, const LuaWaitingFunction &b)
{
    return a.wakeTime != b.wakeTime ? a.wakeTime > b.wakeTime : a.order > b.order;
}

void LuaWaitQueue::add(sol::thread coroutine, LuaScriptRun &run, double seconds)
{
    // written so that nan counts as no time at all
    const double duration = seconds > 0.0 ? seconds : 0.0;
    m_heap.push_back({.coroutine = std::move(coroutine),
                      .run = &run,
                      .startTime = m_playTime,
                      .wakeTime = m_playTime + duration,
                      .order = m_nextOrder++});
    std::ranges::push_heap(m_heap, s_wakesLater);
}

void LuaWaitQueue::removeRun(const LuaScriptRun &run)
{
    if (std::erase_if(m_heap, [&run](const LuaWaitingFunction &waiting) { return waiting.run == &run; }) > 0) {
        std::ranges::make_heap(m_heap, s_wakesLater);
    }
}

void LuaWaitQueue::advance(double dt)
{
    m_playTime += dt;
    m_firstOrderSinceAdvance = m_nextOrder;
}

std::optional<LuaWaitingFunction> LuaWaitQueue::takeNextDue()
{
    if (m_heap.empty() || m_heap.front().wakeTime > m_playTime || m_heap.front().order >= m_firstOrderSinceAdvance) {
        return std::nullopt;
    }

    std::ranges::pop_heap(m_heap, s_wakesLater);
    LuaWaitingFunction next = std::move(m_heap.back());
    m_heap.pop_back();
    return next;
}

} // namespace Rapture::scripting
