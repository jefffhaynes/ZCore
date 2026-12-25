#pragma once

#include <cstdint>

// Microseconds to hold k_timer_start up, so that a timer can expire in the middle of its caller.
struct TimerStartDelay
{
    // Used once, so that an interrupt that starts a timer isn't held up too.
    static inline uint32_t Before = 0;

    static inline uint32_t After = 0;
};
