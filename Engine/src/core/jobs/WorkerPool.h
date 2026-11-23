#ifndef RAPTURE__WORKER_POOL_H
#define RAPTURE__WORKER_POOL_H

#include "core/jobs/Job.h"
#include "core/jobs/JobQueue.h"

#include <atomic>
#include <cstdint>
#include <semaphore>

namespace Rapture {

/**
 * @brief The queues one set of worker threads takes jobs from, with idle workers asleep until a job arrives
 */
class WorkerPool {
  public:
    /**
     * @brief Queues a job that has not started yet
     * @param job The job to queue
     */
    void push(Job &&job);

    /**
     * @brief Queues a job whose fiber is resuming after a wait
     * @param job The job to queue
     */
    void pushResume(Job &&job);

    /**
     * @brief Takes the next job, sleeping while there is none
     * @param out The job taken
     * @return True if a job was taken, false once the pool is stopping
     */
    bool popOrSleep(Job &out);

    /**
     * @brief Wakes every sleeping worker and makes every later popOrSleep return false
     * @param workerCount The number of workers taking jobs from this pool
     */
    void stop(uint32_t workerCount);

  private:
    PriorityQueueSet m_queues;
    std::counting_semaphore<> m_pendingJobs{0};
    std::atomic<bool> m_stopping{false};
};

} // namespace Rapture

#endif // RAPTURE__WORKER_POOL_H
