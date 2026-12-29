#include "core/jobs/Counter.h"
#include "core/jobs/Fiber.h"
#include "core/jobs/JobSystem.h"

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <thread>

#ifdef __linux__
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#endif // __linux__

static constexpr std::chrono::seconds JOB_TIMEOUT = std::chrono::seconds(5);
static constexpr uint32_t BLOCKING_BACKGROUND_JOB_COUNT = 64;
static constexpr int64_t IDLE_WINDOW_MILLISECONDS = 500;

class JobSystemEnvironment : public ::testing::Environment {
  public:
    void SetUp() override { Rapture::JobSystem::init(); }

    void TearDown() override { Rapture::JobSystem::shutdown(); }
};

inline const ::testing::Environment *gJobSystemEnvironment = ::testing::AddGlobalTestEnvironment(new JobSystemEnvironment);

static bool s_waitUntilFlagIsSet(const std::atomic<bool> &flag)
{
    auto deadline = std::chrono::steady_clock::now() + JOB_TIMEOUT;
    while (!flag.load(std::memory_order_acquire)) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    return true;
}

static bool s_waitUntilCountReaches(const std::atomic<uint32_t> &count, uint32_t target)
{
    auto deadline = std::chrono::steady_clock::now() + JOB_TIMEOUT;
    while (count.load(std::memory_order_acquire) != target) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    return true;
}

static void s_runJob(Rapture::QueueAffinity affinity, const Rapture::JobFunction &function)
{
    Rapture::jobs().run(Rapture::JobDeclaration(function, Rapture::JobPriority::NORMAL, affinity, nullptr, "Test job"));
}

