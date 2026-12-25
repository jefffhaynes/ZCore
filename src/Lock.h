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

    // A copy would unlock the mutex twice.
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    Lock(Lock&&) = delete;
    Lock& operator=(Lock&&) = delete;

    ~Lock()
    {
        (void) _mutex.Unlock();
    }

private:
    Mutex& _mutex;
};