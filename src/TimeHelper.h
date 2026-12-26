#pragma once

#include <cmath>
#include "TimeSpan.h"
#include <zephyr/kernel.h>

namespace ZCore
{

class TimeHelper
{
    public:
        static k_timeout_t ToTimeout(TimeSpan duration)
        {
            // Infinity has no integer to become.
            if(duration == TimeSpan::PositiveInfinity())
            {
                return Forever();
            }

            // Up, so as not to wait less than asked. A whole number can come back from a TimeSpan a hair off
            // either way, and a hair over isn't another microsecond.
            constexpr double Hair = 0.0001;

            return Z_TIMEOUT_US(static_cast<int64_t>(std::ceil(duration.ToMicroseconds() - Hair)));
        }

        static k_timeout_t Forever()
        {
            return K_FOREVER;
        }

        static k_timeout_t NoWait()
        {
            return Z_TIMEOUT_NO_WAIT;
        }
};

}
