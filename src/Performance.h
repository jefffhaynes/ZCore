#pragma once

#include "CriticalSection.h"
#include "ErrorConverter.h"
#include <zephyr/kernel.h>


class Performance
{
public:
    // The fraction of the time since the last call that wasn't spent idle, or since boot for the first. The
    // last call is shared by the whole program, so a second caller shortens the first's window: it's for one
    // caller to poll. InvalidOperation if no time has passed.
    static ReturnCode GetUtilization(float& utilization)
    {
#ifndef CONFIG_SCHED_THREAD_USAGE_ALL
        return ReturnCode::NotSupported;
#else
        k_thread_runtime_stats_t stats;

        // The last reading is compared and replaced as one step. A caller that preempted another in the middle
        // would leave it comparing against a later reading than its own.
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
