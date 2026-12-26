#pragma once

#include "Clock.h"
#include "NetworkInterface.h"

using namespace ZCore;

// The default interface's.
class Cable
{
public:
    static void PullOut()
    {
        net_if_carrier_off(NetworkInterface::GetDefault().GetInterface());
        Clock::Sleep(Settling);
    }

    static void PutIn()
    {
        net_if_carrier_on(NetworkInterface::GetDefault().GetInterface());
        Clock::Sleep(Settling);
    }

private:
    // Zephyr acts on it from a thread of its own.
    static constexpr TimeSpan Settling = TimeSpan::FromMilliseconds(50);
};
