#pragma once

#include "InterruptControl.h"

// Keeps one interrupt disabled for as long as it lives, then puts it back as it was. Locks on the same interrupt
// can nest, but not overlap from different threads: the first to end would enable it for the other.
class InterruptLock
{
public:
    InterruptLock(int irq) : _irq(irq), _wasEnabled(InterruptControl::IsEnabled(irq))
    {
        InterruptControl::Disable(_irq);
    }

    // A copy would end the lock twice.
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