TEST(JobSystem, ForegroundJobRunsWhileEveryBackgroundWorkerIsBusy)
{
    std::atomic<bool> releaseBackground{false};
    std::atomic<uint32_t> finishedBackground{0};
    for (uint32_t i = 0; i < BLOCKING_BACKGROUND_JOB_COUNT; i++) {
        s_runJob(Rapture::QueueAffinity::BACKGROUND, [&](Rapture::JobContext &) {
            while (!releaseBackground.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            finishedBackground.fetch_add(1, std::memory_order_acq_rel);
        });
    }

    std::atomic<bool> foregroundRan{false};
    s_runJob(Rapture::QueueAffinity::FOREGROUND, [&](Rapture::JobContext &) { foregroundRan.store(true, std::memory_order_release); });

    EXPECT_TRUE(s_waitUntilFlagIsSet(foregroundRan));

    releaseBackground.store(true, std::memory_order_release);
    EXPECT_TRUE(s_waitUntilCountReaches(finishedBackground, BLOCKING_BACKGROUND_JOB_COUNT));
}

#ifdef __linux__
static int64_t s_getProcessCpuMicroseconds()
{
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    return static_cast<int64_t>(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1000000 + usage.ru_utime.tv_usec +
           usage.ru_stime.tv_usec;
}

static int64_t s_getCurrentThreadCpuMicroseconds()
{
    timespec time{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time);
    return static_cast<int64_t>(time.tv_sec) * 1000000 + time.tv_nsec / 1000;
}
#endif // __linux__

TEST(JobSystem, IdleWorkersUseNoCpu)
{
#ifdef __linux__
    int64_t processBefore = s_getProcessCpuMicroseconds();
    int64_t testThreadBefore = s_getCurrentThreadCpuMicroseconds();
    std::this_thread::sleep_for(std::chrono::milliseconds(IDLE_WINDOW_MILLISECONDS));
    int64_t processAfter = s_getProcessCpuMicroseconds();
    int64_t testThreadAfter = s_getCurrentThreadCpuMicroseconds();

    int64_t otherThreadsMilliseconds = ((processAfter - processBefore) - (testThreadAfter - testThreadBefore)) / 1000;

    // one spinning worker alone would use the whole window; startup work on other threads stays well under half
    EXPECT_LT(otherThreadsMilliseconds, IDLE_WINDOW_MILLISECONDS / 2) << "workers are spinning while idle";
#else
    GTEST_SKIP() << "measures CPU time through getrusage";
#endif // __linux__
}

#ifdef __linux__
static int s_getCurrentThreadNiceness()
{
    return getpriority(PRIO_PROCESS, static_cast<id_t>(gettid()));
}

TEST(JobSystem, BackgroundJobsRunAtALowerPriorityThanForegroundJobs)
{
    std::atomic<int> foregroundNiceness{0};
    std::atomic<int> backgroundNiceness{0};
    std::atomic<uint32_t> finished{0};

    s_runJob(Rapture::QueueAffinity::FOREGROUND, [&](Rapture::JobContext &) {
        foregroundNiceness.store(s_getCurrentThreadNiceness());
        finished.fetch_add(1, std::memory_order_acq_rel);
    });
    s_runJob(Rapture::QueueAffinity::BACKGROUND, [&](Rapture::JobContext &) {
        backgroundNiceness.store(s_getCurrentThreadNiceness());
        finished.fetch_add(1, std::memory_order_acq_rel);
    });

    ASSERT_TRUE(s_waitUntilCountReaches(finished, 2));
    EXPECT_GT(backgroundNiceness.load(), foregroundNiceness.load());
}

TEST(JobSystem, BackgroundJobResumesInTheBackgroundPoolAfterWaiting)
{
    Rapture::Counter gate;
    gate.increment();

    std::atomic<int> nicenessAfterWait{0};
    std::atomic<bool> resumed{false};
    s_runJob(Rapture::QueueAffinity::BACKGROUND, [&](Rapture::JobContext &context) {
        context.waitFor(gate, 0);
        nicenessAfterWait.store(s_getCurrentThreadNiceness());
        resumed.store(true, std::memory_order_release);
    });

    s_runJob(Rapture::QueueAffinity::FOREGROUND, [&](Rapture::JobContext &) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        gate.decrement();
    });

    ASSERT_TRUE(s_waitUntilFlagIsSet(resumed));
    EXPECT_GT(nicenessAfterWait.load(), 0);
}
#endif // __linux__

#ifdef __linux__
static constexpr uint32_t FIBER_RESUME_COUNT = 8;

namespace Rapture {
extern "C" void fiber_switch(FiberContext *from, FiberContext *to);
} // namespace Rapture

static Rapture::FiberContext s_testThreadContext{};
static Rapture::FiberContext s_testFiberContext{};
static int64_t s_fiberStackPointerDrift = 0;

static int64_t s_measureStackPointerDriftAcrossSwitch(Rapture::FiberContext &from, Rapture::FiberContext &to)
{
    int64_t before = 0;
    int64_t after = 0;
    asm volatile("movq %%rsp, %0" : "=r"(before));
    Rapture::fiber_switch(&from, &to);
    asm volatile("movq %%rsp, %0" : "=r"(after));
    return after - before;
}

static void s_switchBackForever()
{
    while (true) {
        s_fiberStackPointerDrift += s_measureStackPointerDriftAcrossSwitch(s_testFiberContext, s_testThreadContext);
    }
}

TEST(Fiber, ResumingKeepsTheStackPointer)
{
    alignas(16) static std::array<std::byte, Rapture::FiberPool::FIBER_STACK_SIZE_64_KB> stack;

    // a function expects the stack as a call leaves it, 8 bytes past a 16 byte boundary
    s_testFiberContext.rsp = stack.data() + stack.size() - 8;
    s_testFiberContext.rip = reinterpret_cast<void *>(&s_switchBackForever);

    int64_t threadStackPointerDrift = 0;
    for (uint32_t i = 0; i < FIBER_RESUME_COUNT; ++i) {
        threadStackPointerDrift += s_measureStackPointerDriftAcrossSwitch(s_testThreadContext, s_testFiberContext);
    }

    EXPECT_EQ(threadStackPointerDrift, 0);
    EXPECT_EQ(s_fiberStackPointerDrift, 0);
}
#endif // __linux__
