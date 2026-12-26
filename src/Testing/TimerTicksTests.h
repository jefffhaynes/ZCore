#pragma once

#include <limits>
#include "TimerTicks.h"

namespace ZCore
{

namespace TimerTicksTests
{
    constexpr uint32_t Frequency = 16'000'000;

    constexpr bool Is(TimeSpan period, uint32_t expected)
    {
        uint32_t ticks = 0;
        return TimerTicks::FromPeriod(period, Frequency, ticks) == ReturnCode::Success && ticks == expected;
    }

    constexpr bool IsRefused(TimeSpan period)
    {
        uint32_t ticks = 0;
        return TimerTicks::FromPeriod(period, Frequency, ticks) == ReturnCode::OutOfRange;
    }

    static_assert(Is(TimeSpan::FromMilliseconds(1), 16'000));
    static_assert(Is(TimeSpan::FromMicroseconds(2.5), 40), "part of a microsecond was dropped");
    static_assert(Is(TimeSpan::FromNanoseconds(62.5), 1));
    static_assert(Is(TimeSpan::FromNanoseconds(100), 2), "the count wasn't rounded");
    static_assert(Is(TimeSpan::FromSeconds(123.456789), 1'975'308'624), "a long period lost precision");
    static_assert(Is(TimeSpan::FromSeconds(4294967295.0 / Frequency), UINT32_MAX));

    static_assert(IsRefused(TimeSpan::FromSeconds(4294967296.0 / Frequency)));
    static_assert(IsRefused(TimeSpan::FromNanoseconds(30)));
    static_assert(IsRefused(TimeSpan::Zero()));
    static_assert(IsRefused(TimeSpan::FromSeconds(-1)));
    static_assert(IsRefused(TimeSpan::PositiveInfinity()));
    static_assert(IsRefused(TimeSpan::FromSeconds(std::numeric_limits<double>::quiet_NaN())));
}

}
