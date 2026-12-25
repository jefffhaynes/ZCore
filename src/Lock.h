#pragma once

#include "Mutex.h"

class Lock
{
public:
    Lock(Mutex& mutex) : _mutex(mutex)
    {
        // It waits as long as it takes, so it can't fail.
        (void) mutex.Lock();
    }

    ~Lock()
    {
        (void) _mutex.Unlock();
    }

private:
    Mutex& _mutex;
};