#pragma once

#include "Debug.h"
#include "IGpio.h"

// A pin that couldn't be set is only reported in the debug output, as there's no one to return it to.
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