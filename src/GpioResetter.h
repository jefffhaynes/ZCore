#pragma once

#include "Debug.h"
#include "IGpio.h"

namespace ZCore
{

class GpioResetter
{
public:
    constexpr GpioResetter(IGpio& gpio, bool initialState) : _gpio(gpio), _initialState(initialState)
    {
        Debug::WriteIfError(_gpio.Set(_initialState));
    }

    constexpr ~GpioResetter()
    {
        Debug::WriteIfError(_gpio.Set(!_initialState));
    }

private:
    IGpio& _gpio;
    bool _initialState;
};

}
