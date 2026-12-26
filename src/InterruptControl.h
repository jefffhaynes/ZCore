#pragma once

#include <zephyr/kernel.h>

namespace ZCore
{

class InterruptControl
{
public:
    static int Lock()
    {
        return irq_lock();
    }

    static void Unlock(int key)
    {
        irq_unlock(key);
    }

    static void Disable(int irq)
    {
        irq_disable(irq);
    }

    static void Enable(int irq)
    {
        irq_enable(irq);
    }

    static bool IsEnabled(int irq)
    {
        return irq_is_enabled(irq);
    }

    static bool IsIsr()
    {
        return k_is_in_isr();
    }
};

}
