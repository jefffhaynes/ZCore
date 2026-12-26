#pragma once

#include "InterruptControl.h"

namespace ZCore
{

class CriticalSection
{
public:
    CriticalSection()
    {
        _key = InterruptControl::Lock();
    }

    CriticalSection(const CriticalSection&) = delete;
    CriticalSection& operator=(const CriticalSection&) = delete;
    CriticalSection(CriticalSection&&) = delete;
    CriticalSection& operator=(CriticalSection&&) = delete;

    ~CriticalSection()
    {
        InterruptControl::Unlock(_key);
    }

private:
    int _key;
};

}
