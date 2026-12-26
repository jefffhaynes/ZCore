#pragma once

#include "TimeSpan.h"
#include "TimeHelper.h"

#include <zephyr/kernel.h>

class Clock
{
public:
    static TimeSpan GetUptime()
    {
        auto microseconds = k_ticks_to_us_floor64(k_uptime_ticks());
        return TimeSpan::FromMicroseconds(microseconds);
    }

    static void Sleep(TimeSpan duration)
    {
        auto timeout = TimeHelper::ToTimeout(duration);
        k_sleep(timeout);
    }
};
