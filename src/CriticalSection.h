#pragma once

#include "InterruptControl.h"

class CriticalSection
{
public:
    CriticalSection()
    {
        _key = InterruptControl::Lock();
    }

    // A copy would end the section twice.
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