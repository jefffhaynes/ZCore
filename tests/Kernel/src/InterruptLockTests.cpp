#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include "InterruptLock.h"

using namespace ZCore;

namespace
{
    // One that nothing on native_sim uses.
    constexpr int Irq = 20;

    void DisableInterrupt(void*)
    {
        InterruptControl::Disable(Irq);
    }
}

ZTEST_SUITE(interrupt_lock, nullptr, nullptr, DisableInterrupt, DisableInterrupt, nullptr);

ZTEST(interrupt_lock, test_enables_the_interrupt_again)
{
    InterruptControl::Enable(Irq);

    {
        InterruptLock lock(Irq);
        zassert_false(InterruptControl::IsEnabled(Irq));
    }

    zassert_true(InterruptControl::IsEnabled(Irq));
}

ZTEST(interrupt_lock, test_inner_lock_doesnt_end_the_outer_one)
{
    InterruptControl::Enable(Irq);

    {
        InterruptLock outer(Irq);

        {
            InterruptLock inner(Irq);
        }

        zassert_false(InterruptControl::IsEnabled(Irq), "enabled by the inner lock");
    }

    zassert_true(InterruptControl::IsEnabled(Irq));
}

ZTEST(interrupt_lock, test_leaves_a_disabled_interrupt_disabled)
{
    {
        InterruptLock lock(Irq);
    }

    zassert_false(InterruptControl::IsEnabled(Irq));
}
