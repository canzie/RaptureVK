#ifndef RAPTURE__JOBCOMMON_H
#define RAPTURE__JOBCOMMON_H

namespace Rapture {

enum class JobPriority {
    LOW,    // Background work, can be starved
    NORMAL, // Default priority
    HIGH    // Latency-sensitive (frame-critical rendering)
};

enum class QueueAffinity {
    FOREGROUND, // Work a frame waits on
    BACKGROUND  // Work no frame waits on, yields its core whenever foreground work is ready
};

enum class FiberStackSize {
    SIZE_64_KB,
    SIZE_512_KB
};

} // namespace Rapture

#endif // RAPTURE__JOBCOMMON_H
