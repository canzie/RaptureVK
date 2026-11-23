#include "core/jobs/WorkerPool.h"

#include <rapture/core/utils/Log.h>

#include <emmintrin.h>

namespace Rapture {

void WorkerPool::push(Job &&job)
{
    const char *name = job.decl.debugName != nullptr ? job.decl.debugName : "unnamed";
    if (!m_queues.push(std::move(job))) {
        RP_CORE_ERROR("Job queue is full, dropped job '{}'", name);
        return;
    }
    m_pendingJobs.release();
}

void WorkerPool::pushResume(Job &&job)
{
    const char *name = job.decl.debugName != nullptr ? job.decl.debugName : "unnamed";
    if (!m_queues.pushResume(std::move(job))) {
        RP_CORE_ERROR("Resume queue is full, dropped job '{}'", name);
        return;
    }
    m_pendingJobs.release();
}

bool WorkerPool::popOrSleep(Job &out)
{
    m_pendingJobs.acquire();
    if (m_stopping.load(std::memory_order_acquire)) {
        return false;
    }

    // every release follows a completed push, so the job this acquire accounts for is in a queue;
    // a concurrent dequeue can still miss it for a moment, which only costs a retry
    while (!m_queues.pop(out)) {
        _mm_pause();
    }
    return true;
}

void WorkerPool::stop(uint32_t workerCount)
{
    m_stopping.store(true, std::memory_order_release);
    m_pendingJobs.release(static_cast<std::ptrdiff_t>(workerCount));
}

} // namespace Rapture
