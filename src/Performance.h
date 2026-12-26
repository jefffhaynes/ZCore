#pragma once

#include "CriticalSection.h"
#include "ErrorConverter.h"
#include <zephyr/kernel.h>

namespace ZCore
{

class Performance
{
public:
    // The busy fraction of the time since the last call by anyone, so this is for one caller to poll.
    static ReturnCode GetUtilization(float& utilization)
    {
#ifndef CONFIG_SCHED_THREAD_USAGE_ALL
        return ReturnCode::NotSupported;
#else
        k_thread_runtime_stats_t stats;

        // A caller that preempted another in the middle of this would leave it comparing against a later reading.
        CriticalSection criticalSection;

        auto err = k_thread_runtime_stats_all_get(&stats);
        auto rc = ErrorConverter::Convert(err);
        CHECK_RETURN_CODE(rc);

        auto busy = stats.total_cycles - _lastBusyCycles;
        auto elapsed = stats.execution_cycles - _lastElapsedCycles;

        if(elapsed == 0)
        {
            return ReturnCode::InvalidOperation;
        }

        _lastBusyCycles = stats.total_cycles;
        _lastElapsedCycles = stats.execution_cycles;

        utilization = busy / (float) elapsed;

        return ReturnCode::Success;
#endif // CONFIG_SCHED_THREAD_USAGE_ALL
    }

private:
    static inline uint64_t _lastBusyCycles = 0;
    static inline uint64_t _lastElapsedCycles = 0;
};

}
