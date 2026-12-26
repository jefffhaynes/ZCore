#pragma once

#include <stdint.h>
#include "ReturnCode.h"
#include "TimeSpan.h"

namespace ZCore
{

class TimerTicks
{
public:
    // The nearest count of a 32-bit timer at `frequency` hertz. A timer can't wait for none.
    static constexpr ReturnCode FromPeriod(TimeSpan period, uint32_t frequency, uint32_t& ticks)
    {
        auto count = period.ToSeconds() * frequency + 0.5;

        // Written so that it refuses NaN too.
        if(!(count >= 1 && count < 4294967296.0))
        {
            return ReturnCode::OutOfRange;
        }

        ticks = static_cast<uint32_t>(count);
        return ReturnCode::Success;
    }
};

}
