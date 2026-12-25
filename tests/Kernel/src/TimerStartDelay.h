#pragma once

#include <cstdint>

// Holds k_timer_start up for some microseconds, so that a timer can expire in the middle of its caller.
struct TimerStartDelay
{
    // Before the kernel starts the timer. Once, so that an interrupt that starts one isn't held up too.
    static inline uint32_t Before = 0;

    static inline uint32_t After = 0;
};
