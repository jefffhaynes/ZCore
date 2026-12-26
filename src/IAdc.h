#pragma once

#include "ReturnCode.h"
#include "Range.h"
#include "Voltage.h"

namespace ZCore
{

class IAdc
{ 
public:
    virtual ReturnCode GetRange(Range<Voltage>& range) = 0;

    // The converter's own count.
    virtual ReturnCode SampleRaw(int16_t& sample) = 0;

    // From 0 to 1, of the most it can measure.
    virtual ReturnCode SampleRatio(float& sample) = 0;

    virtual ReturnCode SampleVoltage(Voltage& sample) = 0;

    [[deprecated("Call SampleRaw.")]]
    ReturnCode Sample(int16_t& sample)
    {
        return SampleRaw(sample);
    }

    [[deprecated("Call SampleRatio.")]]
    ReturnCode Sample(float& sample)
    {
        return SampleRatio(sample);
    }

    [[deprecated("Call SampleVoltage.")]]
    ReturnCode Sample(Voltage& sample)
    {
        return SampleVoltage(sample);
    }
};

}
