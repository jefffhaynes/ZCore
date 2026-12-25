#include <utility>
#include <zephyr/kernel.h>
#include "TimerStartDelay.h"

// The linker puts __wrap_ in place of the kernel's.
extern "C" void __real_z_impl_k_timer_start(struct k_timer* timer, k_timeout_t duration, k_timeout_t period);

extern "C" void __wrap_z_impl_k_timer_start(struct k_timer* timer, k_timeout_t duration, k_timeout_t period)
{
    if(TimerStartDelay::Before != 0)
    {
        k_busy_wait(std::exchange(TimerStartDelay::Before, 0));
    }

    __real_z_impl_k_timer_start(timer, duration, period);

    if(TimerStartDelay::After != 0)
    {
        k_busy_wait(TimerStartDelay::After);
    }
}
