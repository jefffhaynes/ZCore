#pragma once

#include "InterruptControl.h"

namespace ZCore
{

// Locks on the same interrupt can nest, but not overlap from different threads: the first to end would enable it.
class InterruptLock
{
public:
    InterruptLock(int irq) : _irq(irq), _wasEnabled(InterruptControl::IsEnabled(irq))
    {
        InterruptControl::Disable(_irq);
    }

    InterruptLock(const InterruptLock&) = delete;
    InterruptLock& operator=(const InterruptLock&) = delete;
    InterruptLock(InterruptLock&&) = delete;
    InterruptLock& operator=(InterruptLock&&) = delete;

    ~InterruptLock()
    {
        if(_wasEnabled)
        {
            InterruptControl::Enable(_irq);
        }
    }

private:
    int _irq;
    bool _wasEnabled;
};

}
