#pragma once

#include "Mutex.h"

namespace ZCore
{

class Lock
{
public:
    Lock(Mutex& mutex) : _mutex(mutex)
    {
        // It waits as long as it takes, so it can't fail.
        (void) mutex.Lock();
    }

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

}
